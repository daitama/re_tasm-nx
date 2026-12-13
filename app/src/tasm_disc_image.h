// tasm-nx (2026-12-14, the user: "Main langsung dari ISO"; docs/tasm-notes.md 86): the game played from its disc image
// (.iso, or its parts for a FAT32 card) in game_root, read in place by the SDK's DiscImageDevice. Plain types only:
// tasm_files.cpp cannot include the SDK's headers (they clash with switch.h's).
#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>

namespace tasm {

// The image in `folder` (an .iso, the first of name.iso.0/.1/..., or of name.part1.iso/.part2.iso/...); empty: none.
std::string FindDiscImage(const std::string& folder);

struct DiscImageListing {
  bool opened = false;     // a disc image the SDK reads
  bool cut_short = false;  // smaller than its own files say (a copy broken off)
  uint32_t title_id = 0, media_id = 0;  // Default.xex's execution info
  std::unordered_map<std::string, uint64_t> files;  // lower case "folder/name" (or "name") -> size
};
DiscImageListing ListDiscImage(const std::string& path);

// The disc this port was made from (The Amazing Spider-Man, USA/Europe).
inline constexpr uint32_t kDiscTitleId = 0x415608B5, kDiscMediaId = 0x63461509;

}  // namespace tasm
