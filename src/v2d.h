/* Umgebung groeber einfaerben (Variable Rate Shading).
 *
 * 141692120 zeichnet die Objekte eines Schritts: rcx = Kontext (+38h Szene), Stapel +30h = Befehlsliste des Spiels.
 * Direkt davor ruft das Spiel fov_begin auf (gleicher Faden), daher sind Bildart und Groesse bekannt.
 * Nur Farbschritte (HDR-Farbbild + Tiefe, volle Groesse) der Ansichten 0 und 1. Kanten und Tiefe bleiben voll aufgeloest.
 * v2pre: auch der Tiefenschritt mit Bewegungsbild (Format 34). Dort werden Aussparungen (Laub, Zaeune) dann ebenfalls groeber. */
typedef void (*V2Fdraw)(void *, void *, uint8_t *, int, void *, void *, void *, void *, int);
static V2Fdraw v2drawO; static volatile LONG v2vrs, v2vrsN, v2vrsSkip, v2pre, v2preN; static struct { void *volatile s; volatile LONG view, fn; } v2sc[64];
static __declspec(thread) struct { uint32_t nrt, w, h, fmt[4]; int full; void *rc; ID3D12Resource *img; } t_pass;
static __declspec(thread) void *t_vrsRc; static __declspec(thread) int t_vrsMin, t_vrsImg; static ID3D12Resource *v2_img(int view); static int v2_caps(ID3D12Device *dv); static volatile LONG v2imgN;
static void v2_scene_note(void *s, int view) { /* welche Szene gehoert zu welcher Ansicht; nur der Hauptfaden schreibt */
    int i, o = 0; for (i = 0; i < 64; i++) { if (v2sc[i].s == s) break; if (v2sc[i].fn < v2sc[o].fn) o = i; } if (i == 64) i = o;
    v2sc[i].fn = -1; v2sc[i].view = view; v2sc[i].s = s; MemoryBarrier(); v2sc[i].fn = g_fn;
}
static int v2_scene_view(void *s) { int i; for (i = 0; i < 64; i++) if (s && v2sc[i].s == s) { LONG f = v2sc[i].fn; return f >= 0 && g_fn - f <= 3 ? (int)v2sc[i].view : -1; } return -1; }
static uint32_t v2_fmt(const uint8_t *t) { ID3D12Resource *r = native(t); uint64_t d[8] = { 0 }; if (!r) return 0; ((void *(*)(void *, void *))((void **)*(void **)r)[10])(r, d); return ((uint32_t *)d)[8]; }
static void v2_pass(void *rc, uint8_t *d, const uint64_t *box) { /* aus fov_begin */
    uint32_t i; t_pass.nrt = *(uint32_t *)d; t_pass.w = (uint32_t)box[2]; t_pass.h = (uint32_t)box[3]; t_pass.rc = rc; t_pass.img = native(*(uint8_t **)(d + 0x100));
    t_pass.full = V.four && t_pass.nrt > 0 && t_pass.nrt <= 4 && *(void **)(d + 0xC8) && !(uint32_t)box[0] && !(uint32_t)box[1] && (((LONG)t_pass.w == g_inW && (LONG)t_pass.h == g_inH) || (t_pass.w == v2_fsize(g_inW, 0) && t_pass.h == v2_fsize(g_inH, 1)));
    for (i = 0; i < 4; i++) t_pass.fmt[i] = t_pass.full && i < t_pass.nrt ? v2_fmt(*(uint8_t **)(d + 8 + 0x30 * i)) : 0;
}
static D3D12_SHADING_RATE v2_coarse(int r, int m) { /* Wunsch des Spiels, aber mindestens so grob wie eingestellt; Achsen getrennt */
    static const uint8_t map[7] = { 0, 1, 4, 5, 6, 9, 10 }; int e = r >= 0 && r < 7 ? map[r] : 0, x = e >> 2, y = e & 3; if (x < m) x = m; if (y < m) y = m; return (D3D12_SHADING_RATE)(x << 2 | y);
}
static int v2_vrs_ok(CL *c) { return (g_cap.tier >= 0 ? g_cap.tier : v2_caps(device(c))) >= 1; }
static void v2_setrate(CL *c, int r) { /* mit Ratenbild gilt je Punkt das Groebere von beidem */
    static const D3D12_SHADING_RATE_COMBINER cb[2] = { D3D12_SHADING_RATE_COMBINER_PASSTHROUGH, D3D12_SHADING_RATE_COMBINER_MAX }; ID3D12GraphicsCommandList5_RSSetShadingRate(c, v2_coarse(r, t_vrsMin), t_vrsImg ? cb : NULL);
}
static void v2_draw(uint8_t *ctx, void *a, uint8_t *desc, int type, void *p5, void *p6, void *rc, void *p8, int p9) {
    int hdr = t_pass.rc == rc && t_pass.full && (t_pass.fmt[0] == 26 || t_pass.fmt[0] == 10), pre = v2pre && t_pass.rc == rc && t_pass.full && t_pass.nrt == 1 && t_pass.fmt[0] == 34, view = hdr || pre ? v2_scene_view(*(void **)(ctx + 0x38)) : -1; CL *c = NULL;
    if (t_pass.rc == rc && t_pass.full && v2_scene_view(*(void **)(ctx + 0x38)) >= 0) { static volatile LONG seen[64]; int k = (type * 7 + t_pass.nrt + t_pass.fmt[0]) & 63; if (!InterlockedExchange(&seen[k], 1)) logf_("V2 drawing step: type %d, view %d, %u colour images, formats %u %u %u %u, %ux%u%s", type, v2_scene_view(*(void **)(ctx + 0x38)), t_pass.nrt, t_pass.fmt[0], t_pass.fmt[1], t_pass.fmt[2], t_pass.fmt[3], t_pass.w, t_pass.h, hdr ? " *" : ""); }
    ID3D12Resource *img = view >= 0 ? v2_img(view) : NULL; int m = view >= 0 && view < 2 && v2vrs > 1 ? v2vrs >= 4 && g_cap.extra ? 2 : 1 : 0;
    if ((m || img) && (c = g_getcl(rc)) && ID3D12GraphicsCommandList5_GetType(c) == D3D12_COMMAND_LIST_TYPE_DIRECT && v2_vrs_ok(c)) {
        t_vrsRc = rc; t_vrsMin = m; t_vrsImg = img != NULL; if (img) { ID3D12GraphicsCommandList5_RSSetShadingRateImage(c, img); InterlockedIncrement(&v2imgN); }
        v2_setrate(c, *(int *)((uint8_t *)rc + 0x2420)); if (m) InterlockedIncrement(pre ? &v2preN : &v2vrsN);
    } else { c = NULL; if (hdr && view < 0) InterlockedIncrement(&v2vrsSkip); }
    v2drawO(ctx, a, desc, type, p5, p6, rc, p8, p9);
    if (c) { /* zurueck auf den Stand, den das Spiel gesetzt zu haben glaubt */
        static const uint8_t map[7] = { 0, 1, 4, 5, 6, 9, 10 }; int r = *(int *)((uint8_t *)rc + 0x2420); t_vrsRc = NULL;
        if ((c = g_getcl(rc))) { ID3D12GraphicsCommandList5_RSSetShadingRate(c, (D3D12_SHADING_RATE)(r >= 0 && r < 7 ? map[r] : 0), NULL); if (img) ID3D12GraphicsCommandList5_RSSetShadingRateImage(c, t_pass.img); }
    }
}
static void v2_rate(void *rc, int r) { CL *c; if (t_vrsRc == rc && (c = g_getcl(rc))) v2_setrate(c, r); }
static int v2_drawhook(uint8_t *base) {
    static const uint32_t at[2] = { 0x168E3F1, 0x168E6B9 }; if (!g_getcl || !v2_redirect(base, at, 2, 0x1692120, (void *)v2_draw)) return 0; v2drawO = (V2Fdraw)(base + 0x1692120); return 1;
}
