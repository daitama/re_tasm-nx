/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2020 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 *
 * @modified    Tom Clay, 2026 - Adapted for ReXGlue runtime
 * @modified    tasm-nx, 2026-12-14 - read in place (no mapping), split images (docs/tasm-notes.md 86)
 */


#include <rex/filesystem/devices/disc_image_device.h>
#include <rex/filesystem/devices/disc_image_entry.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <system_error>

#include <rex/literals.h>
#include <rex/logging.h>
#include <rex/math.h>
#include <rex/memory.h>
#include <rex/string.h>

namespace rex::filesystem {

using namespace rex::literals;

const size_t kXESectorSize = 2_KiB;

namespace {

std::string Lower(std::string s) {
  for (char& c : s)
    c = char(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

bool EndsWith(const std::string& s, const std::string& end) {
  return s.size() >= end.size() && s.compare(s.size() - end.size(), end.size(), end) == 0;
}

bool IsFile(const std::filesystem::path& p) {
  std::error_code ec;
  return std::filesystem::is_regular_file(p, ec);
}

// A file name with the actual case of the folder's listing (a FAT card is case-blind, a PC's folder may not be).
std::filesystem::path Find(const std::filesystem::path& folder, const std::string& lower_name) {
  std::error_code ec;
  for (auto it = std::filesystem::directory_iterator(folder, ec); !ec && it != std::filesystem::directory_iterator();
       it.increment(ec)) {
    if (Lower(it->path().filename().string()) == lower_name)
      return it->path();
  }
  return {};
}

}  // namespace

std::vector<std::filesystem::path> DiscImageSource::Parts(const std::filesystem::path& path) {
  std::vector<std::filesystem::path> parts;
  if (!IsFile(path))
    return parts;
  const std::filesystem::path folder = path.parent_path();
  const std::string name = Lower(path.filename().string());
  // name.iso.0, name.iso.1, ...
  if (EndsWith(name, ".iso.0")) {
    const std::string stem = name.substr(0, name.size() - 1);
    for (int i = 0;; ++i) {
      const auto p = Find(folder, stem + std::to_string(i));
      if (p.empty())
        break;
      parts.push_back(p);
    }
    return parts;
  }
  // name.part1.iso, name.part2.iso, ...
  if (EndsWith(name, ".part1.iso")) {
    const std::string stem = name.substr(0, name.size() - std::strlen("1.iso"));
    for (int i = 1;; ++i) {
      const auto p = Find(folder, stem + std::to_string(i) + ".iso");
      if (p.empty())
        break;
      parts.push_back(p);
    }
    return parts;
  }
  parts.push_back(path);
  return parts;
}

std::unique_ptr<DiscImageSource> DiscImageSource::Open(const std::filesystem::path& path) {
  auto source = std::unique_ptr<DiscImageSource>(new DiscImageSource());
  source->path_ = path;
  for (const auto& p : Parts(path)) {
    std::error_code ec;
    const uint64_t size = std::filesystem::file_size(p, ec);
    if (ec || !size)
      return nullptr;
    Part part;
    part.file = FileHandle::OpenExisting(p, FileAccess::kGenericRead);
    if (!part.file)
      return nullptr;
    part.start = source->size_;
    part.size = size;
    source->size_ += size;
    source->parts_.push_back(std::move(part));
  }
  if (source->parts_.empty())
    return nullptr;
  if (source->parts_.size() > 1)
    REXFS_INFO("Disc image {}: {} parts, {} bytes", path.filename().string(), source->parts_.size(), source->size_);
  return source;
}

bool DiscImageSource::Read(uint64_t offset, void* buffer, size_t length) const {
  auto* out = static_cast<uint8_t*>(buffer);
  if (offset + length > size_)
    return false;
  // The part holding `offset` (few parts: a walk).
  size_t i = 0;
  while (i + 1 < parts_.size() && offset >= parts_[i].start + parts_[i].size)
    ++i;
  while (length) {
    const Part& part = parts_[i];
    const uint64_t within = offset - part.start;
    const size_t n = size_t(std::min<uint64_t>(length, part.size - within));
    size_t got = 0;
    if (!part.file->Read(size_t(within), out, n, &got) || got != n)
      return false;
    out += n;
    offset += n;
    length -= n;
    ++i;
  }
  return true;
}

DiscImageDevice::DiscImageDevice(const std::string_view mount_path,
                                 const std::filesystem::path& host_path)
    : Device(mount_path), name_("GDFX"), host_path_(host_path) {}

DiscImageDevice::~DiscImageDevice() = default;

bool DiscImageDevice::Initialize() {
  source_ = DiscImageSource::Open(host_path_);
  if (!source_) {
    REXFS_ERROR("Disc image could not be opened: {}", host_path_.string());
    return false;
  }
  auto result = Verify();
  if (result != Error::kSuccess) {
    REXFS_ERROR("Failed to verify disc image header: {}", static_cast<int>(result));
    return false;
  }
  auto root_entry = new DiscImageEntry(this, nullptr, "");
  root_entry->attributes_ = kFileAttributeDirectory;
  root_entry_ = std::unique_ptr<Entry>(root_entry);
  if (!ReadDirectory(disc_info_.root_sector, uint32_t(disc_info_.root_size), root_entry, 0)) {
    REXFS_ERROR("Failed to read all GDFX entries");
    return false;
  }
  return true;
}

void DiscImageDevice::Dump(string::StringBuffer* string_buffer) {
  auto global_lock = global_critical_region_.Acquire();
  string_buffer->AppendFormat(
      "{}: {} files, {} bytes (game_offset={:#x}, root_sector={}, root_size={}, host_size={})\n",
      mount_path(), file_count_, total_file_size_, disc_info_.game_offset, disc_info_.root_sector,
      disc_info_.root_size, disc_info_.host_size);
}

Entry* DiscImageDevice::ResolvePath(const std::string_view path) {
  REXFS_DEBUG("DiscImageDevice::ResolvePath({})", path);
  return root_entry_->ResolvePath(path);
}

DiscImageDevice::Error DiscImageDevice::Verify() {
  // Find sector 32 of the game partition - try at a few points.
  static const uint64_t likely_offsets[] = {
      0x00000000, 0x0000FB20, 0x00020600, 0x02080000, 0x0FD90000,
  };
  uint8_t sector[32];
  bool found = false;
  uint64_t game_offset = 0;
  for (uint64_t offset : likely_offsets) {
    if (source_->Read(offset + 32 * kXESectorSize, sector, sizeof(sector)) &&
        std::memcmp(sector, "MICROSOFT*XBOX*MEDIA", 20) == 0) {
      game_offset = offset;
      found = true;
      break;
    }
  }
  if (!found) {
    return Error::kErrorFileMismatch;
  }
  const uint32_t root_sector = memory::load<uint32_t>(sector + 20);
  const uint32_t root_size = memory::load<uint32_t>(sector + 24);
  if (root_size < 13 || root_size > 32_MiB) {
    return Error::kErrorDamagedFile;
  }
  disc_info_.game_offset = size_t(game_offset);
  disc_info_.root_sector = root_sector;
  disc_info_.root_size = root_size;
  disc_info_.host_size = size_t(source_->size());
  return Error::kSuccess;
}

bool DiscImageDevice::ReadDirectory(uint64_t sector, uint32_t length, DiscImageEntry* parent, int depth) {
  if (depth > 32 || length > 32_MiB)
    return false;
  std::vector<uint8_t> buffer(length);
  if (!source_->Read(disc_info_.game_offset + sector * kXESectorSize, buffer.data(), length)) {
    return false;
  }
  return ReadEntry(buffer, 0, parent, depth);
}

bool DiscImageDevice::ReadEntry(const std::vector<uint8_t>& buffer, uint16_t entry_ordinal,
                                DiscImageEntry* parent, int depth) {
  const size_t at = size_t(entry_ordinal) * 4;
  if (at + 14 > buffer.size())
    return false;
  const uint8_t* p = buffer.data() + at;
  uint16_t node_l = memory::load<uint16_t>(p + 0);
  uint16_t node_r = memory::load<uint16_t>(p + 2);
  uint64_t sector = memory::load<uint32_t>(p + 4);
  uint32_t length = memory::load<uint32_t>(p + 8);
  uint8_t attributes = memory::load<uint8_t>(p + 12);
  uint8_t name_length = memory::load<uint8_t>(p + 13);
  if (at + 14 + name_length > buffer.size())
    return false;
  auto name_buffer = reinterpret_cast<const char*>(p + 14);

  if (node_l && !ReadEntry(buffer, node_l, parent, depth)) {
    return false;
  }

  auto name = std::string(name_buffer, name_length);
  auto entry = DiscImageEntry::Create(this, parent, name);
  entry->attributes_ = attributes | kFileAttributeReadOnly;
  entry->size_ = length;
  entry->allocation_size_ = rex::round_up(size_t(length), size_t(bytes_per_sector()));

  // Set to January 1, 1970 (UTC) in 100-nanosecond intervals
  entry->create_timestamp_ = 10000 * 11644473600000LL;
  entry->access_timestamp_ = 10000 * 11644473600000LL;
  entry->write_timestamp_ = 10000 * 11644473600000LL;

  if (attributes & kFileAttributeDirectory) {
    entry->data_offset_ = 0;
    entry->data_size_ = 0;
    if (length && !ReadDirectory(sector, length, entry.get(), depth + 1)) {
      return false;
    }
  } else {
    entry->data_offset_ = size_t(disc_info_.game_offset + sector * kXESectorSize);
    entry->data_size_ = length;
    ++file_count_;
    total_file_size_ += length;
    data_end_ = std::max<uint64_t>(data_end_, entry->data_offset_ + uint64_t(length));
  }

  parent->children_.emplace_back(std::move(entry));

  if (node_r && !ReadEntry(buffer, node_r, parent, depth)) {
    return false;
  }
  return true;
}

}  // namespace rex::filesystem
