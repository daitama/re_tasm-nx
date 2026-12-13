// tasm-nx (2026-12-08): tasm_files.h. A folder's names and sizes come from one listing: on the Switch through the fs
// service, as a stat of each of the 450 files opens it. No SDK header here: its types clash with switch.h's.
#include "tasm_files.h"

#include <cctype>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "tasm_builtin_update.h"
#include "tasm_disc_image.h"
#include "tasm_file_list.h"

#if defined(__SWITCH__)
#include <switch.h>
#else
#include <filesystem>
#include <system_error>
#endif

namespace tasm {
namespace {

std::string Lower(std::string_view s) {
  std::string out(s);
  for (char& c : out)
    c = char(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

using Listing = std::unordered_map<std::string, uint64_t>;  // lower case name -> size

#if defined(__SWITCH__)
Listing List(const std::string& folder) {
  Listing out;
  FsFileSystem* sd = fsdevGetDeviceFileSystem("sdmc");
  const std::string plain = folder.rfind("sdmc:", 0) == 0 ? folder.substr(5) : folder;
  if (!sd || plain.empty() || plain[0] != '/' || plain.size() >= FS_MAX_PATH)
    return out;
  char path[FS_MAX_PATH] = {};
  std::memcpy(path, plain.data(), plain.size());
  FsDir dir;
  if (R_FAILED(fsFsOpenDirectory(sd, path, FsDirOpenMode_ReadFiles, &dir)))
    return out;
  std::vector<FsDirectoryEntry> entries(64);
  s64 n = 0;
  while (R_SUCCEEDED(fsDirRead(&dir, &n, entries.size(), entries.data())) && n > 0)
    for (s64 i = 0; i < n; ++i)
      out[Lower(entries[size_t(i)].name)] = uint64_t(entries[size_t(i)].file_size);
  fsDirClose(&dir);
  return out;
}
#else
Listing List(const std::string& folder) {
  Listing out;
  std::error_code ec;
  for (const auto& e : std::filesystem::directory_iterator(folder, ec))
    if (e.is_regular_file(ec))
      out[Lower(e.path().filename().string())] = uint64_t(e.file_size(ec));
  return out;
}
#endif

}  // namespace

std::string GamePath(const std::string& root) {
  if (root.empty() || List(root).count(Lower(kTasmDiscFiles[0].name)))
    return root;
  const std::string image = FindDiscImage(root);
  return image.empty() ? root : image;
}

GameFiles CheckGameFiles(const std::string& root) {
  GameFiles out;
  // tasm-nx (2026-12-14): a disc image instead of the extracted files (notes 86): its own file table.
  DiscImageListing disc;
  const std::string path = GamePath(root);
  if (path != root) {
    out.image = path;
    disc = ListDiscImage(path);
    out.image_other = !disc.opened || disc.cut_short || disc.title_id != kDiscTitleId || disc.media_id != kDiscMediaId;
  }
  Listing listing;
  const char* listed = nullptr;
  for (const TasmDiscFile& f : kTasmDiscFiles) {
    if (!listed || std::strcmp(listed, f.folder) != 0) {  // the table is sorted by folder
      listed = f.folder;
      if (!out.image.empty()) {
        listing.clear();
        const std::string prefix = *f.folder ? Lower(f.folder) + "/" : std::string();
        for (const auto& [name, size] : disc.files)
          if (name.compare(0, prefix.size(), prefix) == 0 && name.find('/', prefix.size()) == std::string::npos)
            listing[name.substr(prefix.size())] = size;
      } else {
        listing = root.empty() ? Listing() : List(*f.folder ? root + "/" + f.folder : root);
      }
    }
    if (!*f.folder && out.update.expected == 0) {
      out.update.expected = 1;
      const auto u = listing.find(Lower(kUpdateFile));
      out.update.found = u != listing.end() && u->second != 0;
      out.update.other_size = out.update.found && u->second != kUpdateSize;
      // tasm-nx (2026-12-14): the NRO carries the update; the player's own file, when there, is used first.
      out.update.builtin = !out.update.found && tasm::BuiltInUpdate();
      if (out.update.builtin)
        out.update.found = 1;
    }
    FileGroup& g = !*f.folder ? out.program : std::strncmp(f.folder, "Data", 4) == 0 ? out.data : out.video;
    const std::string name = *f.folder ? std::string(f.folder) + "/" + f.name : std::string(f.name);
    ++g.expected;
    const auto it = listing.find(Lower(f.name));
    if (it == listing.end() || it->second == 0) {  // an empty file: a copy that was broken off
      if (g.first_missing.empty())
        g.first_missing = name;
      continue;
    }
    ++g.found;
    if (it->second != f.size) {
      ++g.other_size;
      if (g.first_other.empty())
        g.first_other = name;
    }
  }
  return out;
}

}  // namespace tasm
