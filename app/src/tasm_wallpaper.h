// tasm-nx (2026-12-14, the user's board E: "gambar wallpaper tersebut akan aktif ketika game sudah terinstall/file game
// tersedia untuk dibaca"): the start menu's wallpaper, read from the player's own disc: its nxeart (the Xbox 360
// dashboard theme, an STFS package) holds nxeslot.jpg, the key art (420x320). Nothing of it is in the NRO or in git.
// Plain types only, as tasm_disc_image.h (the SDK's headers clash with switch.h's).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace tasm {

struct Picture {
  int width = 0, height = 0;
  std::vector<uint8_t> rgba;  // width * height * 4
  bool empty() const { return rgba.empty(); }
};

// `name` (nxeslot.jpg, nxebg.jpg) from the nxeart in `game_root`, or in the disc image there (copied once to
// `cache_file`: the package reader needs a file). Empty: no nxeart, or not readable.
Picture LoadNxeartPicture(const std::string& game_root, const std::string& cache_file, const char* name);

}  // namespace tasm
