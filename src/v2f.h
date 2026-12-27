/* Wolkenschatten: das Spiel berechnet die Tabelle "cloudShadowLUT" (512x512, feste Groesse) fuer jede Ansicht neu, also viermal je Bild.
 * 1416AD852 ist die Abfrage davor (rcx = Schattenobjekt, eigene Tabelle bei +C0h). Hoechstens eine Berechnung je Bild; bei mehreren Objekten

 * ist immer das mit der aeltesten Tabelle dran. Benutzt wird die Tabelle weiterhin in jeder Ansicht.
 * Der Ursprung der Tabelle (+1C0h, +1C4h) springt beim Fahren in Rasterschritten (+1CCh). Dann muss sie sofort neu sein, sonst liegen die Schatten
 * bis zu drei Bilder lang falsch (Flackern in V2-12). Zwei Bilder hintereinander, weil der neue Ursprung schon fuer das naechste Bild gelten kann. */
static volatile LONG v2lut, v2lutN, v2lutSkip, v2lutMove; static struct { void *o; LONG fn, seen, force; float x, y; } v2lo[16]; static LONG v2lutFn = -1; static SRWLOCK v2lutL = SRWLOCK_INIT;
static int v2_lut(void *o) { /* 1 = ueberspringen */
    const uint8_t *q = o; float x, y; if (!q[0x3AC8] || !q[0xD8] || !q[0x148] || !*(void *const *)(q + 0xC0) || !*(void *const *)(q + 0xC8)) return 0; memcpy(&x, q + 0x1C0, 4); memcpy(&y, q + 0x1C4, 4);
    int i, k = -1, r = 0; LONG f = g_fn; AcquireSRWLockExclusive(&v2lutL);
    for (i = 0; i < 16; i++) if (v2lo[i].o == o) k = i;
    if (k < 0) { k = 0; for (i = 1; i < 16; i++) if (v2lo[i].seen < v2lo[k].seen) k = i; v2lo[k].o = o; v2lo[k].fn = -1000000; v2lo[k].force = 0; }
    if (x != v2lo[k].x || y != v2lo[k].y) { v2lo[k].x = x; v2lo[k].y = y; v2lo[k].force = 2; if (v2lut) { static LONG c; v2lutMove++; if (c++ < 3) { float s; memcpy(&s, q + 0x1CC, 4); logf_("V2: cloud shadow table moved to %.1f %.1f, step %.2f", x, y, s); } } }
    v2lo[k].seen = f;
    if (v2lo[k].force > 0) v2lo[k].force--; else if (v2lut && V.four && f - v2lo[k].fn < 12) { /* aelter als 12 Bilder wird immer erneuert */
        if (v2lutFn == f) r = 1; else for (i = 0; i < 16; i++) if (i != k && v2lo[i].o && f - v2lo[i].seen <= 2 && v2lo[i].fn < v2lo[k].fn) r = 1;
    }
    if (r) v2lutSkip++; else { v2lo[k].fn = v2lutFn = f; v2lutN++; } ReleaseSRWLockExclusive(&v2lutL); return r;
}
static int v2_luthook(uint8_t *base) {
    static const uint8_t old_[12] = { 0x38, 0x99, 0xC8, 0x3A, 0, 0, 0x0F, 0x84, 0x43, 0x02, 0, 0 }; uint8_t *c = base + 0x16AD852, *p = NULL, *t, *skip = base + 0x16ADAA1, *go = base + 0x16AD85E; DWORD old; int32_t r; void *fn = (void *)v2_lut;
    if (memcmp(c, old_, 12)) return 0;
    for (t = (uint8_t *)((uintptr_t)base & ~0xFFFFull) - 0x100000; !p && base - t < 0x60000000 && t > (uint8_t *)0x100000; t -= 0x100000) p = VirtualAlloc(t, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!p) return 0; t = p;
#define B(...) do { static const uint8_t b_[] = { __VA_ARGS__ }; memcpy(t, b_, sizeof b_); t += sizeof b_; } while (0)
    B(0x51, 0x52, 0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0xB8); memcpy(t, &fn, 8); t += 8; /* rcx rdx r8-r11 sichern, v2_lut(rcx) */
    B(0xFF, 0xD0, 0x48, 0x83, 0xC4, 0x20, 0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58, 0x5A, 0x59, 0x85, 0xC0, 0x75, 0x08, 0x38, 0x99, 0xC8, 0x3A, 0, 0, 0x75, 0x0E, 0xFF, 0x25, 0, 0, 0, 0); memcpy(t, &skip, 8); t += 8;
    B(0xFF, 0x25, 0, 0, 0, 0); memcpy(t, &go, 8);
#undef B
    if (!VirtualProtect(p, 4096, PAGE_EXECUTE_READ, &old) || !VirtualProtect(c, 5, PAGE_EXECUTE_READWRITE, &old)) return 0;
    r = (int32_t)(p - (c + 5)); c[0] = 0xE9; memcpy(c + 1, &r, 4); VirtualProtect(c, 5, old, &old); FlushInstructionCache(GetCurrentProcess(), c, 5); return 1;
}
