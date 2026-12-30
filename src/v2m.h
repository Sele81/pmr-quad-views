/* Welches der vier Bilder gerade bearbeitet wird, und Spiegel, die ein Bild gar nicht zeigt.
 * Beide Ideen und der Kern des Spiegel-Teils stammen von MJFox (PMR VR Fix, MIT-Lizenz), hier vereinfacht.
 *
 * Das Spiel nimmt die Bilder auf mehreren Faeden auf, die Reihenfolge wechselt also. An 141695115 uebergibt es die Szene an die Nachbearbeitung,
 * alle DLSS-Aufrufe (Konstanten, Bilder, Ausfuehren) liegen darunter auf demselben Faden. Kennung: 0, 1 = Umgebung links, rechts; 2, 3 = Fokus links, rechts. */
typedef void *(*V2Fpost)(void *, void *, void *, void *); static V2Fpost v2postO; static int v2postOk; static __declspec(thread) int t_v2; static volatile LONG v2idN[4], v2idSwap, v2idMiss;
static void *v2_post(void *ctx, void *rc, void *scene, void *d) {
    int x = v2_scene_view(scene), was = t_v2; void *r; t_v2 = x < 0 || x == 2 || x > 4 ? 0 : (x > 2 ? x - 1 : x) + 1; r = v2postO(ctx, rc, scene, d); t_v2 = was; return r;
}
static uint32_t v2_id(uint32_t k) { return t_v2 ? (uint32_t)t_v2 - 1 : k > 3 ? 3 : k; } /* k: gezaehlt, nur noch Ersatz */
static void v2_idnote(uint32_t k) { /* je DLSS-Ausfuehrung: Haette das Zaehlen gestimmt? */
    if (!V.four || !v2postOk) return; if (!t_v2) { InterlockedIncrement(&v2idMiss); return; } InterlockedIncrement(&v2idN[t_v2 - 1]); if (k != (uint32_t)t_v2 - 1) InterlockedIncrement(&v2idSwap);
}

/* Spiegel: 1417B3250 sammelt je Ansicht die spiegelnden Flaechen (68h: +0 Normale, +10h Ort, +48h Objekte, +60h eigene Kamera), 1417B28C0 bereitet je Objekt das Spiegelbild vor.
 * Der Ort eines eigenen Spiegels im Auto aendert sich nicht. Steht er 60 Bilder lang fest, wird er in Bildern ausgelassen, in deren Blickfeld er nicht liegt. */
typedef void (*V2Frefl)(uint8_t *, uint64_t, void *, void *, void *); typedef void (*V2Fmir)(uint8_t *, uint8_t *); static V2Frefl v2reflO; static V2Fmir v2mirO;
#define V2_MIR 8
static struct { const uint8_t *o; float c[3]; int n; LONG fn; } v2mi[V2_MIR]; static SRWLOCK v2mirL = SRWLOCK_INIT; static volatile LONG v2mir = 1, v2mirN, v2mirS;
static void v2_mirnote(const uint8_t *o, const float *c) { /* c: Ort im Auto; unter der Sperre */
    int i, f = 0; LONG t = g_fn; for (i = 0; i < V2_MIR; i++) { if (v2mi[i].o == o) break; if (v2mi[i].fn < v2mi[f].fn || !v2mi[i].o) f = i; }
    if (i == V2_MIR) { if (v2mi[f].o && t - v2mi[f].fn < 300) return; i = f; v2mi[i].o = o; v2mi[i].n = 0; v2mi[i].fn = t - 1; memcpy(v2mi[i].c, c, 12); }
    if (fabsf(c[0] - v2mi[i].c[0]) + fabsf(c[1] - v2mi[i].c[1]) + fabsf(c[2] - v2mi[i].c[2]) > .25f) { v2mi[i].n = 0; memcpy(v2mi[i].c, c, 12); } /* fremdes Auto oder Blick neu zentriert */
    if (v2mi[i].fn != t) { v2mi[i].fn = t; v2mi[i].n++; }
}
typedef void *(*V2Fmsc)(void *, void *, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t); static V2Fmsc v2mscO; static __declspec(thread) int t_mirV; static volatile LONG v2mscN[2];
static void *v2_mscene(void *c, void *n, uint32_t f, uint32_t a, uint32_t b, uint32_t w, uint32_t h) { /* zaehlt die wirklich gezeichneten Spiegelbilder */
    if (t_mirV) InterlockedIncrement(&v2mscN[t_mirV > 3]); return v2mscO(c, n, f, a, b, w, h);
}
static volatile LONG v2two; /* Messlauf mit nur zwei Ansichten: Spiegel trotzdem abschaltbar */
static void v2_refl(uint8_t *t, uint64_t a, void *b, void *c, void *d) {
    const uint8_t *s = *(uint8_t **)(t + 0x10), *e = *(uint8_t **)(t + 0x20), *z = *(uint8_t **)(t + 0x28); int x = V.four && v2mir && s ? v2_scene_view((void *)s) : -1, i;
    if (x >= 0 && x != 2 && x < 5 && e) {
        const V2View *v = &V.view[x > 2 ? x - 3 : x]; const float *M = (const float *)s, *k = (const float *)(s + 0x394); AcquireSRWLockExclusive(&v2mirL);
        for (; e + 0x68 <= z; e += 0x68) {
            const uint8_t *const *sh = *(const uint8_t *const *const *)(e + 0x48); const float *p = (const float *)(e + 0x10); if (*(void *const *)(e + 0x60) || !sh || !*sh || fabsf(((const float *)e)[1]) > .8f) continue;
            float w[3] = { p[0] - k[0], p[1] - k[1], p[2] - k[2] }, q[3], o[3]; if (w[0] * w[0] + w[1] * w[1] + w[2] * w[2] > 2.6f * 2.6f) continue;
            for (i = 0; i < 3; i++) q[i] = M[i] * w[0] + M[4 + i] * w[1] + M[8 + i] * w[2]; v2_rot(v->q, q, o); for (i = 0; i < 3; i++) o[i] += v->p[i]; v2_mirnote(*sh, o);
        }
        ReleaseSRWLockExclusive(&v2mirL);
    }
    if (x >= 0 && x != 2 && x < 5 && (v2mir == 3 || (v2mir == 4 && x < 2))) for (e = *(uint8_t **)(t + 0x20); e && e + 0x68 <= z; e += 0x68) { float *q = (float *)(e + 0x3C); q[0] = fminf(q[0], .3f); q[1] = fminf(q[1], .3f); } /* weniger: Wechsel zu einfachen Modellen und Sichtweite im Spiegel 0,3 statt 0,6; 4: nur in der Umgebung, der angeschaute Spiegel bleibt im Fokus voll */
    t_mirV = x >= 0 && x != 2 && x < 5 ? x + 1 : 0; v2reflO(t, a, b, c, d); t_mirV = 0;
}
static int v2_unseen(const float *c, float r, const V2View *v, const float *fov) { /* Kugel (Ort im Auto, Radius) ganz ausserhalb des Bildes? */
    float d[3] = { c[0] - v->p[0], c[1] - v->p[1], c[2] - v->p[2] }, q[4] = { -v->q[0], -v->q[1], -v->q[2], v->q[3] }, e[3]; v2_rot(q, d, e);
    float z = -e[2], l = tanf(fov[0]), h = tanf(fov[1]), u = tanf(fov[2]), w = tanf(fov[3]); if (!(h > l) || !(u > w)) return 0;
    return e[0] - l * z < -r * sqrtf(1 + l * l) || h * z - e[0] < -r * sqrtf(1 + h * h) || u * z - e[1] < -r * sqrtf(1 + u * u) || e[1] - w * z < -r * sqrtf(1 + w * w);
}
static void v2_mirror(uint8_t *t, uint8_t *o) {
    int x = (V.four || v2two) && v2mir ? v2_scene_view(*(void **)(t + 0x10)) : -1, i, skip = 0;
    if (x >= 0 && x != 2 && x < 5) {
        const V2View *v = &V.view[x > 2 ? x - 3 : x]; float r = *(const float *)(o + 0x258) + .15f, c[3]; int known = 0; AcquireSRWLockShared(&v2mirL);
        for (i = 0; i < V2_MIR; i++) if (v2mi[i].o == o) { known = v2mi[i].n >= 60 && g_fn - v2mi[i].fn < 1800; memcpy(c, v2mi[i].c, 12); break; } ReleaseSRWLockShared(&v2mirL);
        InterlockedIncrement(&v2mirN); if (known && r > .15f && r < 1) skip = v2_unseen(c, r, v, x > 2 ? v->fov : V.eyeFov[x]);
    }
    if (v2mir == 2 && x >= 0 && x != 2 && x < 5) skip = 1; /* Spiegel ausgeschaltet */
    if (skip) InterlockedIncrement(&v2mirS); else v2mirO(t, o);
}
static void v2_viewhooks(uint8_t *base) {
    static const uint32_t a[1] = { 0x1695115 }, b[1] = { 0x168FB9B }, c[1] = { 0x168FBE6 }; v2postO = (V2Fpost)(base + 0x1564ED0); v2mirO = (V2Fmir)(base + 0x17B28C0); v2reflO = (V2Frefl)(base + 0x17B3250);
    v2postOk = v2_redirect(base, a, 1, 0x1564ED0, (void *)v2_post); int m = v2_redirect(base, c, 1, 0x17B3250, (void *)v2_refl) && v2_redirect(base, b, 1, 0x17B28C0, (void *)v2_mirror);
    static const uint32_t g[1] = { 0x17B3D39 }; v2mscO = (V2Fmsc)(base + 0x154D630); if (!v2_redirect(base, g, 1, 0x154D630, (void *)v2_mscene)) logf_("V2: mirror counter NOT available");
    logf_("V2: pictures told apart by view %s, mirrors outside of the view left out %s", v2postOk ? "yes" : "NO", m ? "yes" : "NO");
}
static void v2_viewreport(void) {
    float f = V.drawn4 > 0 ? (float)V.drawn4 : 1; logf_("V2: DLSS pictures outside %ld %ld, focus %ld %ld, order was different %ld times, view not known %ld", v2idN[0], v2idN[1], v2idN[2], v2idN[3], v2idSwap, v2idMiss);
    logf_("V2: mirrors per picture %.2f, left out because outside of the view %.2f, really drawn outside %.2f, focus %.2f", v2mirN / f, v2mirS / f, v2mscN[0] / f, v2mscN[1] / f);
}
static void v2_viewreset(void) { int i; for (i = 0; i < 4; i++) InterlockedExchange(&v2idN[i], 0); InterlockedExchange(&v2idSwap, 0); InterlockedExchange(&v2idMiss, 0); InterlockedExchange(&v2mirN, 0); InterlockedExchange(&v2mirS, 0); InterlockedExchange(&v2mscN[0], 0); InterlockedExchange(&v2mscN[1], 0); }
