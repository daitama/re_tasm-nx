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

#include <rex/filesystem/devices/disc_image_entry.h>
#include <rex/filesystem/devices/disc_image_file.h>

#include <rex/string.h>

namespace rex::filesystem {

DiscImageEntry::DiscImageEntry(Device* device, Entry* parent, const std::string_view path)
    : Entry(device, parent, path), data_offset_(0), data_size_(0) {}

DiscImageEntry::~DiscImageEntry() = default;

std::unique_ptr<DiscImageEntry> DiscImageEntry::Create(Device* device, Entry* parent,
                                                       const std::string_view name) {
  auto path = rex::string::utf8_join_guest_paths(parent->path(), name);
  return std::make_unique<DiscImageEntry>(device, parent, path);
}

X_STATUS DiscImageEntry::Open(uint32_t desired_access, File** out_file) {
  *out_file = new DiscImageFile(desired_access, this);
  return X_STATUS_SUCCESS;
}

}  // namespace rex::filesystem
