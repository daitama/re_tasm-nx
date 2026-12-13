// tasm-nx (2026-12-14, the user: "tanam saja TU2 di NRO"; docs/tasm-notes.md 85): title update 2's patch (Default.xexp,
// read from the local game folder when the NRO is built) inside the NRO, so a player with only the disc's files (an ISO
// or its extracted folder) runs the program this port was translated from. The SDK applies it to the disc's
// Default.xex when no Default.xexp is next to it (rex::system::SetBuiltInXexPatch); the patch's own digest check still
// refuses another program. The file is never in git (an exception the user made for the NRO only). No LTO: the
// assembler's names.
#include "tasm_builtin_update.h"

#if defined(TASM_BUILTIN_UPDATE_FILE)

#include <cstdint>

#include <rex/system/user_module.h>

__asm__(".section .rodata.tasm_update,\"a\"\n"
        ".balign 16\n"
        ".global tasm_update_begin\n"
        "tasm_update_begin:\n"
        ".incbin \"" TASM_BUILTIN_UPDATE_FILE "\"\n"
        ".global tasm_update_end\n"
        "tasm_update_end:\n"
        ".previous\n");
extern "C" const uint8_t tasm_update_begin[];
extern "C" const uint8_t tasm_update_end[];

namespace tasm {

bool BuiltInUpdate() { return true; }

void RegisterBuiltInUpdate() {
  rex::system::SetBuiltInXexPatch(tasm_update_begin, static_cast<size_t>(tasm_update_end - tasm_update_begin));
}

}  // namespace tasm

#else

namespace tasm {

bool BuiltInUpdate() { return false; }
void RegisterBuiltInUpdate() {}

}  // namespace tasm

#endif
