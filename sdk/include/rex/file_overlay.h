// tasm-nx (2026-12-08): a title's changes to its read-only game files, laid over them as they are read (the files stay
// as they are). The title gives one function, called with every read-only handle FileHandle::OpenExisting opened: it
// returns the handle, or its own around it.
#pragma once

#include <memory>

#include <rex/filesystem.h>

namespace rex::filesystem {

using OpenOverlay = std::unique_ptr<FileHandle> (*)(std::unique_ptr<FileHandle>);

// Before the game's files are opened.
void SetOpenOverlay(OpenOverlay overlay);

// tasm-nx (2026-12-14): the overlay over a file that is not a host file (one inside a disc image); `file` itself when
// there is none.
std::unique_ptr<FileHandle> ApplyOpenOverlay(std::unique_ptr<FileHandle> file);

}  // namespace rex::filesystem
