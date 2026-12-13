// tasm-nx (2026-12-08): whether the game's files are on the SD card (the start menu's list).
#pragma once

#include <string>

namespace tasm {

struct FileGroup {
  int found = 0, expected = 0;
  int other_size = 0;         // found, with another size than the disc's
  std::string first_missing;  // folder/name
  std::string first_other;
  bool builtin = false;       // tasm-nx (2026-12-14): the update: none on the card, the NRO's own (notes 85)
  bool Complete() const { return expected > 0 && found == expected; }
};

struct GameFiles {
  FileGroup program, update, data, video;  // Default.xex; Default.xexp (title update 2); Data; Video (with its folders)
  // tasm-nx (2026-12-12): the public NRO has no game shader; deko3d_glsl.bin beside it, made from the player's files.
  bool shaders_needed = false, shaders = true;
  // tasm-nx (2026-12-14, notes 86): the files come from a disc image in the folder (no Default.xex beside it), and
  // whether it is not this game's disc (another title or media id, unreadable, or cut short).
  std::string image;
  bool image_other = false;
  // Every file is there, and the program and its update are the ones this port was made from.
  bool Ready() const {
    return program.Complete() && program.other_size == 0 && update.Complete() && update.other_size == 0 && data.Complete() &&
           video.Complete() && shaders && !image_other;
  }
};

// The game folder to mount: `root` itself, or the disc image in it when no Default.xex is there.
std::string GamePath(const std::string& root);

// Reads the folders' listings only (names and sizes): quick, also from an SD card.
// Title update 2 of the game: the patch of Default.xex (0.0.0.6 to 0.0.2.6), next to it.
inline constexpr char kUpdateFile[] = "Default.xexp";
inline constexpr unsigned kUpdateSize = 1085440;
GameFiles CheckGameFiles(const std::string& root);

}  // namespace tasm
