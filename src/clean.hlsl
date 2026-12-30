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
    else { float l = lum(c); N.InterlockedMax(slot + 8, asuint(l)); float g = abs(k) * m + 1e-4;
        if (n > 0 && l > g) {
            if (k > 0) { // weiter weg nachsehen: Himmel zwischen Blaettern ist kein Ausreisser. Zweithellster Punkt, damit ein anderer Ausreisser nicht zaehlt
                float a = 0, b2 = 0; for (i = 0; i < 16; i++) { float3 q = I[clamp((int2)p + sign(R[i & 7]) * (i < 8 ? 16 : 48), 0, (int2)size - 1)]; float v = bad(q) ? 0 : lum(q); if (v > a) { b2 = a; a = v; } else b2 = max(b2, v); }
                g = max(g, 1.5 * b2);
            }
            if (l > g) { N.InterlockedAdd(slot + 4, 1); c *= g / l; }
        } }
    O[p] = c;
}
