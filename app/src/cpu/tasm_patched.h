// tasm-nx (2026-12-09): the game functions that tools/tasm_texture_heap.py, tasm_shadows.py, tasm_city_life.py, tasm_dlc.py and tasm_job_queue.py change in
// the generated code after the machine copies are made. A copy of one (its own, or inside another function's copy) would not
// have the change: tools/localize_native.py and tools/switch_hot_bulk.py leave out every address a source names, so this
// list keeps them out. tools/tasm_patched_check.py (the last step of post_codegen.py) stops when one got in.
#pragma once
#include <cstdint>

inline constexpr uint32_t kTasmPatchedFunctions[] = {
    0x8243AA30, 0x8271BD70, 0x82722400, 0x82738158, 0x8279FFC0, 0x827A0710,
    0x827A07F8, 0x827A0DA8, 0x827A1048, 0x827A1238, 0x827A1578, 0x828102B0,
    0x828109F0, 0x828C3958, 0x8291ED28, 0x82992FF0, 0x829992F8, 0x82A81810,
    0x82AA1CE8, 0x82AA1FA0, 0x82AA2818, 0x82AA2920, 0x823B2C78, 0x8298F190, 0x8282E378, 0x8282C428, 0x82843338, 0x82840B58, 0x8283C228, 0x827AB890, 0x827AB8C8, 0x827ABCC0, 0x827ABD20, 0x8249E528, 0x827AB928, 0x827AB988,
};
