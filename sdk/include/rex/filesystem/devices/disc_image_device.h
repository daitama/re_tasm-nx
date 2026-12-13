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

#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include <rex/filesystem.h>
#include <rex/filesystem/device.h>

namespace rex::filesystem {

class DiscImageEntry;

// tasm-nx (2026-12-14): the image's bytes, read where they are (the Switch has no file mapping, and a disc is ~8 GB),
// from one file or from its parts in order (a FAT32 card holds at most 4 GB a file): name.iso, name.iso.0/.1/..., or
// name.part1.iso/.part2.iso/... Thread-safe (positioned reads).
class DiscImageSource {
 public:
  // The parts of the image whose first (or only) file is `path`, in order; empty when there is none.
  static std::vector<std::filesystem::path> Parts(const std::filesystem::path& path);
  static std::unique_ptr<DiscImageSource> Open(const std::filesystem::path& path);

  // The whole range, or false.
  bool Read(uint64_t offset, void* buffer, size_t length) const;
  uint64_t size() const { return size_; }
  const std::filesystem::path& path() const { return path_; }

 private:
  struct Part {
    std::unique_ptr<FileHandle> file;
    uint64_t start = 0, size = 0;
  };
  std::vector<Part> parts_;
  uint64_t size_ = 0;
  std::filesystem::path path_;
};

class DiscImageDevice : public Device {
 public:
  DiscImageDevice(const std::string_view mount_path, const std::filesystem::path& host_path);
  ~DiscImageDevice() override;

  bool Initialize() override;
  void Dump(string::StringBuffer* string_buffer) override;
  Entry* ResolvePath(const std::string_view path) override;

  struct DiscInfo {
    size_t game_offset;
    size_t root_sector;
    size_t root_size;
    size_t host_size;
  };

  const Entry* root() const { return root_entry_.get(); }
  uint64_t file_count() const { return file_count_; }
  uint64_t total_file_size() const { return total_file_size_; }
  // tasm-nx: the end of the last file's data (an image cut short is smaller than this).
  uint64_t data_end() const { return data_end_; }
  const DiscInfo& disc_info() const { return disc_info_; }
  const DiscImageSource* source() const { return source_.get(); }
  const std::filesystem::path& host_path() const { return host_path_; }

  const std::string& name() const override { return name_; }
  uint32_t attributes() const override { return 0; }
  uint32_t component_name_max_length() const override { return 255; }

  uint32_t total_allocation_units() const override {
    return uint32_t((source_ ? source_->size() : 0) / sectors_per_allocation_unit() / bytes_per_sector());
  }
  uint32_t available_allocation_units() const override { return 0; }
  uint32_t sectors_per_allocation_unit() const override { return 1; }
  uint32_t bytes_per_sector() const override { return 0x200; }

 private:
  enum class Error {
    kSuccess = 0,
    kErrorOutOfMemory = -1,
    kErrorReadError = -10,
    kErrorFileMismatch = -30,
    kErrorDamagedFile = -31,
  };

  std::string name_;
  std::filesystem::path host_path_;
  std::unique_ptr<Entry> root_entry_;
  std::unique_ptr<DiscImageSource> source_;
  DiscInfo disc_info_{};
  uint64_t file_count_ = 0;
  uint64_t total_file_size_ = 0;
  uint64_t data_end_ = 0;

  Error Verify();
  bool ReadDirectory(uint64_t sector, uint32_t length, DiscImageEntry* parent, int depth);
  bool ReadEntry(const std::vector<uint8_t>& buffer, uint16_t entry_ordinal, DiscImageEntry* parent, int depth);
};

}  // namespace rex::filesystem
