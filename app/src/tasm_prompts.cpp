// tasm-nx (2026-12-12; the user: Kenney's glyphs, in the NRO itself): the button pictures and texts of tasm_prompts.bin
// (tools/tasm_prompts.py: no byte of the game) put into the player's packages as they are read. An NRO with the
// developer's own tasm_patch.bin (tasm_patch.cpp) uses that one instead. Compiled without LTO (the assembler's names).
#include "tasm_patch.h"

#if !defined(TASM_PATCH_FILE) && defined(TASM_PROMPTS_FILE) && defined(__SWITCH__)

#include <algorithm>
#include <chrono>
#include <cstring>
#include <iterator>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <strings.h>

#include <rex/cvar.h>
#include <rex/file_overlay.h>
#include <rex/logging.h>

#include "tasm_prompts_core.h"

REXCVAR_DECLARE(bool, input_xbox_layout);
REXCVAR_DECLARE(bool, input_nintendo_menus);  // sdk/src/ui/window_switch.cpp
REXCVAR_DEFINE_BOOL(tasm_switch_prompts, true, "Game",
                    "Nintendo button pictures and texts without the Xbox's names; false = the disc's own. Read at start");

__asm__(".section .rodata.tasm_prompts,\"a\"\n"
        ".balign 8\n"
        "tasm_prompts_begin:\n"
        ".incbin \"" TASM_PROMPTS_FILE "\"\n"
        "tasm_prompts_end:\n"
        ".previous\n");
extern "C" const uint8_t tasm_prompts_begin[] __attribute__((visibility("hidden")));
extern "C" const uint8_t tasm_prompts_end[] __attribute__((visibility("hidden")));

namespace {

using Ranges = std::vector<tasm::prompts::Range>;

class PatchedFile : public rex::filesystem::FileHandle {
public:
  PatchedFile(std::unique_ptr<FileHandle> file, const Ranges &ranges)
      : FileHandle(file->path()), file_(std::move(file)), ranges_(ranges) {}
  bool Read(size_t offset, void *buffer, size_t length, size_t *out) override {
    size_t got = 0;
    if (!file_->Read(offset, buffer, length, &got))
      return false;
    if (out)
      *out = got;
    const size_t end = offset + got;
    for (const auto &r : ranges_) {
      const size_t from = std::max<size_t>(offset, r.offset), to = std::min<size_t>(end, r.offset + r.bytes.size());
      if (from < to)
        std::memcpy(static_cast<uint8_t *>(buffer) + (from - offset), r.bytes.data() + (from - r.offset), to - from);
    }
    return true;
  }
  bool Write(size_t, const void *, size_t, size_t *) override { return false; }
  bool SetLength(size_t) override { return false; }
  void Flush() override {}

private:
  std::unique_ptr<FileHandle> file_;
  const Ranges &ranges_;
};

struct Entry {
  std::once_flag once;
  Ranges ranges;  // empty: the file is read as it is
};

// Once a file, at its first open (a file is opened often): the changed sectors, from the player's own.
void Make(const tasm::prompts::Patcher &patcher, const tasm::prompts::Head &h, rex::filesystem::FileHandle &file, Ranges &out) {
  const auto t0 = std::chrono::steady_clock::now();
  const auto read = [&](uint64_t at, void *to, size_t n) {
    size_t got = 0;
    std::memset(to, 0, n);
    return file.Read(size_t(at), to, n, &got) && got != 0;
  };
  std::vector<uint8_t> page(4096);
  uint8_t past[16];
  // Another release's or an already changed file is left alone.
  if (!read(0, page.data(), page.size()) || tasm::prompts::Fnv(page.data(), page.size()) != h.first_page ||
      !read(h.size - sizeof(past), past, sizeof(past))) {
    REXLOG_WARN("[tasm] {} is not the file the button pictures and texts were made for: read as it is", h.name);
    return;
  }
  std::string why;
  out = patcher.Build(h, read, why);
  size_t bytes = 0;
  for (const auto &r : out)
    bytes += r.bytes.size();
  if (out.empty())
    REXLOG_WARN("[tasm] {}: no button pictures and texts ({}): read as it is", h.name, why);
  else
    REXLOG_INFO("[tasm] {}: the button pictures and texts put in, {} KB in {:.0f} ms", h.name, bytes >> 10,
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
}

std::unique_ptr<rex::filesystem::FileHandle> Overlay(std::unique_ptr<rex::filesystem::FileHandle> file) {
  // tasm-nx (2026-12-19): the game menu's Button layout row: Xbox (input_nintendo_menus off) keeps the disc's pictures.
  static const bool on = REXCVAR_GET(tasm_switch_prompts) && REXCVAR_GET(input_nintendo_menus);
  static const uint32_t other = REXCVAR_GET(input_xbox_layout) ? 2u : 1u;
  if (!on || !file)
    return file;
  static tasm::prompts::Patcher patcher;
  static const bool opened = patcher.Open(tasm_prompts_begin, size_t(tasm_prompts_end - tasm_prompts_begin));
  static Entry entries[16];
  if (!opened)
    return file;
  const std::string name = file->path().filename().string();
  for (size_t i = 0; i < patcher.Files().size() && i < std::size(entries); ++i) {
    const auto &h = patcher.Files()[i];
    if (h.variant == other || strcasecmp(name.c_str(), h.name) != 0)
      continue;
    Entry &e = entries[i];
    std::call_once(e.once, [&] { Make(patcher, h, *file, e.ranges); });
    if (e.ranges.empty())
      return file;
    return std::make_unique<PatchedFile>(std::move(file), e.ranges);
  }
  return file;
}

}  // namespace

bool TasmPatchPresent() { return true; }
void TasmPatchInstall() { rex::filesystem::SetOpenOverlay(&Overlay); }

#elif !defined(TASM_PATCH_FILE)

bool TasmPatchPresent() { return false; }
void TasmPatchInstall() {}

#endif
