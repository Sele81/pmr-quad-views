/* Fokusfenster springt: Bewegungsdaten richtigstellen.
 *
 * Fuer bewegte Dinge (Gras im Wind, Baeume, Autos) legt das Spiel in +354h "altes Bild" als
 * NEUES Blickfenster x alte Kamera ab. Beim Fokus wandert das Fenster aber mit dem Auge, DLSS sucht dann an der falschen Stelle.
 * Das echte alte Fenster steckt in +150h (altes Fenster x alte Kamera) und +1D0h (alte Kamera im Raum). Matrizen spaltenweise. */
typedef void (*V2Fcam)(void *, void *, void *, uint32_t, float);
static void v2_scene_note(void *s, int view);
static V2Fcam v2camO; static volatile LONG v2camFix = 1, v2camN, v2camBad;
static float v2_dot3(const float *vp, int r, const float *w, int c) { return vp[r] * w[4 * c] + vp[r + 4] * w[4 * c + 1] + vp[r + 8] * w[4 * c + 2]; }
static int v2_camfix(uint8_t *s) { /* 1 = verschoben, 0 = Fenster gleich, -1 = keine brauchbaren alten Daten */
    const float *P = (const float *)(s + 0x80), *vp = (const float *)(s + 0x150), *w = (const float *)(s + 0x1D0); float *m = (float *)(s + 0x354); int c;
    float x0 = v2_dot3(vp, 0, w, 0), x2 = v2_dot3(vp, 0, w, 2), y1 = v2_dot3(vp, 1, w, 1), y2 = v2_dot3(vp, 1, w, 2), d = v2_dot3(vp, 3, w, 2);
    if (!P[0] || !P[5] || !(fabsf(P[11]) > .5f) || !(fabsf(d - P[11]) < .01f)) return -1;
    float sx = x0 / P[0], sy = y1 / P[5], ox = (x2 - sx * P[8]) / P[11], oy = (y2 - sy * P[9]) / P[11];
    if (!(fabsf(sx - 1) < .5f) || !(fabsf(sy - 1) < .5f) || !(fabsf(ox) < 20) || !(fabsf(oy) < 20)) return -1;
    if (fabsf(ox) < 2e-4f && fabsf(oy) < 2e-4f && fabsf(sx - 1) < 2e-4f && fabsf(sy - 1) < 2e-4f) return 0;
    for (c = 0; c < 4; c++) { float *k = m + 4 * c; k[0] = sx * k[0] + ox * k[3]; k[1] = sy * k[1] + oy * k[3]; }
    return 1;
}
/* Detailstufe der Objekte (Baeume, Gelaende): das Spiel waehlt sie nach dem Bildwinkel in +3E0h (hoch, Bogenmass, sonst gleich +3DCh).
 * Der Fokus hat einen viel engeren Winkel, dort waren Baeume also feiner als in der Umgebung und wechselten beim Hinsehen die Form.
 * v2lod: Fokus bekommt den Winkel seiner Umgebung. Die Blendungsrechnung 141658D0D las +3E0h mal +3DCh; sie liest nun zweimal +3DCh, also wie immer. */
static volatile LONG v2lod, v2lodN, v2far = 100; static float v2lodF[2]; /* v2far: Entfernung in Prozent, ab der vereinfacht oder ausgeblendet wird; gilt fuer Fokus und Umgebung gleich */
static void v2_lodfix(uint8_t *s, uint32_t i) {
    float *f = (float *)(s + 0x3E0); if (!(*f > .01f && *f < 3.1f)) return; if (i < 2) { if (V.four && v2lod && v2far != 100) *f = 2 * atanf(tanf(*f / 2) * 100.f / v2far); v2lodF[i] = *f; return; }
    if ((i == 3 || i == 4) && v2lod && v2lodF[i - 3] > 0) { static LONG n; if (n++ < 1) logf_("V2: detail angle of the focus %.1f deg, outside %.1f deg", *f * 57.29578f, v2lodF[i - 3] * 57.29578f); *f = v2lodF[i - 3]; InterlockedIncrement(&v2lodN); }
}
static int v2_lodhook(uint8_t *base) { static const uint8_t o[9] = { 0xF3, 0x45, 0x0F, 0x10, 0x80, 0xE0, 3, 0, 0 }; uint8_t *c = base + 0x1658D0D; DWORD old; if (memcmp(c, o, 9) || !VirtualProtect(c, 9, PAGE_EXECUTE_READWRITE, &old)) return 0; c[5] = 0xDC; VirtualProtect(c, 9, old, &old); FlushInstructionCache(GetCurrentProcess(), c, 9); return 1; }
static void v2_camera(void *s, void *a, void *b, uint32_t i, float f) {
    v2camO(s, a, b, i, f); if (i < 5) v2_lodfix(s, i); if (i < 5 && i != 2) v2_scene_note(s, (int)i);
    if ((i == 3 || i == 4) && v2camFix) { int r = v2_camfix(s); if (r > 0) InterlockedIncrement(&v2camN); else if (r < 0) InterlockedIncrement(&v2camBad); }
}
static int v2_redirect(uint8_t *base, const uint32_t *at, int n, uint32_t fn, void *to) { /* n Aufrufe von fn ueber einen kleinen Sprung in der Naehe umleiten */
    static uint8_t *pg; static int used; uint8_t *p, *t; int i; DWORD old; static const uint8_t j[6] = { 0xFF, 0x25 };
    for (i = 0; i < n; i++) if (base[at[i]] != 0xE8 || base + at[i] + 5 + *(int32_t *)(base + at[i] + 1) != base + fn) return 0;
    for (p = (uint8_t *)((uintptr_t)base & ~0xFFFFull) - 0x100000; !pg && base - p < 0x60000000 && p > (uint8_t *)0x100000; p -= 0x100000) pg = VirtualAlloc(p, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!pg || !VirtualProtect(pg, 4096, PAGE_READWRITE, &old)) return 0;
    t = pg + 16 * used++; memcpy(t, j, 6); memcpy(t + 6, &to, 8); if (!VirtualProtect(pg, 4096, PAGE_EXECUTE_READ, &old)) return 0;
    for (i = 0; i < n; i++) {
        uint8_t *c = base + at[i]; int32_t r = (int32_t)(t - (c + 5));
        if (!VirtualProtect(c, 5, PAGE_EXECUTE_READWRITE, &old)) return 0;
        memcpy(c + 1, &r, 4); VirtualProtect(c, 5, old, &old); FlushInstructionCache(GetCurrentProcess(), c, 5);
    }
    return 1;
}
/* Entfernungen fuer Objekte. Das Spiel waehlt sichtbare Objekte einmal je Bild fuer alle Ansichten gemeinsam aus: Objekt +480h = Faktor fuer die Sichtweite,
 * +484h = Faktor fuer den Wechsel der Modelle, daraus rechnet 1414BD180 die Werte je Objektart. Beide werden je Bild neu gesetzt, daher wirkt es sofort und nichts landet in den Einstellungen. */
typedef void (*V2Fdist)(uint8_t *, float); static V2Fdist v2distO; static volatile LONG v2dLod = 100, v2dView = 100, v2distN;
static void v2_dist(uint8_t *o, float f) {
    LONG l = v2dLod, v = v2dView; if (V.four && (l != 100 || v != 100)) { *(float *)(o + 0x480) *= v / 100.f; f *= l / 100.f; InterlockedIncrement(&v2distN); }
    v2distO(o, f); if (V.four) { static LONG n; static LONG last; LONG k = l * 1000 + v; if (k != last && n++ < 12) { last = k; logf_("V2: model distance %.3f, view distance %.3f", *(float *)(o + 0x484), *(float *)(o + 0x480)); } }
}
/* VR-Weg (14146043D): dort gibt es den Aufruf 14146183E nicht, der gehoert zum Monitor-Weg. Hier haengt sich die Mod an 141460BE8 (Blickfeld der gemeinsamen Auswahl), das Objekt ist dann fertig. */
typedef void (*V2Fvis)(uint8_t *, void *, void *, float); static V2Fvis v2visO;
static void v2_vis(uint8_t *o, void *a, void *b, float f) { v2visO(o, a, b, f); if (v2distO) v2_dist(o, 1.f); }
static int v2_disthook(uint8_t *base) {
    static const uint32_t at[1] = { 0x1460BE8 }; static const uint8_t s[12] = { 0x0F, 0x28, 0xD1, 0xF3, 0x0F, 0x10, 0x89, 0x84, 4, 0, 0, 0xE9 }; if (memcmp(base + 0x14BD180, s, 12)) return 0;
    v2distO = (V2Fdist)(base + 0x14BD180); v2visO = (V2Fvis)(base + 0x14625C0); return v2_redirect(base, at, 1, 0x14625C0, (void *)v2_vis);
}
static int v2_camhook(uint8_t *base) { static const uint32_t at[2] = { 0x1461102, 0x1461B00 }; v2camO = (V2Fcam)(base + 0x14633E0); return v2_redirect(base, at, 2, 0x14633E0, (void *)v2_camera); }
