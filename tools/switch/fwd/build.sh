#!/bin/sh
# tasm-nx (2026-12-19): the HOME Menu shortcut's loader (nx-hbloader, ISC, see LICENSE.md; from Cemu-nx's
# switch_launcher/fwd by NaGaa95, its config folder and exit string changed to tasm-nx's). Builds bin/hbl.nso and
# bin/hbl.npdm, which app/src/switch_shortcut/forwarder.cpp embeds. Run from this folder with devkitA64 and libnx.
set -e
D=${DEVKITPRO:-C:/devkitPro}
export DEVKITPRO=$D
mkdir -p bin
"$D/devkitA64/bin/aarch64-none-elf-gcc" main.c trampoline.s -o bin/hbl.elf -specs="$D/libnx/switch.specs" \
  -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE -O2 -DNDEBUG -Wall -Wextra -ffunction-sections \
  -fdata-sections -fno-ident -I"$D/libnx/include" -D__SWITCH__ '-DVERSION="1.0.0"' -L"$D/libnx/lib" -lnx \
  -Wl,--gc-sections -Wl,--build-id=none -Wl,--wrap,exit
"$D/tools/bin/elf2nso" bin/hbl.elf bin/hbl.nso
"$D/tools/bin/npdmtool" hbl.json bin/hbl.npdm
rm -f bin/hbl.elf
