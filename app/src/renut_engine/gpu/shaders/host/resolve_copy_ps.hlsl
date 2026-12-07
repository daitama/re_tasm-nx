// banjo-nx (2026-10-18): a colour resolve drawn instead of copied (draw.cpp, DrawResolveCopy). deko3d copies images on
// the copy engine, which needs the whole GPU idle before and after it; a draw is ordered like any other. The destination
// pixel plus g_Push.translate is the source texel, read with Load through a view of the surface's own format (the
// destination has the same format, so every texel is written back with its bits). present_vs draws the fullscreen
// triangle; the scissor limits it to the resolved rect.
#include "utility.hlsli"

float4 main(float4 position : SV_Position) : SV_Target0
{
    const int2 texel = int2(position.xy) + int2(g_Push.translate);
    // blur-nx (2026-11-10, port 76; its key 219: blur_renut_resolve_exp_bias): scale.x is the resolve's colour scale,
    // 2^exponent bias (1 without).
    float4 color = g_Textures[NonUniformResourceIndex(g_Push.textureIndex)].Load(int3(texel, 0)) * g_Push.scale.x;
    // tasm-nx (2026-12-08, tasm_renut_gbuffer_alpha_whole): param1, when not 0, is alpha's own further scale, kept within
    // FP16's finite range as the console's 16-bit texture saturates (The Amazing Spider-Man's G-buffer: draw.cpp).
    if (g_Push.param1 != 0.0)
        color.a = min(color.a * g_Push.param1, 65504.0);
    return color;
}
