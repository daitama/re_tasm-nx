// tasm-nx (2026-12-14): tasm_disc_image.h.
#include "tasm_disc_image.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <functional>
#include <system_error>
#include <vector>

#include <rex/filesystem/devices/disc_image_device.h>
#include <rex/filesystem/devices/disc_image_entry.h>
#include <rex/filesystem/entry.h>
#include <rex/logging.h>

namespace tasm {
namespace {

std::string Lower(std::string s) {
  for (char& c : s)
    c = char(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

bool EndsWith(const std::string& s, const char* end) {
  const size_t n = std::char_traits<char>::length(end);
  return s.size() >= n && s.compare(s.size() - n, n, end) == 0;
}

uint32_t Be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }

}  // namespace

std::string FindDiscImage(const std::string& folder) {
  std::vector<std::string> found;
  std::error_code ec;
  for (auto it = std::filesystem::directory_iterator(folder, ec); !ec && it != std::filesystem::directory_iterator();
       it.increment(ec)) {
    const std::string name = Lower(it->path().filename().string());
    bool first = EndsWith(name, ".iso.0") || EndsWith(name, ".part1.iso");
    if (!first && EndsWith(name, ".iso")) {
      // name.partN.iso with N > 1 is a later part
      const size_t part = name.rfind(".part");
      first = part == std::string::npos || name.find_first_not_of("0123456789", part + 5) != name.size() - 4;
    }
    if (first)
      found.push_back(it->path().string());
  }
  std::sort(found.begin(), found.end());
  return found.empty() ? std::string() : found.front();
}

DiscImageListing ListDiscImage(const std::string& path) {
  DiscImageListing out;
  rex::filesystem::DiscImageDevice device("\\tasm_check", path);
  if (!device.Initialize())
    return out;
  out.opened = true;
  out.cut_short = device.source()->size() < device.data_end();
  std::function<void(const rex::filesystem::Entry*)> walk = [&](const rex::filesystem::Entry* e) {
    for (const auto& child : e->children()) {
      if (child->attributes() & rex::filesystem::kFileAttributeDirectory) {
        walk(child.get());
      } else {
        std::string p = child->path();
        std::replace(p.begin(), p.end(), '\\', '/');
        out.files[Lower(p)] = child->size();
      }
    }
  };
  walk(device.root());
  // Default.xex's header: the execution info (optional header 0x00040006) holds the media and title ids.
  // Read from the image directly, not through a File: a file opened here would be registered in the block cache with
  // this device, which is gone when this function returns.
  if (auto* xex = static_cast<rex::filesystem::DiscImageEntry*>(
          const_cast<rex::filesystem::Entry*>(device.root())->ResolvePath("default.xex"))) {
    std::vector<uint8_t> head(size_t(std::min<uint64_t>(xex->data_size(), 0x10000)));
    const size_t n = head.size();
    if (n >= 24 && device.source()->Read(xex->data_offset(), head.data(), n)) {
      if (std::equal(head.begin(), head.begin() + 4, "XEX2")) {
        const uint32_t count = Be32(&head[0x14]);
        for (uint32_t i = 0; i < count && 0x18 + i * 8 + 8 <= n; ++i) {
          const uint8_t* h = &head[0x18 + i * 8];
          if (Be32(h) != 0x00040006)
            continue;
          const uint32_t at = Be32(h + 4);
          if (at + 16 <= n) {
            out.media_id = Be32(&head[at]);
            out.title_id = Be32(&head[at + 12]);
          }
        }
      }
    }
  }
  REXLOG_INFO("start menu: disc image {}: {} files, title {:08X}, media {:08X}{}", path, out.files.size(), out.title_id,
              out.media_id, out.cut_short ? ", cut short" : "");
  return out;
}

}  // namespace tasm
