cbuffer C : register(b0) { uint2 size; uint slot; float k; };
Texture2D<float3> I : register(t0); RWTexture2D<float3> O : register(u0); RWByteAddressBuffer N : register(u1);
bool bad(float3 c) { return any((asuint(c) & 0x7f800000) == 0x7f800000); }
float lum(float3 c) { return max(c.r, max(c.g, c.b)); }
static const int2 R[8] = { int2(-5, 0), int2(5, 0), int2(0, -5), int2(0, 5), int2(-5, -5), int2(5, 5), int2(5, -5), int2(-5, 5) };
[numthreads(8, 8, 1)] void cs(uint2 p : SV_DispatchThreadID) {
    if (any(p >= size)) return;
    float3 c = I[p], s = 0; float m = 0, n = 0; int i; bool b = bad(c);
    for (i = 0; i < 8; i++) { float3 q = I[clamp((int2)p + R[i], 0, (int2)size - 1)]; if (!bad(q)) { m = max(m, lum(q)); s += q; n++; } }
    if (b) { c = n > 0 ? s / n : 0; N.InterlockedAdd(slot, 1); }
    else { float l = lum(c); N.InterlockedMax(slot + 8, asuint(l)); if (n > 0 && l > k * m + 1e-4) { N.InterlockedAdd(slot + 4, 1); c *= (k * m + 1e-4) / l; } }
    O[p] = c;
}
