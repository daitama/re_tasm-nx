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

#include <rex/filesystem/devices/disc_image_file.h>

#include <algorithm>

#include <rex/file_overlay.h>
#include <rex/filesystem/devices/disc_image_device.h>
#include <rex/filesystem/devices/disc_image_entry.h>

#include "block_cache.h"

namespace rex::filesystem {

namespace {

// One file's bytes inside the image. Its path is the image's path with the file's own under it, so the open overlay
// knows it by name (tasm_patch.cpp) and the block cache has an id for it.
class DiscImageSlice : public FileHandle {
 public:
  DiscImageSlice(const std::filesystem::path& path, const DiscImageSource* source, uint64_t offset, uint64_t size)
      : FileHandle(path), source_(source), offset_(offset), size_(size) {}
  bool Read(size_t file_offset, void* buffer, size_t length, size_t* out) override {
    if (file_offset > size_)
      return false;
    const size_t n = size_t(std::min<uint64_t>(length, size_ - file_offset));
    if (n && !source_->Read(offset_ + file_offset, buffer, n))
      return false;
    if (out)
      *out = n;
    return true;
  }
  bool Write(size_t, const void*, size_t, size_t*) override { return false; }
  bool SetLength(size_t) override { return false; }
  void Flush() override {}

 private:
  const DiscImageSource* source_;
  uint64_t offset_, size_;
};

std::filesystem::path SlicePath(const DiscImageDevice* device, const DiscImageEntry* entry) {
  std::string inner = entry->path();
  std::replace(inner.begin(), inner.end(), '\\', '/');
  return device->host_path() / inner;
}

}  // namespace

DiscImageFile::DiscImageFile(uint32_t file_access, DiscImageEntry* entry)
    : File(file_access, entry), entry_(entry) {
  auto* device = static_cast<DiscImageDevice*>(entry->device());
  const std::filesystem::path path = SlicePath(device, entry);
  const DiscImageSource* source = device->source();
  const uint64_t offset = entry->data_offset(), size = entry->data_size();
  handle_ = ApplyOpenOverlay(std::make_unique<DiscImageSlice>(path, source, offset, size));
  // The block cache's read-ahead thread opens the file again by itself: the same slice through the same overlay, as
  // FileHandle::OpenExisting gives it for a host file.
  block_id_ = block_cache::IdOf(path, [source, path, offset, size] {
    return ApplyOpenOverlay(std::make_unique<DiscImageSlice>(path, source, offset, size));
  });
}

DiscImageFile::~DiscImageFile() = default;

void DiscImageFile::Destroy() {
  delete this;
}

X_STATUS DiscImageFile::ReadSync(std::span<uint8_t> buffer, size_t byte_offset,
                                 size_t* out_bytes_read) {
  if (byte_offset >= entry_->size()) {
    return X_STATUS_END_OF_FILE;
  }
  const size_t length = std::min(buffer.size(), entry_->data_size() - byte_offset);
  std::span<uint8_t> part = buffer.first(length);
  if (block_id_ && block_cache::Read(handle_.get(), block_id_, entry_->data_size(), part, byte_offset)) {
    *out_bytes_read = length;
    return X_STATUS_SUCCESS;
  }
  size_t n = 0;
  if (!handle_->Read(byte_offset, part.data(), length, &n)) {
    return X_STATUS_UNSUCCESSFUL;
  }
  *out_bytes_read = n;
  return X_STATUS_SUCCESS;
}

}  // namespace rex::filesystem
