// Written by tools/make_qr.py (re_tasm-nx): the start menu's QR codes. Do not edit; run the script.
#pragma once
#include <cstdint>

namespace tasm {

struct QrCode {
  int size;                 // modules per side
  const char* text;
  const std::uint64_t* rows;  // one row per module line, bit x = column x (1 = dark)
};

inline constexpr std::uint64_t kQrSourceRows[29] = {
    0x000000001fc8ae7full, 0x0000000010579441ull, 0x0000000017468e5dull, 0x000000001744205dull,
    0x000000001745ce5dull, 0x0000000010498d41ull, 0x000000001fd5557full, 0x000000000006b200ull,
    0x0000000000a1cb69ull, 0x000000001250288bull, 0x000000000f396fd6ull, 0x000000000d0db29dull,
    0x000000001a73d0daull, 0x00000000003a7932ull, 0x000000001fd67a6bull, 0x000000000a761db4ull,
    0x0000000008972fceull, 0x0000000012f3608cull, 0x0000000019a242d9ull, 0x0000000019b7d998ull,
    0x0000000005f90b69ull, 0x000000001d1f5900ull, 0x0000000009561e7full, 0x000000000711d541ull,
    0x0000000019f21c5dull, 0x000000000fda295dull, 0x00000000171a625dull, 0x00000000093f0e41ull,
    0x000000000bf18b7full,
};
inline constexpr QrCode kQrSource{29, "https://github.com/daitama/re_tasm-nx", kQrSourceRows};

inline constexpr std::uint64_t kQrSupportRows[25] = {
    0x0000000001fd007full, 0x000000000104d841ull, 0x0000000001741b5dull, 0x000000000175b15dull,
    0x000000000175395dull, 0x000000000104ef41ull, 0x0000000001fd557full, 0x0000000000001700ull,
    0x00000000007dec7dull, 0x0000000000890887ull, 0x0000000001a3aa72ull, 0x000000000108cf02ull,
    0x0000000001d6e042ull, 0x0000000000a93713ull, 0x0000000001bfe37dull, 0x00000000011c520dull,
    0x00000000005fb0d5ull, 0x000000000031a300ull, 0x0000000001d5787full, 0x0000000000314b41ull,
    0x0000000001df8d5dull, 0x0000000001f7b75dull, 0x000000000163655dull, 0x00000000013db041ull,
    0x0000000001fad17full,
};
inline constexpr QrCode kQrSupport{25, "https://dnds.carrd.co/", kQrSupportRows};

}  // namespace tasm
