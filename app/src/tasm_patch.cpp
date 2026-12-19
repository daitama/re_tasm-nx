// tasm-nx (2026-12-08): the button icons and the texts of tools/tasm_patch.py, laid over the game's files as they are
// read. The files on the SD card stay as they came from the disc. Compiled without LTO (the assembler's names).
#include "tasm_patch.h"

#if defined(TASM_PATCH_FILE) && defined(__SWITCH__)

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>

#include <rex/cvar.h>
#include <rex/file_overlay.h>
#include <rex/logging.h>

REXCVAR_DECLARE(bool, input_xbox_layout);
REXCVAR_DECLARE(bool, input_nintendo_menus);  // sdk/src/ui/window_switch.cpp
REXCVAR_DEFINE_BOOL(tasm_switch_prompts, true, "Game",
                    "Nintendo button pictures and texts without the Xbox's names, when this NRO has them (tools/"
                    "tasm_patch.py); false = the disc's own. Read at start");

__asm__(".section .rodata.tasm_patch,\"a\"\n"
        ".balign 8\n"
        "tasm_patch_begin:\n"
        ".incbin \"" TASM_PATCH_FILE "\"\n"
        "tasm_patch_end:\n"
        ".previous\n");
extern "C" const uint8_t tasm_patch_begin[] __attribute__((visibility("hidden")));

namespace {

struct Head {
  char name[24];
  uint32_t variant;  // 0 any, 1 the icons by position, 2 by letter (input_xbox_layout = false)
  uint32_t ranges;
  uint64_t size;
  uint64_t first_page;  // FNV-1a of the original's first 4096 bytes
};
static_assert(sizeof(Head) == 48);
struct Range {
  uint32_t file, offset, length, data;
};

uint32_t Files() { return reinterpret_cast<const uint32_t *>(tasm_patch_begin)[2]; }
uint32_t Ranges() { return reinterpret_cast<const uint32_t *>(tasm_patch_begin)[3]; }
const Head *Heads() { return reinterpret_cast<const Head *>(tasm_patch_begin + 16); }
const Range *Table() { return reinterpret_cast<const Range *>(Heads() + Files()); }

class PatchedFile : public rex::filesystem::FileHandle {
public:
  PatchedFile(std::unique_ptr<FileHandle> file, uint32_t index) : FileHandle(file->path()), file_(std::move(file)), index_(index) {}
  bool Read(size_t offset, void *buffer, size_t length, size_t *out) override {
    if (!file_->Read(offset, buffer, length, out))
      return false;
    const size_t end = offset + (out ? *out : length);
    for (const Range *r = Table(), *last = r + Ranges(); r != last; ++r) {
      if (r->file != index_)
        continue;
      const size_t from = std::max<size_t>(offset, r->offset), to = std::min<size_t>(end, size_t(r->offset) + r->length);
      if (from < to)
        std::memcpy(static_cast<uint8_t *>(buffer) + (from - offset), tasm_patch_begin + r->data + (from - r->offset), to - from);
    }
    return true;
  }
  bool Write(size_t, const void *, size_t, size_t *) override { return false; }
  bool SetLength(size_t) override { return false; }
  void Flush() override {}

private:
  std::unique_ptr<FileHandle> file_;
  uint32_t index_;
};

std::unique_ptr<rex::filesystem::FileHandle> Overlay(std::unique_ptr<rex::filesystem::FileHandle> file) {
  // tasm-nx (2026-12-19): the game menu's Button layout row: Xbox (input_nintendo_menus off) keeps the disc's pictures.
  static const bool on = REXCVAR_GET(tasm_switch_prompts) && REXCVAR_GET(input_nintendo_menus);
  static const uint32_t other = REXCVAR_GET(input_xbox_layout) ? 2u : 1u;
  if (!on)
    return file;
  const std::string name = file->path().filename().string();
  for (uint32_t i = 0; i < Files(); ++i) {
    const Head &h = Heads()[i];
    if (h.variant == other || strcasecmp(name.c_str(), h.name) != 0)
      continue;
    // Another release's or an already changed file is left alone. (The answer once a file: a file is opened often.)
    static int8_t known[16] = {};
    int8_t &k = known[i & 15];
    if (__atomic_load_n(&k, __ATOMIC_RELAXED) == 0) {
      static thread_local uint8_t page[4096];
      size_t n = 0, past = 0;
      uint64_t hash = 0xCBF29CE484222325ull;
      bool same = file->Read(0, page, sizeof(page), &n) && n == sizeof(page);
      for (uint8_t b : page)
        hash = (hash ^ b) * 0x100000001B3ull;
      same = same && hash == h.first_page && file->Read(h.size - 16, page, 16, &past) && past == 16;
      __atomic_store_n(&k, int8_t(same ? 1 : -1), __ATOMIC_RELAXED);
      if (same)
        REXLOG_INFO("[tasm] {}: this NRO's button pictures and texts are laid over it", name);
      else
        REXLOG_WARN("[tasm] {} is not the file this NRO's button pictures and texts were made for: read as it is", name);
    }
    if (__atomic_load_n(&k, __ATOMIC_RELAXED) > 0)
      return std::make_unique<PatchedFile>(std::move(file), i);
    return file;
  }
  return file;
}

}  // namespace

bool TasmPatchPresent() { return true; }
void TasmPatchInstall() { rex::filesystem::SetOpenOverlay(&Overlay); }

#endif  // else tasm_prompts.cpp
