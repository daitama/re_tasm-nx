// tasm-nx (2026-12-12): app/src/tasm_prompts_core.h on the PC: the patched copy of each package, for a look and a read back.
//   clang++ -std=c++20 -O2 -Iapp/src tools/test_tasm_prompts.cpp -lz -o out/test_prompts.exe
//   out/test_prompts.exe app/src/tasm_prompts.bin <Data folder> <out folder> <variant 1 or 2>
#include <chrono>
#include <cstdio>
#include <cstdlib>

#include "tasm_prompts_core.h"

static std::vector<uint8_t> Load(const std::string& path) {
  std::vector<uint8_t> v;
  if (FILE* f = std::fopen(path.c_str(), "rb")) {
    std::fseek(f, 0, SEEK_END);
    v.resize(size_t(std::ftell(f)));
    std::fseek(f, 0, SEEK_SET);
    if (std::fread(v.data(), 1, v.size(), f) != v.size())
      v.clear();
    std::fclose(f);
  }
  return v;
}

int main(int argc, char** argv) {
  if (argc < 5)
    return 1;
  const auto blob = Load(argv[1]);
  tasm::prompts::Patcher p;
  if (!p.Open(blob.data(), blob.size()))
    return std::puts("the blob does not open"), 1;
  int bad = 0;
  for (const auto& f : p.Files()) {
    if (f.variant && f.variant != uint32_t(std::atoi(argv[4])))
      continue;
    auto file = Load(std::string(argv[2]) + "/" + f.name);
    if (file.size() != f.size || tasm::prompts::Fnv(file.data(), 4096) != f.first_page) {
      std::printf("%s: another file\n", f.name), ++bad;
      continue;
    }
    const auto t0 = std::chrono::steady_clock::now();
    std::string why;
    const auto ranges = p.Build(f, [&](uint64_t at, void* to, size_t n) {
      if (at >= file.size()) return false;
      std::memset(to, 0, n);
      std::memcpy(to, file.data() + at, std::min<size_t>(n, file.size() - at));
      return true;
    }, why);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    size_t bytes = 0;
    for (const auto& r : ranges) {
      std::memcpy(file.data() + r.offset, r.bytes.data(), r.bytes.size());
      bytes += r.bytes.size();
    }
    std::printf("%s: %zu ranges, %zu KB, %.0f ms %s\n", f.name, ranges.size(), bytes >> 10, ms, why.c_str());
    bad += ranges.empty();
    if (FILE* o = std::fopen((std::string(argv[3]) + "/" + f.name).c_str(), "wb")) {
      std::fwrite(file.data(), 1, file.size(), o);
      std::fclose(o);
    }
  }
  return bad;
}
