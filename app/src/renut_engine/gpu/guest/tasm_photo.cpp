/**
 * @file    gpu/guest/tasm_photo.cpp
 * @brief   The Amazing Spider-Man's photos: the picture the camera took, for the game's JPEG encoder.
 *
 * tasm-nx (2026-12-07). "Save photo" (Chapter 4's camera) hands the photo's D3DTexture to the encoder's thread
 * (sub_828F9B88 -> sub_828F98E0 -> sub_82A0F0C0, the image object's "save to memory"), which locks its surface and
 * compresses what is in guest memory. The photo was resolved there, and the renderer's resolves stay on the host GPU:
 * the saved pictures were noise (whatever the memory held). Here the resolved image is read back first and written as
 * the resolve would have left it (tiled when the texture is).
 *
 * The image object: +8 the source, +528 bits 0-2 its kind (2: a D3DTexture).
 */
#include <condition_variable>
#include <cstring>
#include <memory>
#include <mutex>
#include <vector>

#include <rex/hook.h>
#include <rex/types.h>

#include "renut_engine/gpu/backend/render_thread.h"
#include "renut_engine/gpu/backend/video.h"
#include "renut_engine/gpu/banjo_renut_select.h"
#include "renut_engine/gpu/d3d/d3d.h"
#include "renut_engine/gpu/guest/guest_memory.h"
#include "renut_engine/gpu/log.h"
#include "renut_engine/gpu/render/draw.h"
#include "renut_engine/gpu/render/texture_layout.h"

using namespace renut::gpu;

namespace {

void PhotoToGuestMemory(u32 texture) {
  const auto *header = GuestPtr<const d3d::BaseTexture>(texture);
  auto &s = State();
  if (!header || !s.host_ready || s.shutting_down.load(std::memory_order_acquire))
    return;
  const TextureFetch fetch = TextureFetch::FromHeader(header->Format);
  u32 depth = 0;
  struct Readback {
    u32 width = 0, height = 0;
    std::vector<u32> words;
    bool done = false;
  };
  auto r = std::make_shared<Readback>();
  fetch.Size(r->width, r->height, depth);
  if (!fetch.IsTexture() || FormatBitsPerPixel(fetch.Format()) != 32) {
    RGPU_WARN("[renut] photo: texture {:08X} of format {} ({}x{}) is left as it is", texture, u32(fetch.Format()),
              r->width, r->height);
    return;
  }
  const TextureLevelLayout layout = GetTextureLevelLayout(fetch, 0);
  auto *dest = GuestPhysicalPtr<u8>((layout.page << 12) + layout.offset);
  if (!dest)
    return;
  const u32 page = fetch.BasePage();
  render_thread::Queue([r, texture, page] {
    r->done = ReadResolvedTextureLocked(texture, page, r->width, r->height, r->words);
  });
  render_thread::Drain();
  RGPU_INFO("[renut] photo: texture {:08X}, format {}, endian {}, {}, {}x{}, pitch {}: {}", texture, u32(fetch.Format()),
            fetch.Endian(), fetch.Tiled() ? "tiled" : "linear", r->width, r->height, layout.pitch_texels,
            r->done ? "written for the encoder" : "not read back");
  if (!r->done)
    return;
  for (u32 y = 0; y < r->height; ++y)
    for (u32 x = 0; x < r->width; ++x) {
      const u32 at = fetch.Tiled() ? TiledOffset2D(x, y, layout.pitch_texels, 2) : (y * layout.pitch_texels + x) * 4;
      std::memcpy(dest + at, &r->words[size_t(y) * r->width + x], 4);
    }
}

}  // namespace

REX_EXTERN(__imp__sub_82A0F0C0);
REX_HOOK_RAW(sub_82A0F0C0) {
  if (::banjo::renut_gpu::Active()) {
    const u32 image = ctx.r3.u32;
    const auto word = [&](u32 at) {
      u32 v;
      std::memcpy(&v, base + at, 4);
      return __builtin_bswap32(v);
    };
    if ((word(image + 528) & 7) == 2)
      PhotoToGuestMemory(word(image + 8));
  }
  __imp__sub_82A0F0C0(ctx, base);
}
