/* Eigene Groesse fuer Fokus und Umgebung.
 *
 * Das Spiel fragt die Ausgabegroesse je Ansicht und legt je Ansicht eigene Bildspeicher an. Gemeinsam ist nur die Rechengroesse: Sie wird aus Ansicht 0
 * bestimmt und steht im Hochskalier-Objekt (Renderer +8650h, dort +238h und +240h). Fuer die Fokusbilder rechnen wir sie an den Stellen um, die sie lesen:
 *  14145D445 Bildspeicher anlegen, Anzeige-Tabelle +88h Ort und Groesse der Szene (im Spiel leer), 1414BC6F0 Groesse der Zeichenflaechen (zwei Aufrufer),
 *  141460DCF Bildversatz (nur FSR), 1414683FE Zwischenbild mit den Bewegungsdaten fuer DLSS (Vorlage +340h und Wunschgroesse), 14146974A Konstante dazu.
 * Der gemeinsame Wert selbst bleibt unveraendert, weil mehrere Faeden ihn gleichzeitig lesen. */
typedef uint64_t (*V2Finit)(void *, void *, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
typedef uint64_t (*V2Fjit)(void *, uint32_t, uint32_t, uint32_t, void *, void *); typedef void *(*V2Fpool)(void *, void *, void *, const uint32_t *, uint32_t);
typedef void (*V2Frect)(void *, uint32_t, uint32_t *, uint32_t *, uint32_t *, uint32_t *);
static V2Finit v2initO; static V2Fjit v2jitO; static V2Fpool v2poolO; static volatile LONG v2sizeOk, v2szN[6]; static uint32_t v2nat[2], v2o0[2], v2of[2]; /* Brille je Auge; Ausgabe der Umgebung, des Fokus */
static uint32_t v2_fsize(uint32_t c, int a) { /* gemeinsame Groesse (0 Breite, 1 Hoehe) fuer den Fokus umrechnen */
    uint32_t o = v2o0[a], f = v2of[a]; if (!v2sizeOk || !o || !f || o == f || !c) return c; if (c == o) return f; c = (uint32_t)(((uint64_t)c * f + o / 2) / o) & ~1u; return c < 2 ? 2 : c;
}
static uint64_t v2_fsize2(uint64_t c) { return v2_fsize((uint32_t)c, 0) | (uint64_t)v2_fsize((uint32_t)(c >> 32), 1) << 32; }
static uint64_t v2_viewinit(void *r, void *v, uint64_t cur, uint64_t max, uint64_t out, uint64_t a6, uint64_t a7, uint64_t a8, uint64_t ix, uint64_t b1, uint64_t b2, uint64_t b3, uint64_t b4, uint64_t b5, uint64_t b6, uint64_t b7) {
    uint32_t i = (uint32_t)ix; if (i == 0) { v2o0[0] = (uint32_t)out; v2o0[1] = (uint32_t)(out >> 32); }
    if (i == 3 || i == 4) { v2of[0] = (uint32_t)out; v2of[1] = (uint32_t)(out >> 32); uint64_t c = v2_fsize2(cur), m = v2_fsize2(max);
        if (c != cur) { static LONG n; if (n++ < 4) logf_("V2: focus view %u drawn in %ux%u, outside %ux%u", i, (uint32_t)c, (uint32_t)(c >> 32), (uint32_t)cur, (uint32_t)(cur >> 32)); InterlockedIncrement(&v2szN[0]); } cur = c; max = m; }
    return v2initO(r, v, cur, max, out, a6, a7, a8, ix, b1, b2, b3, b4, b5, b6, b7);
}
static void v2_rect(void *o, uint32_t i, uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h) {
    ((V2Frect)v2o[0x88 / 8])(o, i, x, y, w, h); if (!v2_mine(o, i)) return; uint32_t a = *w; *w = v2_fsize(*w, 0); *h = v2_fsize(*h, 1); if (a != *w) InterlockedIncrement(&v2szN[1]);
}
static uint64_t *v2_rtsize(uint8_t *s, uint64_t *r) { /* wie 1414BC6F0: Rechengroesse der Szene, danach werden Farb- und Tiefenflaechen angelegt */
    const uint8_t *u = *(uint8_t **)(s + 0x5B8); if (!u) { *r = *(uint32_t *)(s + 0x434) | (uint64_t)*(uint32_t *)(s + 0x438) << 32; return r; }
    uint64_t c = *(uint64_t *)(u + 0x238); int x = V.four ? v2_scene_view(s) : -1; *r = x == 3 || x == 4 ? v2_fsize2(c) : c; if (*r != c) InterlockedIncrement(&v2szN[5]); return r;
}
static uint64_t v2_jitter(void *u, uint32_t w, uint32_t out, uint32_t n, void *x, void *y) { /* die Laenge der Versatzfolge haengt am Verhaeltnis Ausgabe zu Rechengroesse */
    if (out == v2of[0] && out != v2o0[0]) { w = v2_fsize(w, 0); InterlockedIncrement(&v2szN[2]); } return v2jitO(u, w, out, n, x, y);
}
static void *v2_pool(void *p, void *c, void *d, const uint32_t *sz, uint32_t f) { /* d: Vorlage des Zwischenbilds, 14h Breite, 18h Hoehe; sz: benutzte Groesse */
    static __declspec(thread) uint32_t s[2]; static __declspec(thread) uint64_t t[16]; if (t_v2 < 3) return v2poolO(p, c, d, sz, f); s[0] = v2_fsize(sz[0], 0); s[1] = v2_fsize(sz[1], 1); if (s[0] == sz[0] && s[1] == sz[1]) return v2poolO(p, c, d, sz, f);
    memcpy(t, d, sizeof t); uint32_t *q = (uint32_t *)((uint8_t *)t + 0x14); q[0] = v2_fsize(q[0], 0); q[1] = v2_fsize(q[1], 1); InterlockedIncrement(&v2szN[3]); return v2poolO(p, c, t, s, f);
}
static uint64_t v2_cbsize(uint64_t c) { uint64_t r = t_v2 < 3 ? c : v2_fsize2(c); if (r != c) InterlockedIncrement(&v2szN[4]); return r; }
static int v2_cbhook(uint8_t *base) { /* mov rcx,[r14+240h] -> kleiner Sprung: Groesse holen, umrechnen, wieder in rcx; davor und danach stehen Aufrufe, andere fluechtige Register sind dort frei */
    static const uint8_t o[7] = { 0x49, 0x8B, 0x8E, 0x40, 2, 0, 0 }; uint8_t *c = base + 0x146974A, *p, *t = NULL, n[7] = { 0xE8, 0, 0, 0, 0, 0x66, 0x90 }, s[31] = { 0x48, 0x83, 0xEC, 0x28, 0x49, 0x8B, 0x8E, 0x40, 2, 0, 0, 0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xD0, 0x48, 0x83, 0xC4, 0x28, 0x48, 0x8B, 0xC8, 0xC3 }; DWORD old;
    if (memcmp(c, o, 7)) return 0; void *f = (void *)v2_cbsize; memcpy(s + 13, &f, 8);
    for (p = (uint8_t *)((uintptr_t)base & ~0xFFFFull) - 0x100000; !t && base - p < 0x60000000 && p > (uint8_t *)0x100000; p -= 0x100000) t = VirtualAlloc(p, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!t) return 0; memcpy(t, s, sizeof s); if (!VirtualProtect(t, 4096, PAGE_EXECUTE_READ, &old)) return 0; int32_t r = (int32_t)(t - (c + 5)); memcpy(n + 1, &r, 4);
    if (!VirtualProtect(c, 7, PAGE_EXECUTE_READWRITE, &old)) return 0; memcpy(c, n, 7); VirtualProtect(c, 7, old, &old); FlushInstructionCache(GetCurrentProcess(), c, 7); return 1;
}
static void v2_sizehooks(uint8_t *base) {
    static const uint32_t a[1] = { 0x145D445 }, b[1] = { 0x1460DCF }, c[1] = { 0x14683FE }, e[2] = { 0x168FDEF, 0x1694A9D }; v2initO = (V2Finit)(base + 0x145BB50); v2jitO = (V2Fjit)(base + 0x146A3C0); v2poolO = (V2Fpool)(base + 0x14B4A80);
    int ok = v2o[0x88 / 8] == (void *)(base + 0xAB2550) && v2_redirect(base, a, 1, 0x145BB50, (void *)v2_viewinit) && v2_redirect(base, b, 1, 0x146A3C0, (void *)v2_jitter) && v2_redirect(base, c, 1, 0x14B4A80, (void *)v2_pool) && v2_redirect(base, e, 2, 0x14BC6F0, (void *)v2_rtsize) && v2_cbhook(base);
    v2sizeOk = ok; logf_("V2: separate sizes for focus and outside %s", ok ? "available" : "NOT available");
}
static int v2_split(void) { return v2sizeOk && v2nat[0] && v2nat[1] && (V.out || (V.dens && V.dens != 100)); }
static void v2_focuspx(uint32_t *w, uint32_t *h) { /* Bildpunkte je Fokusbild; w, h: Groesse der Umgebung */
    int d = V.dens ? V.dens : 100; if (!v2_split()) return; *w = (uint32_t)((uint64_t)v2nat[0] * V.fw * d / 10000 + 3) & ~3u; *h = (uint32_t)((uint64_t)v2nat[1] * V.fh * d / 10000 + 3) & ~3u;
}
static void v2_optsize(uint8_t *c, uint32_t e) { /* sl::DLSSOptions: 24h Ausgabebreite, 28h Hoehe */
    uint32_t *o = (uint32_t *)(c + 0x24); if (e < 2 || !V.w || !V.pw || (V.w == V.pw && V.h == V.ph) || !o[0] || o[0] == ~0u) return; o[0] = V.w; o[1] = V.h;
}
static void v2_tagcheck(const uint8_t *g, uint32_t n, uint32_t e) { /* Fokusbilder: alle Bilder fuer DLSS muessen zusammenpassen */
    static const char *const nm[5] = { "depth", "motion vectors", NULL, "colour in", "colour out" }; static uint32_t last[2][5][2]; static LONG lines; uint32_t i; int ch = 0;
    for (i = 0; i < n && i < 8; i++, g += 0x40) {
        uint32_t ty = *(const uint32_t *)(g + 0x28); const uint8_t *r = *(const uint8_t *const *)(g + 0x20); if (ty > 4 || !nm[ty] || !r || !*(void *const *)(r + 0x28)) continue; ID3D12Resource *t = *(ID3D12Resource *const *)(r + 0x28);
        D3D12_RESOURCE_DESC d; ((D3D12_RESOURCE_DESC *(STDMETHODCALLTYPE *)(ID3D12Resource *, D3D12_RESOURCE_DESC *))t->lpVtbl->GetDesc)(t, &d); uint32_t *l = last[e - 2][ty]; if (l[0] == (uint32_t)d.Width && l[1] == d.Height) continue;
        l[0] = (uint32_t)d.Width; l[1] = d.Height; ch = 1; if (lines++ < 40) logf_("V2: focus %s, %s for DLSS: %ux%u", e == 2 ? "left" : "right", nm[ty], l[0], l[1]);
    }
    uint32_t (*z)[2] = last[e - 2]; if (ch && z[0][0] && z[1][0] && z[3][0] && (memcmp(z[0], z[1], 8) || memcmp(z[0], z[3], 8)) && lines++ < 60) logf_("V2: focus %s, picture sizes for DLSS DO NOT FIT: %u %u %u", e == 2 ? "left" : "right", z[0][0], z[1][0], z[3][0]);
}
/* Schneller Start: PMR vergleicht bei 1410DA424 das Alter seiner Bilder-Datenbank mit dem der exe, sucht "shared/imageDesc.db" dafuer aber im Arbeitsordner x64.
 * Dort liegt nichts, die Zeit ist 0, die Datenbank gilt als veraltet, und das Spiel liest 17000 Bilder einzeln. Hier wird der richtige Ort gefragt.
 * Datenbank und exe gehoeren zusammen, wenn sie hoechstens 10 Minuten auseinander liegen; sonst entscheidet das Spiel wie immer. FastStart=0 schaltet es ab. */
typedef int64_t (*V2Ftime)(const char *); static V2Ftime v2timeO;
static int64_t v2_dbpick(int64_t game, int64_t db, int64_t exe) { return game > 0 || db <= 0 || exe <= 0 ? game : db < exe && exe - db <= 600 ? exe : db; }
static int64_t v2_dbtime(const char *p) {
    wchar_t w[MAX_PATH * 2]; char e[MAX_PATH * 4], d[MAX_PATH * 4 + 32]; int64_t r = v2timeO(p), n; DWORD k = GetModuleFileNameW(NULL, w, MAX_PATH * 2); char *s;
    if (!k || k >= MAX_PATH * 2 || !WideCharToMultiByte(CP_UTF8, 0, w, -1, e, sizeof e, NULL, NULL)) return r;
    strcpy(d, e); if (!(s = strrchr(d, '\\'))) return r; *s = 0; if (!(s = strrchr(d, '\\'))) return r; strcpy(s, "\\shared\\imageDesc.db");
    n = v2_dbpick(r, v2timeO(d), v2timeO(e)); logf_("Fast start: picture database %s", n != r ? "found and used" : "left to the game"); return n;
}
static void v2_dbhook(uint8_t *base) {
    static const uint32_t a[1] = { 0x10DA424 }; if (!v2_get(L"FastStart", 1, 0, 1)) return; v2timeO = (V2Ftime)(base + 0x109B410); logf_("Fast start: %s", v2_redirect(base, a, 1, 0x109B410, (void *)v2_dbtime) ? "available" : "NOT available");
}
