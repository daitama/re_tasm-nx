// tasm-nx (2026-12-12): the Nintendo button pictures and texts of app/src/tasm_prompts.bin (tools/tasm_prompts.py) put
// into the player's own .pkz packages as they are read. The blob holds this project's and Kenney's (CC0) pictures, the
// words put into the texts and where they go: no byte of the game. The changed sectors are made here from the player's
// file: inflated, edited, deflated again into as many sectors, so nothing in the file moves.
// No SDK header: tools/test_tasm_prompts.cpp runs it on the PC. The formats: docs/tasm-notes.md 42 and 79.
#pragma once

#include <zlib.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace tasm::prompts {

// All little endian. "TASMPRO1", files, operations, data size, packed data size; Head[files]; Op[operations]; the data
// as one zlib stream.
struct BlobHeader {
  char magic[8];
  uint32_t files, ops, data_size, packed_size;
};
struct Head {
  char name[24];
  uint32_t variant;  // 0 any, 1 the buttons by position, 2 by letter (input_xbox_layout = false)
  uint32_t first_op, ops, reserved;
  uint64_t size;
  uint64_t first_page;  // FNV-1a of the original's first 4096 bytes
};
static_assert(sizeof(BlobHeader) == 24 && sizeof(Head) == 56);
enum : uint32_t { kSprite = 1, kText = 2 };
struct Op {
  uint32_t kind;
  uint32_t offset;       // in the package's inflated data: the texture level's first byte, or the text's
  uint32_t data;         // in the blob's data
  uint32_t length;       // kText: the text's UTF-16 units; kSprite: bytes a block, 16 BC3 or 8 BC1
  uint32_t pitch;        // kSprite: the level's width in blocks; kText: pieces
  uint16_t x, y, w, h;   // kSprite, pixels. RGBA in the data
  uint32_t over;         // kSprite: 1 laid over the picture by its alpha, 0 in its place
};
static_assert(sizeof(Op) == 32);
// kText's data: for each piece u16 at, cut, count, then count units: the old text's [at, at + cut) becomes them.

struct Range {
  uint64_t offset;
  std::vector<uint8_t> bytes;
};
using Reader = std::function<bool(uint64_t offset, void* buffer, size_t length)>;

inline uint32_t Be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
inline void PutBe32(uint8_t* p, uint32_t v) {
  p[0] = uint8_t(v >> 24), p[1] = uint8_t(v >> 16), p[2] = uint8_t(v >> 8), p[3] = uint8_t(v);
}

// The Xbox 360's 2D tiled address of a block.
inline uint32_t Tiled(uint32_t bx, uint32_t by, uint32_t pitch, uint32_t bytes) {
  const uint32_t lb = bytes == 16 ? 4 : 3;
  const uint32_t mac = ((bx >> 5) + (by >> 5) * (((pitch + 31) & ~31u) >> 5)) << (lb + 7);
  const uint32_t mic = ((bx & 7) + ((by & 6) << 2)) << lb;
  const uint32_t off = mac + ((mic & ~0xFu) << 1) + (mic & 0xF) + ((by & 8) << (3 + lb)) + ((by & 1) << 4);
  return ((off & ~0x1FFu) << 3) + ((off & 0x1C0) << 2) + (off & 0x3F) + ((by & 16) << 7) +
         (((((by & 8) >> 2) + (bx >> 3)) & 3) << 6);
}

inline void Rgb565(uint32_t c, int out[3]) {
  out[0] = int(c >> 11) * 255 / 31, out[1] = int((c >> 5) & 63) * 255 / 63, out[2] = int(c & 31) * 255 / 31;
}

inline void Palette(uint32_t c0, uint32_t c1, bool four, int pal[4][3]) {
  Rgb565(c0, pal[0]);
  Rgb565(c1, pal[1]);
  for (int k = 0; k < 3; ++k) {
    pal[2][k] = four ? (2 * pal[0][k] + pal[1][k]) / 3 : (pal[0][k] + pal[1][k]) / 2;
    pal[3][k] = four ? (pal[0][k] + 2 * pal[1][k]) / 3 : 0;
  }
}

inline void AlphaRamp(int a0, int a1, int ramp[8]) {
  ramp[0] = a0, ramp[1] = a1;
  for (int k = 1; k < 7; ++k)
    ramp[k + 1] = a0 > a1 ? ((7 - k) * a0 + k * a1) / 7 : k <= 4 ? ((5 - k) * a0 + k * a1) / 5 : k == 5 ? 0 : 255;
}

inline void DecodeBlock(const uint8_t* b, uint32_t bytes, uint8_t px[16][4]) {
  int ramp[8];
  uint64_t alpha = 0;
  const uint8_t* c = b;
  if (bytes == 16) {
    AlphaRamp(b[0], b[1], ramp);
    for (int k = 0; k < 6; ++k)
      alpha |= uint64_t(b[2 + k]) << (8 * k);
    c = b + 8;
  }
  const uint32_t c0 = c[0] | c[1] << 8, c1 = c[2] | c[3] << 8;
  int pal[4][3];
  Palette(c0, c1, bytes == 16 || c0 > c1, pal);
  for (int i = 0; i < 16; ++i) {
    const int s = (c[4 + i / 4] >> (2 * (i & 3))) & 3;
    for (int k = 0; k < 3; ++k)
      px[i][k] = uint8_t(pal[s][k]);
    px[i][3] = bytes == 16 ? uint8_t(ramp[(alpha >> (3 * i)) & 7]) : (c0 <= c1 && s == 3) ? 0 : 255;
  }
}

// The colours along their main axis, weighted by alpha; the ends of the range, also drawn in a little, are tried.
inline void EncodeBlock(const uint8_t px[16][4], uint32_t bytes, uint8_t* b) {
  uint8_t* c = b;
  if (bytes == 16) {
    int lo = 255, hi = 0, ramp[8];
    for (int i = 0; i < 16; ++i)
      lo = std::min<int>(lo, px[i][3]), hi = std::max<int>(hi, px[i][3]);
    uint64_t bits = 0;
    if (lo != hi) {
      AlphaRamp(hi, lo, ramp);
      for (int i = 0; i < 16; ++i) {
        int best = 0;
        for (int k = 1; k < 8; ++k)
          if (std::abs(ramp[k] - px[i][3]) < std::abs(ramp[best] - px[i][3]))
            best = k;
        bits |= uint64_t(best) << (3 * i);
      }
    }
    b[0] = uint8_t(hi), b[1] = uint8_t(lo);
    for (int k = 0; k < 6; ++k)
      b[2 + k] = uint8_t(bits >> (8 * k));
    c = b + 8;
  }
  float w[16], total = 0, mean[3] = {}, cov[6] = {};
  for (int i = 0; i < 16; ++i) {
    w[i] = (bytes == 16 ? px[i][3] / 255.0f : 1.0f) + 0.02f;
    total += w[i];
    for (int k = 0; k < 3; ++k)
      mean[k] += w[i] * px[i][k];
  }
  for (float& m : mean)
    m /= total;
  for (int i = 0; i < 16; ++i) {
    const float d[3] = {px[i][0] - mean[0], px[i][1] - mean[1], px[i][2] - mean[2]};
    cov[0] += w[i] * d[0] * d[0], cov[1] += w[i] * d[0] * d[1], cov[2] += w[i] * d[0] * d[2];
    cov[3] += w[i] * d[1] * d[1], cov[4] += w[i] * d[1] * d[2], cov[5] += w[i] * d[2] * d[2];
  }
  // The row with the largest diagonal is never at right angles to the main axis.
  float axis[3] = {cov[0], cov[1], cov[2]};
  if (cov[3] > cov[0] && cov[3] >= cov[5])
    axis[0] = cov[1], axis[1] = cov[3], axis[2] = cov[4];
  else if (cov[5] > cov[0])
    axis[0] = cov[2], axis[1] = cov[4], axis[2] = cov[5];
  for (int n = 0; n < 8; ++n) {
    const float v[3] = {cov[0] * axis[0] + cov[1] * axis[1] + cov[2] * axis[2],
                        cov[1] * axis[0] + cov[3] * axis[1] + cov[4] * axis[2],
                        cov[2] * axis[0] + cov[4] * axis[1] + cov[5] * axis[2]};
    const float m = std::max({std::abs(v[0]), std::abs(v[1]), std::abs(v[2]), 1e-6f});
    axis[0] = v[0] / m, axis[1] = v[1] / m, axis[2] = v[2] / m;
  }
  const float len = axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2];
  float lo = 0, hi = 0;
  bool any = false;
  for (int pass = 0; pass < 2 && !any; ++pass) {
    for (int i = 0; i < 16; ++i) {
      if (pass == 0 && bytes == 16 && px[i][3] <= 8)
        continue;
      const float t = len < 1e-9f ? 0.0f
                                  : ((px[i][0] - mean[0]) * axis[0] + (px[i][1] - mean[1]) * axis[1] +
                                     (px[i][2] - mean[2]) * axis[2]) / len;
      lo = any ? std::min(lo, t) : t, hi = any ? std::max(hi, t) : t;
      any = true;
    }
  }
  float best = -1;
  for (const float shrink : {0.0f, 0.04f, 0.1f}) {
    const float ends[2] = {hi - (hi - lo) * shrink, lo + (hi - lo) * shrink};
    uint32_t q[2];
    for (int e = 0; e < 2; ++e) {
      static constexpr int kMax[3] = {31, 63, 31};
      int v[3];
      for (int k = 0; k < 3; ++k)
        v[k] = std::clamp(int((mean[k] + axis[k] * ends[e]) * float(kMax[k]) / 255.0f + 0.5f), 0, kMax[k]);
      q[e] = uint32_t(v[0] << 11 | v[1] << 5 | v[2]);
    }
    const uint32_t c0 = std::max(q[0], q[1]), c1 = std::min(q[0], q[1]);
    int pal[4][3];
    Palette(c0, c1, true, pal);
    float error = 0;
    uint32_t idx = 0;
    for (int i = 0; i < 16; ++i) {
      int near = 0, dist = 1 << 30;
      for (int k = 0; k < (c0 == c1 ? 1 : 4); ++k) {
        const int r = px[i][0] - pal[k][0], g = px[i][1] - pal[k][1], bl = px[i][2] - pal[k][2];
        const int d = r * r + g * g + bl * bl;
        if (d < dist)
          dist = d, near = k;
      }
      idx |= uint32_t(near) << (2 * i);
      error += float(dist) * w[i];
    }
    if (best < 0 || error < best) {
      best = error;
      c[0] = uint8_t(c0), c[1] = uint8_t(c0 >> 8), c[2] = uint8_t(c1), c[3] = uint8_t(c1 >> 8);
      for (int k = 0; k < 4; ++k)
        c[4 + k] = uint8_t(idx >> (8 * k));
    }
  }
}

class Patcher {
 public:
  // Null when the blob is not one this build reads.
  bool Open(const uint8_t* blob, size_t size) {
    if (size < sizeof(BlobHeader))
      return false;
    std::memcpy(&head_, blob, sizeof(head_));
    const uint64_t at = sizeof(BlobHeader) + uint64_t(head_.files) * sizeof(Head) + uint64_t(head_.ops) * sizeof(Op);
    if (std::memcmp(head_.magic, "TASMPRO1", 8) != 0 || at + head_.packed_size > size)
      return false;
    files_.resize(head_.files);
    ops_.resize(head_.ops);
    data_.resize(head_.data_size);
    std::memcpy(files_.data(), blob + sizeof(BlobHeader), files_.size() * sizeof(Head));
    std::memcpy(ops_.data(), blob + sizeof(BlobHeader) + files_.size() * sizeof(Head), ops_.size() * sizeof(Op));
    uLongf n = uLongf(data_.size());
    return uncompress(data_.data(), &n, blob + at, uLong(head_.packed_size)) == Z_OK && n == data_.size();
  }
  const std::vector<Head>& Files() const { return files_; }

  // The file's new bytes. Empty: it could not be done (`why` says), and the file is read as it is.
  std::vector<Range> Build(const Head& f, const Reader& read, std::string& why) const {
    std::vector<uint8_t> raw(28);
    if (!read(0, raw.data(), raw.size()) || Be32(raw.data()) != 0xBABEB1B0)
      return why = "not a package", std::vector<Range>();
    const uint32_t sector = Be32(&raw[4]), header = Be32(&raw[8]), largest = Be32(&raw[12]), n = Be32(&raw[16]);
    uint32_t compressed = Be32(&raw[20]);
    const uint32_t size = Be32(&raw[24]), pages = uint32_t((uint64_t(size) + sector - 1) / std::max(sector, 1u));
    if (sector < 4096 || sector > (1u << 20) || largest > (4u << 20) || n == 0 || header < 28 + 4ull * n + 4ull * pages ||
        header > (16u << 20) || header + uint64_t(n) * sector > f.size + sector)
      return why = "an unexpected header", std::vector<Range>();
    raw.resize(header);
    if (!read(0, raw.data(), header))
      return why = "the header cannot be read", std::vector<Range>();
    std::vector<uint32_t> ends(n);
    for (uint32_t i = 0; i < n; ++i) {
      ends[i] = Be32(&raw[28 + 4 * i]);
      if (ends[i] > size || (i && ends[i] <= ends[i - 1]) || ends[i] - (i ? ends[i - 1] : 0) > largest)
        return why = "unexpected sectors", std::vector<Range>();
    }
    if (ends[n - 1] != size)
      return why = "unexpected sectors", std::vector<Range>();
    const std::vector<uint32_t> old_ends = ends;

    // The sectors the operations touch.
    std::vector<bool> touched(n, false);
    for (uint32_t i = 0; i < f.ops; ++i)
      if (!Touch(ops_[f.first_op + i], old_ends, touched))
        return why = "an edit outside the data", std::vector<Range>();

    std::vector<Range> out;
    for (uint32_t i = 0; i < n;) {
      if (!touched[i]) {
        ++i;
        continue;
      }
      uint32_t last = i;
      while (last + 1 < n && touched[last + 1])
        ++last;
      const uint32_t start = i ? old_ends[i - 1] : 0;
      std::vector<uint8_t> data, packed;
      for (uint32_t s = i; s <= last; ++s)
        if (!Inflate(read, header + uint64_t(s) * sector, sector, old_ends[s] - (s ? old_ends[s - 1] : 0), data))
          return why = "a sector does not inflate", std::vector<Range>();
      for (uint32_t k = 0; k < f.ops; ++k)
        Apply(ops_[f.first_op + k], start, data);
      // Into the same number of sectors. When they do not hold it, the next one joins (its own is seldom full).
      uint32_t tail = 0;
      std::vector<uint32_t> cut;
      while (!Pack(data, start, old_ends, i, last, sector, largest, packed, cut, tail)) {
        if (last + 1 >= n || touched[last + 1] || last - i > 64)
          return why = "no room for the edits", std::vector<Range>();
        ++last;
        if (!Inflate(read, header + uint64_t(last) * sector, sector, old_ends[last] - old_ends[last - 1], data))
          return why = "a sector does not inflate", std::vector<Range>();
      }
      std::copy(cut.begin(), cut.end(), ends.begin() + i);
      if (last == n - 1)
        compressed = (n - 1) * sector + tail;
      const uint64_t at = header + uint64_t(i) * sector;
      if (at >= f.size)
        return why = "an unexpected file size", std::vector<Range>();
      packed.resize(size_t(std::min<uint64_t>(packed.size(), f.size - at)));
      out.push_back({at, std::move(packed)});
      i = last + 1;
    }
    PutBe32(&raw[20], compressed);
    for (uint32_t i = 0; i < n; ++i)
      PutBe32(&raw[28 + 4 * i], ends[i]);
    for (uint32_t p = 0, s = 0; p < pages; ++p) {  // the sector that holds each page's last byte
      while (s < n - 1 && ends[s] < (uint64_t(p) + 1) * sector)
        ++s;
      PutBe32(&raw[28 + 4 * (n + p)], s);
    }
    out.insert(out.begin(), Range{0, std::move(raw)});
    return out;
  }

 private:
  static bool Inflate(const Reader& read, uint64_t at, uint32_t sector, uint32_t want, std::vector<uint8_t>& out) {
    std::vector<uint8_t> in(sector);
    // The last sector may end with the file: what is missing is padding.
    if (!read(at, in.data(), in.size()))
      return false;
    const size_t had = out.size();
    out.resize(had + want);
    z_stream z{};
    if (inflateInit(&z) != Z_OK)
      return false;
    z.next_in = in.data(), z.avail_in = uInt(in.size());
    z.next_out = out.data() + had, z.avail_out = want;
    while (z.avail_out && inflate(&z, Z_SYNC_FLUSH) == Z_OK) {
    }
    const bool ok = z.avail_out == 0;
    inflateEnd(&z);
    return ok;
  }

  static bool Mark(uint64_t from, uint64_t to, const std::vector<uint32_t>& ends, std::vector<bool>& touched) {
    if (to > ends.back())
      return false;
    for (size_t s = std::upper_bound(ends.begin(), ends.end(), uint32_t(from)) - ends.begin(); s < ends.size(); ++s) {
      touched[s] = true;
      if (ends[s] >= to)
        break;
    }
    return true;
  }
  bool Touch(const Op& o, const std::vector<uint32_t>& ends, std::vector<bool>& touched) const {
    if (o.kind == kText)
      return Mark(o.offset, uint64_t(o.offset) + 2ull * o.length, ends, touched);
    if (o.kind != kSprite || !o.w || !o.h || (o.length != 8 && o.length != 16) ||
        uint64_t(o.data) + 4ull * o.w * o.h > data_.size())
      return false;
    for (uint32_t y = o.y / 4; y <= uint32_t(o.y + o.h - 1) / 4; ++y)
      for (uint32_t x = o.x / 4; x <= uint32_t(o.x + o.w - 1) / 4; ++x) {
        const uint64_t a = uint64_t(o.offset) + Tiled(x, y, o.pitch, o.length);
        if (!Mark(a, a + o.length, ends, touched))
          return false;
      }
    return true;
  }

  // `data`: the package's data from `start`. What lies outside it is another run's.
  void Apply(const Op& o, uint32_t start, std::vector<uint8_t>& data) const {
    const auto at = [&](uint64_t a, uint32_t bytes) -> uint8_t* {
      return a >= start && a + bytes <= start + uint64_t(data.size()) ? data.data() + (a - start) : nullptr;
    };
    if (o.kind == kText) {
      uint8_t* t = at(o.offset, 2 * o.length);
      if (!t)
        return;
      std::vector<uint16_t> old(o.length), text;
      for (uint32_t i = 0; i < o.length; ++i)
        old[i] = uint16_t(t[2 * i] << 8 | t[2 * i + 1]);
      const uint8_t* p = data_.data() + o.data;
      const auto u16 = [&] {
        const uint16_t v = uint16_t(p[0] | p[1] << 8);
        p += 2;
        return v;
      };
      size_t pos = 0;
      for (uint32_t i = 0; i < o.pitch; ++i) {
        const uint32_t from = u16(), cut = u16(), count = u16();
        text.insert(text.end(), old.begin() + pos, old.begin() + from);
        for (uint32_t k = 0; k < count; ++k)
          text.push_back(u16());
        pos = from + cut;
      }
      text.insert(text.end(), old.begin() + pos, old.end());
      if (text.size() > old.size())
        return;
      // The same length: spaces at its end, before its last line feed.
      const bool line = !text.empty() && text.back() == '\n';
      text.insert(text.end() - (line ? 1 : 0), old.size() - text.size(), uint16_t(' '));
      for (uint32_t i = 0; i < o.length; ++i)
        t[2 * i] = uint8_t(text[i] >> 8), t[2 * i + 1] = uint8_t(text[i]);
      return;
    }
    const uint8_t* rgba = data_.data() + o.data;
    for (int by = o.y / 4; by <= (o.y + o.h - 1) / 4; ++by)
      for (int bx = o.x / 4; bx <= (o.x + o.w - 1) / 4; ++bx) {
        uint8_t* b = at(uint64_t(o.offset) + Tiled(uint32_t(bx), uint32_t(by), o.pitch, o.length), o.length);
        if (!b)
          continue;
        uint8_t le[16], px[16][4];
        for (uint32_t k = 0; k < o.length; ++k)
          le[k] = b[k ^ 1];
        DecodeBlock(le, o.length, px);
        bool changed = false;
        for (int i = 0; i < 16; ++i) {
          const int x = bx * 4 + (i & 3) - o.x, y = by * 4 + i / 4 - o.y;
          if (x < 0 || y < 0 || x >= o.w || y >= o.h)
            continue;
          const uint8_t* s = rgba + 4 * (size_t(y) * o.w + size_t(x));
          if (!o.over) {
            std::memcpy(px[i], s, 4);
            changed = true;
          } else if (s[3]) {
            for (int k = 0; k < 3; ++k)
              px[i][k] = uint8_t((s[k] * s[3] + px[i][k] * (255 - s[3]) + 127) / 255);
            changed = true;
          }
        }
        if (!changed)
          continue;
        EncodeBlock(px, o.length, le);
        for (uint32_t k = 0; k < o.length; ++k)
          b[k ^ 1] = le[k];
      }
  }

  // One sector's zlib stream of data[from, to), ended by a sync flush; false when it is longer than a sector.
  static bool Deflate(const uint8_t* from, size_t length, uint32_t sector, std::vector<uint8_t>& out) {
    out.resize(sector + 64);
    z_stream z{};
    if (deflateInit(&z, 9) != Z_OK)
      return false;
    z.next_in = const_cast<Bytef*>(from), z.avail_in = uInt(length);
    z.next_out = out.data(), z.avail_out = uInt(out.size());
    deflate(&z, Z_SYNC_FLUSH);
    const bool ok = z.avail_in == 0 && z.avail_out > 0;
    out.resize(out.size() - z.avail_out);
    deflateEnd(&z);
    return ok && out.size() <= sector;
  }

  // data -> the sectors first..last. Each ends where it did, or earlier when it does not fit.
  static bool Pack(const std::vector<uint8_t>& data, uint32_t start, const std::vector<uint32_t>& old_ends, uint32_t first,
                   uint32_t last, uint32_t sector, uint32_t largest, std::vector<uint8_t>& out, std::vector<uint32_t>& cut,
                   uint32_t& tail) {
    out.clear();
    cut.clear();
    uint32_t from = start;
    std::vector<uint8_t> z, best;
    for (uint32_t s = first; s <= last; ++s) {
      uint32_t to = std::min(old_ends[s], from + largest);
      if (Deflate(data.data() + (from - start), to - from, sector, z)) {
        best.swap(z);
      } else {
        uint32_t lo = from, hi = to;
        while (hi - lo > 256) {
          const uint32_t mid = lo + (hi - lo) / 2;
          if (Deflate(data.data() + (from - start), mid - from, sector, z))
            lo = mid, best.swap(z);
          else
            hi = mid;
        }
        to = lo;
      }
      // (A sector holds at least its own size of data: the header's page table needs it. The last one excepted.)
      if ((s == last && to != old_ends[last]) || (to - from < sector && s + 1 != old_ends.size()))
        return false;
      tail = uint32_t(best.size());
      // The game inflates the whole sector: the rest is empty stored blocks, as zeros would be an error ("dirty disc").
      static constexpr uint8_t kEmpty[5] = {0, 0, 0, 255, 255};
      for (size_t k = 0; best.size() < sector; ++k)
        best.push_back(kEmpty[k % 5]);
      out.insert(out.end(), best.begin(), best.end());
      cut.push_back(to);
      from = to;
    }
    return true;
  }

  BlobHeader head_{};
  std::vector<Head> files_;
  std::vector<Op> ops_;
  std::vector<uint8_t> data_;
};

inline uint64_t Fnv(const uint8_t* p, size_t n) {
  uint64_t h = 0xCBF29CE484222325ull;
  for (size_t i = 0; i < n; ++i)
    h = (h ^ p[i]) * 0x100000001B3ull;
  return h;
}

}  // namespace tasm::prompts
