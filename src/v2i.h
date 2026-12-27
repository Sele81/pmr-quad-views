/* Objekte je Ansicht aussortieren. Das Spiel sucht sichtbare Objekte einmal je Bild fuer alle Ansichten gemeinsam aus und arbeitet die Liste danach in der Schleife 14168DE90
 * fuer jede Ansicht ganz ab. Der Fokus zeigt nur etwa 25 x 23 % davon. Hier wird jedes Objekt (Kugel: Mitte +24Ch, Radius +258h, dieselben Werte wie bei der Auswahl des Spiels)
 * gegen die vier seitlichen Ebenen der Ansicht (+228h, je 16 Bytes, innen positiv) geprueft. Liegt es ganz ausserhalb, ueberspringt das Spiel es wie ein Objekt ohne Form (+1B8h = 0).
 * v2cull: 0 aus, 1 nur Fokus, 2 alle vier. Schatten, Spiegel und unbekannte Ansichten bleiben unberuehrt. */
static volatile LONG v2cull, v2cullOff; static LONG v2cuN[5], v2cuO[5]; /* geprueft, ausserhalb; nur Schaetzwerte, ohne Sperre gezaehlt */
/* Bewegtes bleibt immer drin: +48h Bit 14 = Lage noch nicht neu gerechnet (1414BACB0), +2B0h = an Knochen oder Fahrzeugteile gebunden, dazu alles, dessen Mitte sich in der letzten Sekunde geaendert hat.
 * Tabelle ohne Sperre: ein Zusammenstoss zweier Faeden oder Objekte fuehrt nur dazu, dass ein Objekt gezeichnet wird. */
static struct { void *o; float c[3]; LONG fn; } v2mv[8192]; static LONG v2cuM[5], v2cuS[5]; static volatile LONG v2small; /* v2small: in den groben Umgebungsbildern weglassen, was dort kleiner als so viele Bildpunkte ist (Durchmesser); der Fokus zeichnet es weiter */
static int v2_moving(uint8_t *o) {
    if (*(volatile LONG *)(o + 0x48) & 0x4000 || *(void **)(o + 0x2B0)) return 1; uintptr_t h = (uintptr_t)o >> 4; h ^= h >> 13; h ^= h >> 7; h &= 8191; const float *c = (const float *)(o + 0x24C);
    if (v2mv[h].o != o || memcmp(v2mv[h].c, c, 12)) { v2mv[h].fn = g_fn; memcpy(v2mv[h].c, c, 12); v2mv[h].o = o; return 1; } return g_fn - v2mv[h].fn < 72;
}
static int v2_outside(const float *pl, const float *c, float r) {
    int i; for (i = 0; i < 4; i++, pl += 4) { float n = pl[0] * pl[0] + pl[1] * pl[1] + pl[2] * pl[2]; if (n > .98f && n < 1.02f && pl[0] * c[0] + pl[1] * c[1] + pl[2] * c[2] + pl[3] < -r) return 1; }
    return 0;
}
static int v2_tiny(const uint8_t *s, const float *c, float r) { /* +80h Bildfenster, +394h Kameraort, vom Spiel je Ansicht aus ihrer Kamera gerechnet (1414BC270) */
    const float *P = (const float *)(s + 0x80), *k = (const float *)(s + 0x394); float x = c[0] - k[0], y = c[1] - k[1], z = c[2] - k[2], a = fabsf(P[0]) * V.w, b = fabsf(P[5]) * V.h, n = r * (a > b ? a : b); return v2small && n > 0 && n * n < (float)v2small * v2small * (x * x + y * y + z * z);
}
static void *v2_cullobj(uint8_t *o, uint8_t *q) { /* o: Objekt, q: Warteschlange (+68h Ansicht); laeuft auf mehreren Faeden */
    static __declspec(thread) uint8_t *ls; static __declspec(thread) LONG lf; static __declspec(thread) int lv; void *shape = *(void **)(o + 0x1B8); uint8_t *s = *(uint8_t **)(q + 0x68);
    if (!shape || !v2cull || !V.four || !s) return shape;
    if (s != ls || lf != g_fn) { lv = v2_scene_view(s); ls = s; lf = g_fn; } if (lv < 0 || lv > 4 || lv == 2) return shape;
    const float *c = (const float *)(o + 0x24C); float r = c[3]; if (!(r > 0 && r < 5000) || *(void **)(s + 0x418) == o) return shape; /* Himmel und Unklares immer zeichnen */
    int tiny = 0; v2cuN[lv]++; if (!v2_outside((const float *)(s + 0x228), c, r * 1.1f + .25f)) { if (lv > 1 || !(tiny = v2_tiny(s, c, r))) return shape; } if (v2_moving(o)) { v2cuM[lv]++; return shape; }
    if (tiny) v2cuS[lv]++; else v2cuO[lv]++; return v2cullOff || (lv < 2 && v2cull < 2) ? shape : NULL;
}
static void v2_cullcheck(void) { /* Selbstpruefung: in den Augenbildern muss fast alles Ausgewaehlte sichtbar sein, sonst stimmt der Bezug nicht */
    LONG n = v2cuN[0] + v2cuN[1], a = v2cuO[0] + v2cuO[1]; if (v2cull && !v2cullOff && n > 20000 && a > n / 10 * 6) { v2cullOff = 1; logf_("V2: object sorting switched off, %ld of %ld outside in the eye images", a, n); }
}
static int v2_cullhook(uint8_t *base) {
    static const uint8_t was[7] = { 0x4C, 0x8B, 0xBD, 0xB8, 1, 0, 0 }; uint8_t *c = base + 0x168DEF2, *p, *t = NULL; DWORD old; void *fn = (void *)v2_cullobj;
    /* push rax; sub rsp,20h; mov rcx,rbp; mov rdx,r14; call [rip+12]; mov r15,rax; add rsp,20h; pop rax; ret; Adresse */
    static const uint8_t j[] = { 0x50, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x89, 0xE9, 0x4C, 0x89, 0xF2, 0xFF, 0x15, 0x0F, 0, 0, 0, 0x49, 0x89, 0xC7, 0x48, 0x83, 0xC4, 0x20, 0x58, 0xC3, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC };
    if (memcmp(c, was, 7)) return 0;
    for (p = (uint8_t *)((uintptr_t)base & ~0xFFFFull) - 0x100000; !t && base - p < 0x60000000 && p > (uint8_t *)0x100000; p -= 0x100000) t = VirtualAlloc(p, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!t) return 0; memcpy(t, j, sizeof j); memcpy(t + 32, &fn, 8); if (!VirtualProtect(t, 4096, PAGE_EXECUTE_READ, &old) || !VirtualProtect(c, 7, PAGE_EXECUTE_READWRITE, &old)) return 0;
    int32_t r = (int32_t)(t - (c + 5)); c[0] = 0xE8; memcpy(c + 1, &r, 4); c[5] = 0x66; c[6] = 0x90; VirtualProtect(c, 7, old, &old); FlushInstructionCache(GetCurrentProcess(), c, 7); return 1;
}
static void v2_cullreport(void) {
    LONG f = V.drawn4 > 0 ? V.drawn4 : 1; if (!v2cull) return;
    logf_("V2: objects per picture and view, outside of all: left %ld of %ld, right %ld of %ld, focus left %ld of %ld, focus right %ld of %ld, moving and kept %ld, too small outside (below %ld pixels) left %ld, right %ld%s",
        v2cuO[0] / f, v2cuN[0] / f, v2cuO[1] / f, v2cuN[1] / f, v2cuO[3] / f, v2cuN[3] / f, v2cuO[4] / f, v2cuN[4] / f, (v2cuM[0] + v2cuM[1] + v2cuM[3] + v2cuM[4]) / f, v2small, v2cuS[0] / f, v2cuS[1] / f, v2cullOff ? " (switched off)" : "");
}
