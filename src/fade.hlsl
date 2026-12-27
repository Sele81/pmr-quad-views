/* Deckkraft des Fokusbilds: innen 1, zum Rand 0. Farbe wird mit f malgenommen (Mischung: Ziel * Quellfarbe).
 * gam 1: Ziel als UNORM-Ansicht, also sRGB-Zahlenwerte * Deckkraft. Genau so mischt die Pimax-Software. gam 2.2: Naeherung ueber eine sRGB-Ansicht.
 * rnd 1: runde Ecken (Radius = halbe kurze Seite), gleiche Formel wie v2_alpha in v2h.h. */
cbuffer C : register(b0) { float2 size; float edge, gam, rnd; };
void vs(uint i : SV_VertexID, out float4 p : SV_Position, out float2 u : U) { u = float2((i << 1) & 2, i & 2); p = float4(u.x * 2 - 1, 1 - u.y * 2, 0, 1); }
float4 ps(float4 p : SV_Position, float2 u : U) : SV_Target {
    float a; float2 d = saturate((min(p.xy, size - p.xy) - 4) / (edge * size)); d = d * d * (3 - 2 * d); a = d.x * d.y;
    if (rnd > .5) { float2 h = size / 2 - 4; float r = min(h.x, h.y); float2 q = abs(p.xy - size / 2) - h + r; float s = saturate((r - length(max(q, 0)) - min(max(q.x, q.y), 0)) / (edge * min(size.x, size.y))); a = s * s * (3 - 2 * s); }
    if (a >= 1) return 1; float f = pow(a, gam); return float4(f, f, f, a);
}
