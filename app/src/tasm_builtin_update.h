// tasm-nx (2026-12-14, docs/tasm-notes.md 85): title update 2's patch built into the NRO (tasm_builtin_update.cpp).
#pragma once

namespace tasm {

// The NRO carries the patch (TASM_BUILTIN_UPDATE at the build).
bool BuiltInUpdate();
// Hands it to the SDK, before the game's module is loaded.
void RegisterBuiltInUpdate();

}  // namespace tasm
