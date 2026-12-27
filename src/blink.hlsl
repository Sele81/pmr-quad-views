/* Viertelgrosse Kopie eines fertigen Bilds fuer den Blitz-Melder. Je Punkt ein Wort: RGB Mittel, A hellster Punkt, base = Anfang in Bytes. */
cbuffer C : register(b0) { uint2 size; uint base; };
Texture2D<float4> I : register(t0); RWByteAddressBuffer O : register(u0);
[numthreads(8, 8, 1)] void cs(uint2 p : SV_DispatchThreadID) {
    uint2 n = size / 4; if (any(p >= n)) return; uint2 q = p * 4; int x, y; float3 c = 0; float m = 0;
    [unroll] for (y = 0; y < 4; y++) [unroll] for (x = 0; x < 4; x++) { float3 t = saturate(I[q + uint2(x, y)].rgb); c += t; m = max(m, dot(t, float3(.25, .625, .125))); }
    uint3 b = (uint3)(c * (255. / 16) + .5); O.Store(base + (p.y * n.x + p.x) * 4, b.r | b.g << 8 | b.b << 16 | (uint)(m * 255 + .5) << 24);
}
