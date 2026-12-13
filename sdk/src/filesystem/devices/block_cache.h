// tasm-nx (2026-12-07): the shared block cache of the read-only game files, with a block read ahead. block_cache.cpp.
#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <span>

#include <rex/filesystem.h>

namespace rex::filesystem::block_cache {

// Whether it is on (tasm_io_blocks_mb), read once.
bool On();

// An id for the file at a host path; 0 when the cache is off.
uint32_t IdOf(const std::filesystem::path& host_path);
// tasm-nx (2026-12-14): the same for a file that is not a host file (one inside a disc image): the read-ahead opens it
// with `open` instead of by its path.
uint32_t IdOf(const std::filesystem::path& path, std::function<std::unique_ptr<FileHandle>()> open);

// Serves a read of at most 64 KB whole from the cache, bringing its blocks from the SD with `file` when they are not
// there. False: nothing was answered (too large, past the end of the file, an error): the caller reads as it would
// without the cache.
bool Read(FileHandle* file, uint32_t id, uint64_t file_size, std::span<uint8_t> buffer, uint64_t offset);

// Memory is short: gives back all but a few blocks, and holds the cache there for a few seconds. The bytes freed.
uint64_t Trim();

}  // namespace rex::filesystem::block_cache
