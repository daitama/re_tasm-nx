// tasm-nx (2026-12-14): tasm_wallpaper.h.
#include "tasm_wallpaper.h"

#include <cstdio>
#include <filesystem>
#include <memory>
#include <span>
#include <system_error>

#include <rex/filesystem/devices/disc_image_device.h>
#include <rex/filesystem/devices/disc_image_entry.h>
#include <rex/filesystem/devices/stfs_container_device.h>
#include <rex/filesystem/entry.h>
#include <rex/filesystem/file.h>
#include <rex/logging.h>

#include "tasm_disc_image.h"

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#endif
#include "../../sdk/thirdparty/stb/stb_image.h"
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace tasm {
using rex::X_STATUS;
namespace {

// The nxeart package as a file: the folder's own, or the disc image's copied to cache_file (kept for the next start;
// copied again when its size differs).
std::string PackageFile(const std::string& game_root, const std::string& cache_file) {
  std::error_code ec;
  const std::filesystem::path own = std::filesystem::path(game_root) / "nxeart";
  if (std::filesystem::is_regular_file(own, ec))
    return own.string();
  const std::string image = FindDiscImage(game_root);
  if (image.empty())
    return {};
  rex::filesystem::DiscImageDevice device("\\tasm_nxeart_disc", image);
  if (!device.Initialize())
    return {};
  // Read from the image directly, not through a File (tasm_disc_image.cpp: no block cache entry for a device that goes).
  auto* entry = static_cast<rex::filesystem::DiscImageEntry*>(
      const_cast<rex::filesystem::Entry*>(device.root())->ResolvePath("nxeart"));
  if (!entry || entry->data_size() == 0 || entry->data_size() > 16u * 1024 * 1024)
    return {};
  if (std::filesystem::file_size(cache_file, ec) == entry->data_size() && !ec)
    return cache_file;
  std::vector<uint8_t> bytes(size_t(entry->data_size()));
  if (!device.source()->Read(entry->data_offset(), bytes.data(), bytes.size()))
    return {};
  std::filesystem::create_directories(std::filesystem::path(cache_file).parent_path(), ec);
  FILE* f = std::fopen(cache_file.c_str(), "wb");
  if (!f)
    return {};
  const bool ok = std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
  std::fclose(f);
  return ok ? cache_file : std::string();
}

}  // namespace

Picture LoadNxeartPicture(const std::string& game_root, const std::string& cache_file, const char* name) {
  Picture out;
  const std::string package = PackageFile(game_root, cache_file);
  if (package.empty()) {
    REXLOG_INFO("start menu: wallpaper: no nxeart in {}", game_root);
    return out;
  }
  rex::filesystem::StfsContainerDevice device("\\tasm_nxeart", package);
  if (!device.Initialize()) {
    REXLOG_INFO("start menu: wallpaper: {} is not readable", package);
    return out;
  }
  rex::filesystem::Entry* entry = device.ResolvePath(name);
  rex::filesystem::File* file = nullptr;
  if (!entry || entry->size() == 0 || entry->size() > 8u * 1024 * 1024 ||
      entry->Open(rex::filesystem::FileAccess::kFileReadData, &file) != X_STATUS_SUCCESS || !file) {
    REXLOG_INFO("start menu: wallpaper: no {} in {}", name, package);
    return out;
  }
  std::vector<uint8_t> bytes(size_t(entry->size()));
  size_t got = 0;
  const X_STATUS status = file->ReadSync(std::span<uint8_t>(bytes.data(), bytes.size()), 0, &got);
  file->Destroy();
  if (status != X_STATUS_SUCCESS || got != bytes.size())
    return out;
  int w = 0, h = 0, n = 0;
  stbi_uc* pixels = stbi_load_from_memory(bytes.data(), int(bytes.size()), &w, &h, &n, 4);
  if (!pixels)
    return out;
  out.width = w;
  out.height = h;
  out.rgba.assign(pixels, pixels + size_t(w) * size_t(h) * 4);
  stbi_image_free(pixels);
  REXLOG_INFO("start menu: wallpaper: {} {}x{} from {}", name, w, h, package);
  return out;
}

}  // namespace tasm
