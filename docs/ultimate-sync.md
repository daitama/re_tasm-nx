# Sync with renut_nx_ultimate_base

| | |
| --- | --- |
| Base | https://github.com/ChanseyIsTheBest/renut_nx_ultimate_base |
| Base commit | `225f7fa4` (port 766), taken 2026-12-14 |
| Before it | `b724b9f6` (ports 392-393), the copy tasm-nx began from |
| How | a three-way merge a file at a time (docs/tasm-ultimate-notes.md) |

## Files that differ from the base on purpose

- TASM's own: `app/tasm_*`, `app/src/tasm_*`, `app/src/start_menu.*`, `app/src/game_menu*` (TASM's rows and text beside
  the base's), `app/fonts/syncopate/`, `docs/tasm-*.md`, `README.md`, `tools/run_ryujinx.ps1` (its data folder),
  `tools/build_switch_release.bat`, `app/renut_manifest.toml`, `pgo-inplace/` (TASM's profile).
- Katamari's lists not taken: `app/config/hot_edges.txt`, `app/config/hot_functions.txt`, `app/indirect_promotions.txt`,
  `app/indirect_no_cache.txt`, `app/src/cpu/hot/localized*.txt`, `app/src/cpu/hot/hand.txt`,
  `app/src/cpu/hot/prefetch_ahead.txt`, `app/src/cpu/hot/silent_stores.txt` (each game makes its own; none: no rules).
- Merged by hand, TASM's lines beside the base's (docs/tasm-ultimate-notes.md has each): `render/draw.cpp`,
  `render/surfaces.*`, `render/textures.*`, `backend/queued.cpp`, `backend/render_thread.cpp`, `guest/callbacks.cpp`,
  `guest/guest_records.cpp`, `d3d/d3d_native.h`, `perf/frame_stats.cpp`, `banjo_renut_select.cpp`,
  `banjo_renut_tuning.cpp`, `katamari_keys.cpp`, `renut_app.h`, `app/CMakeLists.txt`, `app/cmake/banjo_renut_gpu.cmake`,
  `sdk/src/core/threading_switch.cpp`, `sdk/src/ui/rex_app.cpp`, `host_path_file.cpp`, `switch_input_driver.cpp`,
  `user_module.cpp`, `tools/post_codegen.py`, `tools/deko3d_variant_cache.py`.
