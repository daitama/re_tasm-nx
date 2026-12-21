// banjo-nx (2026-10-29): reNut upstream's DLC installer (ab60251, src/renut_engine/app/dlc_install.cpp; GPL-3.0, credit reNut),
// the DLC folder next to the NRO / exe (sdmc:/switch/banjo-nx/dlc on the Switch). katamari-nx (2026-10-31): the same
// file, game-agnostic (the running title's packages only): sdmc:/switch/katamari-nx/dlc, Beautiful Katamari's 16 packs.
// renut-ultimate (2026-11-24, the user: "also make it so that the game doesn't need to install the dlc it just reads it
// from the dlc folder instead"): rr6-nx's 2026-11-18 change (its commit a3c240ba, credit rr6-nx): the packages are read
// in place. An install writes the package's header only (XAM lists the DLC from it), and every start registers each
// package with the content manager, which mounts the package itself when the game opens it (StfsContainerDevice, read
// only). Before this, an install unpacked every file of every package into the user data folder
// (renut/, now userdata/: 0000000000000000/<title>/00000002/<package>/); those copies are no longer read (the log says where they are).
#include "renut_engine/dlc_install.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/filesystem/opus_pcm.h>  // rr6-nx (2026-11-21): a package's P.opcm is not a package
#include <rex/runtime.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xam/content_manager.h>


#include "renut_engine/renut_logging.h"

REXCVAR_DEFINE_STRING(renut_dlc_folder, "dlc", "Nuts&Bolts/DLC",
    "Folder of DLC packages (Xbox Live content files) reNut installs when the game starts, relative to "
    "reNut's folder.");
// katamari-nx (2026-11-01, the user's request): Beautiful Katamari's packs that only unlock presents and cousins the
// game unlocks by itself, which takes the fun out of unlocking them; off by default (the user, the same day). The
// stage packs (Shopping Spree, Milky Way Constellations, High-calorie, Dangerous, Mechanical and Perfectly Sized
// Katamari, The Weaver Girl) are not in it.
REXCVAR_DEFINE_BOOL(katamari_dlc_unlock_packs, false, "Nuts&Bolts/DLC",
    "Beautiful Katamari's DLC packs that only unlock presents and cousins (Accessory Sets A-D, Character Sets A-D, "
    "Special Accessory): false (the default) keeps them from the game, though they stay installed; true shows them "
    "too. The stage packs are shown either way.");
// dmc_devil-nx (e3cbf45e): the packs above are Beautiful Katamari's, hidden by their display names ("Character Set A",
// "Special Accessory", ...), which another game's DLC may share; and every other game logged the line about them.
// renut-ultimate's form: Katamari's title ID from docs/katamari-notes.md (the port wrote 0x4E4D07DB, which is not it, and
// would have stopped the hiding in Katamari). A title not known yet (0) keeps the rule, as before.
REXCVAR_DEFINE_BOOL(dmc_dlc_katamari_packs_title_gate, true, "Nuts&Bolts/DLC",
    "dmc_devil-nx: katamari_dlc_unlock_packs = false hides Beautiful Katamari's packs in Beautiful Katamari only "
    "(title 4E4D07DC). false: in every game, as before");
REXCVAR_DECLARE(std::string, dlc_hidden);  // sdk/src/system/xam/content_manager.cpp
REXCVAR_DECLARE(bool, deadpool_dlc_enabled);  // sdk/src/system/xam/content_manager.cpp (deadpool-nx)

namespace renut::dlc {

namespace {

namespace fs = std::filesystem;

// Beautiful Katamari's title ID (docs/katamari-notes.md): dmc_devil-nx's gate (dmc_dlc_katamari_packs_title_gate).
constexpr uint32_t kKatamariTitleId = 0x4E4D07DCu;
// The display names of the packs katamari_dlc_unlock_packs = false hides (their package headers' names).
constexpr std::array<const char *, 9> kKatamariUnlockPacks = {
    "Accessory Set A", "Accessory Set B", "Accessory Set C", "Accessory Set D", "Character Set A",
    "Character Set B", "Character Set C", "Character Set D", "Special Accessory"};

// An Xbox 360 package's header (big-endian): the magic, then at 0x344 the
// content type, 0x360 the title ID and 0x411 the display name (UTF-16).
constexpr size_t kHeaderBytes = 0x500;
constexpr size_t kContentTypeOffset = 0x344;
constexpr size_t kTitleIdOffset = 0x360;
constexpr size_t kDisplayNameOffset = 0x411;
constexpr size_t kDisplayNameChars = 64;
constexpr uint32_t kContentTypeMarketplace = 2;
// Where an installed package's header goes in the user data folder: the
// default profile's content, by title and content type.
constexpr const char kProfileFolder[] = "0000000000000000";
constexpr const char kContentTypeFolder[] = "00000002";
// Packages installed before, by file name and size, so an unchanged one is
// not installed again when the user data folder isn't known.
constexpr const char kInstalledList[] = "installed.txt";

fs::path g_user_data_root;

uint32_t LoadBe32(const uint8_t *p) {
    return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
}

struct Package {
    uint32_t content_type = 0;
    uint32_t title_id = 0;
    std::string name;  // display name (ASCII part)
};

// The package's header, or nothing if the file isn't an Xbox 360 package.
bool ReadPackage(const fs::path &path, Package &out) {
    std::ifstream f(path, std::ios::binary);
    std::array<uint8_t, kHeaderBytes> h{};
    if (!f.read(reinterpret_cast<char *>(h.data()), h.size()))
        return false;
    const std::string magic(reinterpret_cast<const char *>(h.data()), 4);
    if (magic != "LIVE" && magic != "PIRS" && magic != "CON ")
        return false;
    out.content_type = LoadBe32(h.data() + kContentTypeOffset);
    out.title_id = LoadBe32(h.data() + kTitleIdOffset);
    out.name.clear();
    for (size_t i = 0; i < kDisplayNameChars; ++i) {
        const uint8_t *c = h.data() + kDisplayNameOffset + 2 * i;
        const uint16_t ch = uint16_t(c[0] << 8 | c[1]);
        if (!ch)
            break;
        out.name.push_back(ch < 0x80 ? char(ch) : '?');
    }
    return true;
}

std::string HexTitle(uint32_t title_id) {
    char s[9];
    std::snprintf(s, sizeof(s), "%08X", title_id);
    return s;
}

// The header the install writes for 'file_name', if the user data folder is known.
fs::path InstalledHeader(uint32_t title_id, const std::string &file_name) {
    if (g_user_data_root.empty())
        return {};
    return g_user_data_root / kProfileFolder / HexTitle(title_id) / "Headers" / kContentTypeFolder /
           (file_name + ".header");
}

// rr6-nx (2026-11-18): where an earlier version unpacked 'file_name' (no longer read: the package is).
fs::path UnpackedFolder(uint32_t title_id, const std::string &file_name) {
    return g_user_data_root / kProfileFolder / HexTitle(title_id) / kContentTypeFolder / file_name;
}

std::vector<std::string> ReadInstalledList(const fs::path &list) {
    std::vector<std::string> lines;
    std::ifstream f(list);
    for (std::string line; std::getline(f, line);)
        if (!line.empty())
            lines.push_back(line);
    return lines;
}

// renut_dlc_folder, next to the NRO / exe when relative.
fs::path DlcFolder() {
    fs::path folder = rex::to_path(REXCVAR_GET(renut_dlc_folder));
    return folder.is_relative() ? rex::filesystem::GetExecutableFolder() / folder : folder;
}

std::string ListEntry(const std::string &file_name, uintmax_t size) {
    return file_name + " " + std::to_string(size);
}

} // namespace

void SetUserDataRoot(const fs::path &root) {
    g_user_data_root = root;
}

std::vector<FoundPackage> ListPackages(uint32_t title_id) {
    std::vector<FoundPackage> out;
    std::error_code ec;
    for (const auto &entry :
         fs::recursive_directory_iterator(DlcFolder(), fs::directory_options::skip_permission_denied, ec)) {
        Package package;
        std::error_code file_ec;
        if (entry.is_regular_file(file_ec) && ReadPackage(entry.path(), package) && package.title_id == title_id &&
            package.content_type == kContentTypeMarketplace)
            out.push_back({package.name, uint64_t(entry.file_size(file_ec))});
    }
    return out;
}

std::filesystem::path Folder() { return DlcFolder(); }

namespace {

// One file of an STFS package, as tools/stfs_extract.py reads it. Empty: not in it.
std::vector<uint8_t> ReadStfsFile(const fs::path &path, const std::string &name, uint64_t want) {
    constexpr uint32_t kBlock = 0x1000, kPerTable = 0xAA;
    std::ifstream f(path, std::ios::binary);
    std::vector<uint8_t> h(0x971A);
    if (!f.read(reinterpret_cast<char *>(h.data()), std::streamsize(h.size())) || h[0x3A9] != 0)
        return {};
    const uint32_t tables = (h[0x379 + 2] & 1) ? 1 : 2;
    const uint64_t base = (uint64_t(LoadBe32(h.data() + 0x340)) + kBlock - 1) & ~uint64_t(kBlock - 1);
    const auto le24 = [](const uint8_t *p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16; };
    const auto physical = [&](uint32_t block) {
        uint32_t out = block;
        for (uint32_t level = kPerTable;; level *= kPerTable) {
            out += (block + level) / level * tables;
            if (block < level || level == kPerTable * kPerTable * kPerTable)
                return out;
        }
    };
    const auto read = [&](uint64_t at, uint8_t *to, size_t n) {
        f.clear();
        f.seekg(std::streamoff(at));
        return bool(f.read(reinterpret_cast<char *>(to), std::streamsize(n)));
    };
    const auto next = [&](uint32_t block) -> uint32_t {
        uint8_t e[0x18];
        const uint64_t table = physical(block / kPerTable * kPerTable) - tables;
        if (!read(base + table * kBlock + (block % kPerTable) * 0x18, e, sizeof(e)))
            return 0xFFFFFF;
        return uint32_t(e[0x15]) << 16 | uint32_t(e[0x16]) << 8 | e[0x17];
    };
    uint32_t block = le24(h.data() + 0x379 + 5);
    uint8_t dir[kBlock];
    for (uint32_t i = 0, n = h[0x379 + 3] | uint32_t(h[0x379 + 4]) << 8; i < n && block != 0xFFFFFF; ++i, block = next(block)) {
        if (!read(base + uint64_t(physical(block)) * kBlock, dir, sizeof(dir)))
            return {};
        for (uint32_t e = 0; e < kBlock; e += 0x40) {
            const uint8_t *p = dir + e;
            if ((p[0x28] & 0x80) || std::string(reinterpret_cast<const char *>(p), p[0x28] & 0x3F) != name ||
                LoadBe32(p + 0x34) != want)
                continue;
            std::vector<uint8_t> out(want);
            uint32_t b = le24(p + 0x2F);
            for (uint64_t at = 0; at < want; at += kBlock) {
                if (!read(base + uint64_t(physical(b)) * kBlock, out.data() + at, size_t(std::min<uint64_t>(kBlock, want - at))))
                    return {};
                b = (p[0x28] & 0x40) ? b + 1 : next(b);
            }
            return out;
        }
    }
    return {};
}

} // namespace

bool InstallTitleUpdate(uint32_t title_id, const std::string &name, uint64_t size, const fs::path &target) {
    constexpr uint32_t kContentTypeUpdate = 0x000B0000;
    std::error_code ec;
    for (const auto &entry :
         fs::recursive_directory_iterator(DlcFolder(), fs::directory_options::skip_permission_denied, ec)) {
        std::error_code file_ec;
        if (!entry.is_regular_file(file_ec))
            continue;
        std::vector<uint8_t> data;
        Package package;
        if (ReadPackage(entry.path(), package)) {
            if (package.title_id == title_id && package.content_type == kContentTypeUpdate)
                data = ReadStfsFile(entry.path(), name, size);
        } else if (entry.path().filename() == name && entry.file_size(file_ec) == size) {
            data.resize(size);
            std::ifstream f(entry.path(), std::ios::binary);
            if (!f.read(reinterpret_cast<char *>(data.data()), std::streamsize(size)))
                data.clear();
        }
        if (data.size() != size || std::string(data.begin(), data.begin() + 4) != "XEX2")
            continue;
        std::ofstream o(target, std::ios::binary | std::ios::trunc);
        if (!o.write(reinterpret_cast<const char *>(data.data()), std::streamsize(data.size())) || !o.flush()) {
            REXLOG_ERROR("title update: {} could not be written", rex::path_to_utf8(target));
            return false;
        }
        REXLOG_INFO("title update: {} from {}", rex::path_to_utf8(target), rex::path_to_utf8(entry.path()));
        return true;
    }
    return false;
}

void InstallPackages(rex::Runtime *runtime) {
    if (!runtime || !runtime->kernel_state())
        return;
    if (!REXCVAR_GET(deadpool_dlc_enabled))
        return;
    // dmc_devil-nx (dmc_dlc_katamari_packs_title_gate): Katamari's packs in Katamari (or a title not known yet) only.
    const bool katamari_packs_apply = !REXCVAR_GET(dmc_dlc_katamari_packs_title_gate) || [runtime] {
        const uint32_t game_title = runtime->kernel_state()->title_id();
        return game_title == 0 || game_title == kKatamariTitleId;
    }();
    if (katamari_packs_apply && !REXCVAR_GET(katamari_dlc_unlock_packs)) {
        std::string &hidden = REXCVAR_GET(dlc_hidden);
        for (const char *name : kKatamariUnlockPacks) {
            if (!hidden.empty())
                hidden += ';';
            hidden += name;
        }
        RNUT_INFO("DLC: katamari_dlc_unlock_packs = false: the accessory, character and special accessory packs "
                  "are kept from the game");
    }
    const fs::path folder = DlcFolder();
    std::error_code ec;
    fs::create_directories(folder, ec);

    std::vector<fs::path> files;
    // rr6-nx: into subfolders: the packages may keep their Xbox 360 layout (<name>/content/<profile>/<title>/00000002/
    // <file>) and the folder is pointed at where they lie, not copied. rr6-nx (2026-11-21): a package's P.opcm (its music
    // as Opus, rex/filesystem/opus_pcm.h) is not a package: the package P beside it is registered, and its reads go
    // through P.opcm (StfsContainerDevice).
    for (const auto &entry : fs::recursive_directory_iterator(folder, fs::directory_options::skip_permission_denied, ec))
        if (entry.is_regular_file(ec) && entry.path().filename() != kInstalledList &&
            !rex::filesystem::HasOpusPcmSuffix(rex::path_to_utf8(entry.path().filename())))
            files.push_back(entry.path());
    std::sort(files.begin(), files.end());
    if (files.empty())
        return;

    const uint32_t title_id = runtime->kernel_state()->title_id();
    // rr6-nx: not in 'folder', which may point at the packages where they lie: nothing is written there.
    const fs::path list_path =
        (g_user_data_root.empty() ? rex::filesystem::GetExecutableFolder() : g_user_data_root) / kInstalledList;
    std::vector<std::string> installed = ReadInstalledList(list_path);
    bool list_changed = false;
    int newly = 0, present = 0;
    int registered = 0, unpacked_folders = 0;  // rr6-nx (2026-11-18): read in place; copies unpacked before
    uintmax_t unpacked_bytes = 0;

    for (const fs::path &path : files) {
        const std::string file_name = rex::path_to_utf8(path.filename());
        Package package;
        if (!ReadPackage(path, package)) {
            RNUT_WARN("DLC: {} is not an Xbox 360 package; left alone", file_name);
            continue;
        }
        if (package.title_id != title_id) {
            RNUT_WARN("DLC: {} ({}) is for another game (title {:08X}); left alone", file_name, package.name,
                      package.title_id);
            continue;
        }
        if (package.content_type != kContentTypeMarketplace) {
            RNUT_WARN("DLC: {} ({}) is not DLC (content type {:X}); left alone", file_name, package.name,
                      package.content_type);
            continue;
        }
        // rr6-nx (2026-11-18): read in place, whether installed now or before.
        runtime->kernel_state()->content_manager()->RegisterPackageFile(file_name, path);
        ++registered;
        if (!g_user_data_root.empty() && fs::is_directory(UnpackedFolder(title_id, file_name), ec)) {
            ++unpacked_folders;
            for (const auto &f : fs::recursive_directory_iterator(UnpackedFolder(title_id, file_name),
                                                                  fs::directory_options::skip_permission_denied, ec))
                if (f.is_regular_file(ec))
                    unpacked_bytes += f.file_size(ec);
        }
        const uintmax_t size = fs::file_size(path, ec);
        const std::string entry = ListEntry(file_name, size);
        const fs::path header = InstalledHeader(title_id, file_name);
        const bool listed = std::find(installed.begin(), installed.end(), entry) != installed.end();
        const bool header_there = !header.empty() && fs::exists(header, ec);
        if (header_there || (header.empty() && listed)) {
            ++present;
            continue;
        }

        RNUT_INFO("DLC: installing {} ({})...", package.name, file_name);
        const std::string utf8 = rex::path_to_utf8(path);
        const auto result =
            runtime->kernel_state()->content_manager()->InstallContent(utf8.c_str(), /*extract_files=*/false);
        if (result != 0) {
            RNUT_ERROR("DLC: {} ({}) did not install (error {:08X})", package.name, file_name, unsigned(result));
            continue;
        }
        RNUT_INFO("DLC: {} installed", package.name);
        ++newly;
        if (!listed) {
            installed.push_back(entry);
            list_changed = true;
        }
    }

    if (list_changed) {
        std::ofstream f(list_path, std::ios::trunc);
        for (const std::string &line : installed)
            f << line << "\n";
    }
    if (newly || present)
        RNUT_INFO("DLC: {} package(s) installed now, {} already installed", newly, present);
    if (registered)
        RNUT_INFO("DLC: {} package(s) read in place from {} (nothing unpacked)", registered, rex::path_to_utf8(folder));
    if (unpacked_folders)
        RNUT_INFO("DLC: {} folder(s) unpacked by an earlier version ({} MB) in {}: no longer read, safe to delete",
                  unpacked_folders, unpacked_bytes / 1000000,
                  rex::path_to_utf8(g_user_data_root / kProfileFolder / HexTitle(title_id) / kContentTypeFolder));
}

} // namespace renut::dlc
