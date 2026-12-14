// tasm-nx (2026-12-14): the handheld and docked profiles of the graphics settings (board E). Each key of
// kModeKeys has a value for each mode: the player's file keeps the handheld one under the key itself (as before), and
// the docked ones in tasm_docked_profile ("key=value;key=value"; a key not there follows handheld). The renderer's
// per-frame latch calls ModeProfileTick with the console's mode: a change of mode sets the keys to that mode's values.
#pragma once

#include <string>

namespace tasm {

bool IsModeKey(const std::string& key);
// The value of a key in a mode (its raw text, as the key's flag takes it).
std::string ModeRaw(const std::string& key, bool docked);
// A menu's change: the mode's value, and the key itself when that mode is the console's now.
void ModeSet(const std::string& key, bool docked, const std::string& raw);
// tasm_docked_profile's text for the file (the docked values that differ from handheld or were set).
std::string DockedProfileText();
// The renderer's latch, every frame (any thread): a new mode applies its values.
void ModeProfileTick(bool docked);
// The mode the values now applied are for.
bool ModeProfileDocked();

}  // namespace tasm
