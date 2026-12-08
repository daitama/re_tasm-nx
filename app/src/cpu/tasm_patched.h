// tasm-nx (2026-12-09): the game functions that tools/tasm_texture_heap.py, tasm_shadows.py, tasm_dlc.py and tasm_job_queue.py change in
// the generated code after the machine copies are made. A copy of one (its own, or inside another function's copy) would not
// have the change: tools/localize_native.py and tools/switch_hot_bulk.py leave out every address a source names, so this
// list keeps them out. tools/tasm_patched_check.py (the last step of post_codegen.py) stops when one got in.
#pragma once
#include <cstdint>

inline constexpr uint32_t kTasmPatchedFunctions[] = {
    0x82428820, 0x8248BA90, 0x82702378, 0x82708A08, 0x8271E760, 0x827864E8, 0x82786C38,
    0x82786D20, 0x827872D0, 0x82787570, 0x82787760, 0x82787AA0, 0x827F6458,
    0x827F6B98, 0x828A9910, 0x82904C40, 0x82978ED0, 0x8297F1D8, 0x82A676A8,
    0x82A87B80, 0x82A87E38, 0x82A886B0, 0x82A887B8,
};
