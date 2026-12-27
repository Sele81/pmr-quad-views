/* Tiefe am Blickpunkt: Median aus 3x3 Punkten. Dazu ein Zaehler, damit die Mod merkt, wenn nichts mehr kommt. */
cbuffer C : register(b0) { uint2 at; uint step_; uint seq; };
Texture2D<float> D : register(t0); RWByteAddressBuffer N : register(u1);
[numthreads(1, 1, 1)] void cs() {
    uint2 s; D.GetDimensions(s.x, s.y); float v[9]; int i, k;
    [unroll] for (i = 0; i < 9; i++) v[i] = D.Load(int3(clamp((int2)at + int2(i % 3 - 1, i / 3 - 1) * (int)step_, 0, (int2)s - 1), 0));
    [unroll] for (i = 0; i < 5; i++) [unroll] for (k = i + 1; k < 9; k++) { float a = max(v[i], v[k]), b = min(v[i], v[k]); v[i] = a; v[k] = b; }
    N.Store2(0, uint2(asuint(v[4]), seq));
}
