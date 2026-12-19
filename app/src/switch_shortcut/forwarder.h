// tasm-nx (2026-12-19): the HOME Menu shortcut (Cemu-nx's forwarder installer, MPL-2.0; see forwarder.cpp).
#pragma once
#include <cstddef>
#include <string>

extern std::string g_forwarderSelfPath;

// Installs (or refreshes) a HOME Menu icon that starts selfNro (this NRO's path, argv[0]) with all four CPU cores and
// a game title's memory. The icon and name are the NRO's own. On failure, err says which step failed.
bool TasmInstallShortcut(const char *selfNro, char *err, std::size_t errSize);
