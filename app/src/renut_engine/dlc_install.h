#pragma once
// DLC packages installed by reNut itself.
//
// At startup every file in the DLC folder (renut_dlc_folder, "dlc" next to
// renut.exe by default) is looked at: an Xbox Live package (LIVE, PIRS or
// CON) of marketplace content (type 2) for this game is installed into the
// user data folder, as the console's own install would, the first time it is
// seen. The package file stays where it is; deleting it later does not
// uninstall it. Installing copies the package's files, so the first start
// after adding one takes a moment longer.

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace rex {
class Runtime;
}

namespace renut::dlc {

// The user data folder the runtime uses (from the resolved paths), where an
// installed package's header shows it is installed.
void SetUserDataRoot(const std::filesystem::path &root);

// Call once the runtime is set up and before the game module starts
// (ReXApp::OnPostSetup).
void InstallPackages(rex::Runtime *runtime);

// tasm-nx (2026-12-08): the DLC packages of a title in the DLC folder, by their headers (the start menu's list). Needs no
// runtime.
struct FoundPackage {
    std::string name;  // the header's display name
    uint64_t size = 0;
};
std::vector<FoundPackage> ListPackages(uint32_t title_id);

// tasm-nx (2026-12-09): the DLC folder, and a title update's file 'name' (size bytes) taken from a package of type 000B0000
// for the title there, or from a file of that name and size, and written to 'target'. False: none there.
std::filesystem::path Folder();
bool InstallTitleUpdate(uint32_t title_id, const std::string &name, uint64_t size, const std::filesystem::path &target);

} // namespace renut::dlc
