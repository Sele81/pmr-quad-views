/* Farbkorrektur. Gerechnet wird mit sRGB-Zahlenwerten, nur die Belichtung in echtem Licht.
 * mid: Exponent der Mitteltoene (Schwarz und Weiss bleiben), enc 1: Ziel ist eine sRGB-Ansicht. */
cbuffer C : register(b0) { float2 size; float expo, mid, con, sat, shp, enc, s3; };
Texture2D<float4> T : register(t0);
static const float3 Y = float3(.2126, .7152, .0722);
float3 lin(float3 c) { return c <= .04045 ? c / 12.92 : pow(abs((c + .055) / 1.055), 2.4); }
float3 srgb(float3 c) { return c <= .0031308 ? c * 12.92 : 1.055 * pow(abs(c), 1 / 2.4) - .055; }
float3 at(int2 p) { return T.Load(int3(clamp(p, 0, (int2)size - 1), 0)).rgb; }
float4 ps(float4 p : SV_Position, float2 u : U) : SV_Target {
    int2 q = int2(p.xy); float4 o = T.Load(int3(q, 0)); float3 c = o.rgb;
    if (shp > 0) {
        float3 a = at(q + int2(0, -1)), b = at(q + int2(0, 1)), d = at(q + int2(-1, 0)), e = at(q + int2(1, 0)), lo = min(c, min(min(a, b), min(d, e))), hi = max(c, max(max(a, b), max(d, e))), r = (hi - lo) * .25;
        c = clamp(c + dot(4 * c - a - b - d - e, Y) * shp * .4, lo - r, hi + r);
    }
    c = srgb(saturate(lin(saturate(c)) * expo)); c = pow(abs(c), mid); c = (c - .5) * con + .5; c = lerp(dot(c, Y).xxx, c, sat);
    c = saturate(c + (frac(52.9829189 * frac(dot(p.xy, float2(.06711056, .00583715)))) - .5) / 255); /* gegen Streifen im Himmel */
    return float4(enc > .5 ? lin(c) : c, o.a);
}
