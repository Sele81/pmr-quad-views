/* Quad Views V2, Stufe 1: vier Ansichten aus dem Spiel selbst.
 *
 * Das Spiel zeichnet in einer Schleife so viele Ansichten, wie sein Anzeige-Objekt (OpenXRDisplay) meldet:
 * 0 und 1 = Augen, 2 = Menue-Bild. Wir melden zusaetzlich 3 und 4 = Fokus links und rechts.
 * Alle Fragen zu 3 und 4 beantwortet der Originalcode, aber auf einer Schattenkopie des Objekts,
 * in der die Bildspeicher und Blickwinkel der Fokusbilder stehen. Nur im Speicher, nie auf der Platte. */
#include "v2sig.h"
#define V2_VT 0x24FD728u          /* 0x1424FD728 */
#define V2_OBJ 0x2C0
#define V2_N 4096
typedef struct { int32_t type; void *next; float q[4], p[3], fov[4]; } V2View;            /* XrView */
typedef struct { int32_t type; void *next; float q[4], p[3], fov[4]; XrHandle sc; int32_t rc[4]; uint32_t arr; } V2PView; /* XrCompositionLayerProjectionView */
typedef struct { int32_t type; void *next; uint64_t flags; XrHandle space; uint32_t n; V2PView *v; } V2Proj;
typedef struct { void **vt; } V2Obj;
typedef uint64_t (*V2F1)(void *, void *); typedef uint32_t (*V2Fu)(void *); typedef uint32_t (*V2Fi)(void *, uint32_t); typedef float (*V2Ff)(void *, uint32_t);
typedef void (*V2Ffov)(void *, uint32_t, uint8_t *, float *, float *, float *, float *); typedef void *(*V2Foff)(void *, uint32_t, float *);
typedef void (*V2Fvp)(void *, void *, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t); typedef void (*V2Fbind)(void *, void *, uint32_t, uint32_t); typedef void (*V2Ffin)(void *, void *, uint32_t);
typedef uint8_t (*V2Fcreate)(void *, XrHandle, int64_t, uint32_t, uint32_t, uint32_t, const char *);

static struct {
    int on, ok, dead, want, four, acq, bindF, fw, fh, edge, dz10, eye, fade; int64_t pdt; int alpha; void *shadowOf; uint8_t *base;
    void *sc[2]; void *eye0; uint8_t *eyeW[2]; float eyeFov[2][4]; int mixed; uint32_t w, h, pw, ph; int out, dens; XrHandle sess; V2View view[2];
    /* Messplan */
    int phase, stereo; LONG64 t0, tEnter, last; int miss0, n[5]; float *s[5]; volatile LONG beep, frames4, drawn4;
} V;
static __declspec(align(16)) uint8_t v2sh[V2_OBJ];
static void *v2o[32];
static struct { XrHandle sc; int64_t fmt; uint32_t samples, w, h; } v2fmt[16]; static int v2nfmt;
#define V2M(o, off, T) ((T)((*(void ***)(o))[(off) / 8]))

static void v2_fade_images(int i); static void v2_focuspx(uint32_t *w, uint32_t *h); static uint32_t v2_fsize(uint32_t c, int a);
static uint32_t v2_count(void *o) { uint32_t c = ((V2Fu)v2o[0x58 / 8])(o); return o != v2sh && c == 3 && V.four ? 5 : c; }
static int v2_mine(void *o, uint32_t i) { return o != v2sh && (i == 3 || i == 4); }
static uint32_t v2_scene(void *o, uint32_t i) { return v2_mine(o, i) ? 1 : ((V2Fi)v2o[0x60 / 8])(o, i); }
static uint32_t v2_type(void *o, uint32_t i) { return v2_mine(o, i) ? 0 : ((V2Fi)v2o[0x68 / 8])(o, i); }
static void v2_fov(void *o, uint32_t i, uint8_t *f, float *a, float *b, float *c, float *d) { int m = v2_mine(o, i); ((V2Ffov)v2o[0x80 / 8])(m ? v2sh : o, m ? i - 3 : i, f, a, b, c, d); }
static float v2_aspect(void *o, uint32_t i) { /* Seitenverhaeltnis des Blickfelds; bei 30 x 25 haben die Umgebungsbilder keine quadratischen Bildpunkte */
    int m = v2_mine(o, i); float r = ((V2Ff)v2o[0x90 / 8])(m ? v2sh : o, m ? i - 3 : i); if (i == 2 || i > 4 || ((V2Fu)v2o[0x58 / 8])(o) != 3) return r;
    const V2View *w = m ? V.view : *(V2View **)((uint8_t *)o + 0xC0); if (!w) return r; w += m ? i - 3 : i; float a = tanf(w->fov[1]) - tanf(w->fov[0]), b = tanf(w->fov[2]) - tanf(w->fov[3]); return a > .01f && b > .01f ? a / b : r;
}
static void *v2_eyeoff(void *o, uint32_t i, float *p) { int m = v2_mine(o, i); return ((V2Foff)v2o[0xB0 / 8])(m ? v2sh : o, m ? i - 3 : i, p); }
static uint32_t v2_width(void *o, uint32_t i) { int m = v2_mine(o, i); return ((V2Fi)v2o[0xC0 / 8])(m ? v2sh : o, m ? i - 3 : i); }
static uint32_t v2_height(void *o, uint32_t i) { int m = v2_mine(o, i); return ((V2Fi)v2o[0xC8 / 8])(m ? v2sh : o, m ? i - 3 : i); }
static void v2_viewport(void *o, void *ctx, uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t f) { ((V2Fvp)v2o[0xE0 / 8])(V.bindF && o != v2sh ? v2sh : o, ctx, x, y, w, h, f); }
static void v2_bind(void *o, void *ctx, uint32_t i, uint32_t f) { int m = v2_mine(o, i); if (o != v2sh) V.bindF = m; ((V2Fbind)v2o[0xE8 / 8])(m ? v2sh : o, ctx, m ? i - 3 : i, f); }
static void v2_finish(void *o, void *ctx, uint32_t i) { int m = v2_mine(o, i); if (o != v2sh) V.bindF = m; ((V2Ffin)v2o[0xF0 / 8])(m ? v2sh : o, ctx, m ? i - 3 : i); }

static void v2_release(void) { int i; for (i = 0; i < 2; i++) if (V.sc[i]) V2M(V.sc[i], 0x20, void (*)(void *))(V.sc[i]); V.acq = 0; }
static void v2_free(void) {
    int i; V.four = 0; V.acq = 0;
    for (i = 0; i < 2; i++) if (V.sc[i]) { void *s = V.sc[i]; V.sc[i] = NULL; V2M(s, 0, void *(*)(void *, uint32_t))(s, 1); }
    V.w = V.h = V.pw = V.ph = 0; V.eye0 = NULL; V.eyeW[0] = V.eyeW[1] = NULL; V.sess = 0; memset(v2sh, 0, sizeof v2sh);
}
static uint64_t v2_dtor(void *o, void *fl) { if (o != v2sh) v2_free(); return ((V2F1)v2o[0])(o, fl); }

/* Zwei Fokus-Bildspeicher mit der Klasse des Spiels, gleiches Format und gleiche Groesse wie die Augen. */
static int v2_ensure(uint8_t *o) {
    void *e = *(void **)(o + 0xF0); XrHandle ses = *(XrHandle *)(*(uint8_t **)(o + 0x10) + 0x80); int i, k;
    uint32_t w = V2M(e, 0x38, V2Fu)(e), h = V2M(e, 0x40, V2Fu)(e), pw = w, ph = h; v2_focuspx(&w, &h);
    if (V.sc[0] && V.sc[1] && V.eye0 == e && V.sess == ses && V.w == w && V.h == h && V.pw == pw && V.ph == ph) return 1;
    v2_free();
    XrHandle hd = V2M(e, 0x28, XrHandle (*)(void *))(e);
    for (k = 0; k < v2nfmt; k++) if (v2fmt[k].sc == hd) break;
    if (k == v2nfmt) { logf_("V2: format of the eye images unknown"); return 0; }
    for (i = 0; i < 2; i++) {
        void *s = ((void *(*)(size_t))(V.base + 0x1B124D4))(0x68); if (!s) return 0;
        ((void *(*)(void *, void *))(V.base + 0x1345520))(s, *(void **)((uint8_t *)e + 8));
        if (!V2M(s, 8, V2Fcreate)(s, ses, v2fmt[k].fmt, w, h, v2fmt[k].samples, i ? "xrFocusRight" : "xrFocusLeft")) {
            V2M(s, 0, void *(*)(void *, uint32_t))(s, 1); v2_free(); logf_("V2: focus image %d could not be created", i); return 0; }
        V.sc[i] = s; v2_fade_images(i);
    }
    V.eye0 = e; V.sess = ses; V.w = w; V.h = h; V.pw = pw; V.ph = ph;
    logf_("V2: focus images 2 x %ux%u, outside 2 x %ux%u, format %lld", w, h, pw, ph, (long long)v2fmt[k].fmt);
    return 1;
}

static void v2_rot(const float *q, const float *v, float *o) { /* v mit q drehen */
    float x = 2 * (q[1] * v[2] - q[2] * v[1]), y = 2 * (q[2] * v[0] - q[0] * v[2]), z = 2 * (q[0] * v[1] - q[1] * v[0]);
    o[0] = v[0] + q[3] * x + q[1] * z - q[2] * y; o[1] = v[1] + q[3] * y + q[2] * x - q[0] * z; o[2] = v[2] + q[3] * z + q[0] * y - q[1] * x;
}
/* Fokusausschnitt: gleiche Richtung in der Welt fuer beide Augen (parallel, also passend fuer die Ferne), Groesse in Prozent des Tangensbereichs. */
/* Auge, in dessen Bild die Entfernung gelesen wird: das auf der Seite des Blicks, sonst fehlt sie beim Blick weit nach rechts */
static float v2dpt, v2aim[2] = { -1, -1 }, v2aimL = 1, v2pA, v2pB = .04f; /* 1 / Entfernung des Blickpunkts, Leseort im linken Bild (0..1), Laenge des Strahls je Meter nach vorn, Projektion */
static void v2_focus(const V2View *in, V2View *out, const float *f, const int *pc, const uint32_t *px) { /* f: Richtung im Kopf, pc: Breite und Hoehe in Prozent, px: Bildpunkte */
    float s = 0, q[4], wd[3], d[3], n = 0; int e, i;
    for (i = 0; i < 4; i++) s += in[0].q[i] * in[1].q[i];
    for (i = 0; i < 4; i++) { q[i] = in[0].q[i] + (s < 0 ? -1 : 1) * in[1].q[i]; n += q[i] * q[i]; }
    n = n > 0 ? 1 / sqrtf(n) : 0; for (i = 0; i < 4; i++) q[i] *= n;
    v2_rot(q, f, wd); { float l = sqrtf(wd[0] * wd[0] + wd[1] * wd[1] + wd[2] * wd[2]); if (l > 0) for (i = 0; i < 3; i++) wd[i] /= l; }
    if (f[0] > .05f) v2aimE = 1; else if (f[0] < -.05f) v2aimE = 0;
    for (e = 0; e < 2; e++) {
        float c[4] = { -in[e].q[0], -in[e].q[1], -in[e].q[2], in[e].q[3] }; if (e == v2aimE) { v2_rot(c, wd, d); v2aim[0] = -1; if (d[2] < -.1f) { float l = tanf(in[e].fov[0]), r = tanf(in[e].fov[1]), u = tanf(in[e].fov[2]), w = tanf(in[e].fov[3]), x = (d[0] / -d[2] - l) / (r - l), y = (u - d[1] / -d[2]) / (u - w); if (x >= 0 && x < 1 && y >= 0 && y < 1) { v2aim[0] = x; v2aim[1] = y; v2aimL = 1 / -d[2]; } } }
        float to[3]; for (i = 0; i < 3; i++) to[i] = wd[i] - (in[e].p[i] - (in[0].p[i] + in[1].p[i]) / 2) * v2dpt; v2_rot(c, to, d); out[e] = in[e]; /* v2dpt 0: gleiche Richtung, sonst Richtung zum Blickpunkt */
        float m[2] = { 0, 0 }; if (d[2] < -.1f) { m[0] = d[0] / -d[2]; m[1] = d[1] / -d[2]; }
        for (i = 0; i < 2; i++) { /* i = 0: links, rechts; i = 1: unten, oben */
            int a = i ? 3 : 0, b = i ? 2 : 1; float lo = tanf(in[e].fov[a]), hi = tanf(in[e].fov[b]), z = (hi - lo) * pc[i] / 100.f, l = m[i] - z / 2;
            if (px[i]) l = lo + floorf((l - lo) / (2 * z / px[i]) + .5f) * (2 * z / px[i]); /* Schritte von 2 Bildpunkten = 1 Punkt im DLSS-Eingangsbild, damit nichts flimmert */
            if (l > hi - z) l = hi - z; if (l < lo) l = lo;
            out[e].fov[a] = atanf(l); out[e].fov[b] = atanf(l + z);
        }
    }
}

/* ---------- GPU-Zeit: eine Marke am Bildanfang, eine nach dem letzten Auftrag des Spiels ---------- */
#define V2_Q 6
static struct { int st, cur; ID3D12Device *dv; ID3D12CommandAllocator *al[V2_Q][2]; ID3D12GraphicsCommandList *cl[V2_Q][2]; ID3D12QueryHeap *qh; ID3D12Resource *rb; ID3D12Fence *fe; uint64_t fv, need[V2_Q], *map, hz; int open[V2_Q], ph[V2_Q]; } G2;
static int v2_gpu_init(void) {
    int i, k; HRESULT r = g_queue ? ID3D12CommandQueue_GetDevice(g_queue, &IID_ID3D12Device, (void **)&G2.dv) : E_FAIL; if (FAILED(r)) return -1;
    D3D12_QUERY_HEAP_DESC q = { D3D12_QUERY_HEAP_TYPE_TIMESTAMP, V2_Q * 2, 0 }; D3D12_HEAP_PROPERTIES hp = { D3D12_HEAP_TYPE_READBACK };
    D3D12_RESOURCE_DESC d = { D3D12_RESOURCE_DIMENSION_BUFFER, 0, V2_Q * 16, 1, 1, 1, DXGI_FORMAT_UNKNOWN, { 1, 0 }, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, 0 };
    if (FAILED(ID3D12Device_CreateQueryHeap(G2.dv, &q, &IID_ID3D12QueryHeap, (void **)&G2.qh)) || FAILED(ID3D12Device_CreateFence(G2.dv, 0, 0, &IID_ID3D12Fence, (void **)&G2.fe)) ||
        FAILED(ID3D12Device_CreateCommittedResource(G2.dv, &hp, 0, &d, D3D12_RESOURCE_STATE_COPY_DEST, NULL, &IID_ID3D12Resource, (void **)&G2.rb)) || FAILED(ID3D12Resource_Map(G2.rb, 0, NULL, (void **)&G2.map)) ||
        FAILED(ID3D12CommandQueue_GetTimestampFrequency(g_queue, &G2.hz)) || !G2.hz) return -1;
    for (i = 0; i < V2_Q; i++) for (k = 0; k < 2; k++) {
        if (FAILED(ID3D12Device_CreateCommandAllocator(G2.dv, D3D12_COMMAND_LIST_TYPE_DIRECT, &IID_ID3D12CommandAllocator, (void **)&G2.al[i][k])) ||
            FAILED(ID3D12Device_CreateCommandList(G2.dv, 0, D3D12_COMMAND_LIST_TYPE_DIRECT, G2.al[i][k], NULL, &IID_ID3D12GraphicsCommandList, (void **)&G2.cl[i][k]))) return -1;
        ID3D12GraphicsCommandList_EndQuery(G2.cl[i][k], G2.qh, D3D12_QUERY_TYPE_TIMESTAMP, i * 2 + k);
        if (k) ID3D12GraphicsCommandList_ResolveQueryData(G2.cl[i][k], G2.qh, D3D12_QUERY_TYPE_TIMESTAMP, i * 2, 2, G2.rb, i * 16);
        if (FAILED(ID3D12GraphicsCommandList_Close(G2.cl[i][k]))) return -1;
    }
    return 1; /* die Listen aendern sich nie und werden wiederverwendet */
}
static void v2_push(int k, float ms) { if (V.phase >= 0 && V.stereo > 0 && V.tEnter && now() - V.tEnter > 3 * g_freq && V.n[k] < V2_N) V.s[k][V.n[k]++] = ms; }
static void v2_mark(int k) {
    int i; ID3D12CommandList *l; if (!G2.st) { G2.st = v2_gpu_init(); if (G2.st < 0) logf_("V2: no GPU time available"); } if (G2.st < 0) return;
    if (!k) {
        uint64_t done = ID3D12Fence_GetCompletedValue(G2.fe);
        for (i = 0; i < V2_Q; i++) if (G2.open[i] == 2 && done >= G2.need[i]) { G2.open[i] = 0; if (G2.ph[i] == V.phase && G2.map[i * 2 + 1] > G2.map[i * 2]) v2_push(4, (float)((G2.map[i * 2 + 1] - G2.map[i * 2]) * 1000.0 / G2.hz)); }
        G2.cur = -1; for (i = 0; i < V2_Q; i++) if (!G2.open[i]) { G2.cur = i; break; }
        if (G2.cur < 0) return; G2.open[G2.cur] = 1; G2.ph[G2.cur] = V.phase;
    }
    if (G2.cur < 0 || G2.open[G2.cur] != 1) return;
    l = (ID3D12CommandList *)G2.cl[G2.cur][k]; ID3D12CommandQueue_ExecuteCommandLists(g_queue, 1, &l);
    if (k) { G2.need[G2.cur] = ++G2.fv; ID3D12CommandQueue_Signal(g_queue, G2.fe, G2.fv); G2.open[G2.cur] = 2; }
}

#include "v2b.h"
#include "v2c.h"
#include "v2d.h"
#include "v2e.h"
#include "v2f.h"
#include "v2g.h"
#include "v2h.h"
#include "v2i.h"
#include "v2k.h"
#include "v2m.h"
#include "v2n.h"
/* ---------- Bildanfang ---------- */
static void v2_depth_step(void);
static uint64_t v2_begin(void *obj, void *rd) {
    uint64_t r = ((V2F1)v2o[0x20 / 8])(obj, rd); uint8_t *o = obj; int i, want;
    if (obj == v2sh || !o[0x3C] || !o[0x3D]) return r;
    if (*(int64_t *)(o + 0x58) == V.pdt) return r;
    V.pdt = *(int64_t *)(o + 0x58);
    if (G2.st > 0 && G2.cur >= 0 && G2.open[G2.cur] == 1) G2.open[G2.cur] = 0; else ; /* voriges Bild ohne Abgabe */
    v2_mark(0);
    v2_prof_tick();
    V2View *in = *(V2View **)(o + 0xC0); size_t nv = in ? (size_t)(*(uint8_t **)(o + 0xC8) - (uint8_t *)in) / sizeof(V2View) : 0;
    want = V.want && !V.dead && *(void **)(o + 0xF0) && *(void **)(o + 0xF8) && nv >= 2;
    if (V.acq) v2_release();
    if (want && !v2_ensure(o)) { V.dead = 1; want = 0; }
    if (want && o[0x3E]) {
        for (i = 0; i < 2 && want; i++) if (!V2M(V.sc[i], 0x10, uint8_t (*)(void *))(V.sc[i]) || !V2M(V.sc[i], 0x18, uint8_t (*)(void *))(V.sc[i])) want = 0;
        if (want) V.acq = 1; else { v2_release(); V.dead = 1; logf_("V2: focus image not available, back to two views"); }
    }
    if (want) {
        { float g[3]; int pc[2] = { V.fw, V.fh }; uint32_t px[2] = { V.w, V.h }; v2_gaze(g); v2_depth_step(); v2_focus(in, V.view, g, pc, px); } V.mixed = V.alpha = 0; for (i = 0; i < 2; i++) { V.eyeW[i] = *(uint8_t **)(o + 0xF0 + 8 * i); memcpy(V.eyeFov[i], in[i].fov, 16); }
        memcpy(v2sh, o, V2_OBJ); *(void **)(v2sh + 0xF0) = V.sc[0]; *(void **)(v2sh + 0xF8) = V.sc[1]; *(void **)(v2sh + 0x100) = NULL;
        *(void **)(v2sh + 0xC0) = V.view; *(void **)(v2sh + 0xC8) = V.view + 2; v2sh[0x40] = v2sh[0x41] = v2sh[0x42] = 0;
    }
    if (want) v2_images();
    V.bindF = 0;
    if (V.four != want) { V.four = want; logf_("V2: the game now draws %d views", want ? 4 : 2); }
    return r;
}

/* ---------- Bildabgabe: Fokusbilder als zweite Ebene direkt ueber dem Bild des Spiels ---------- */
static void v2_inset(V2PView *p, int w, int h) { /* aeusserste Punkte nicht zeigen: Ausschnitt und Winkel gleich weit nach innen, das Bild bleibt an seiner Stelle */
    const int n = w > 64 && h > 64 ? V2_INSET : 0; float l = tanf(p->fov[0]), r = tanf(p->fov[1]), u = tanf(p->fov[2]), d = tanf(p->fov[3]), x = (r - l) * n / w, y = (u - d) * n / h;
    p->rc[0] = p->rc[1] = n; p->rc[2] = w - 2 * n; p->rc[3] = h - 2 * n; if (n) { p->fov[0] = atanf(l + x); p->fov[1] = atanf(r - x); p->fov[2] = atanf(u - y); p->fov[3] = atanf(d + y); }
}
static const void *v2_layers(const void *info) {
    static uint8_t c[0x28]; static const void *ls[40]; static V2PView pv[2]; static V2Proj pr; uint32_t k, n, j = 0; int i, done = 0;
    if (!V.acq) return info;
    int drawn = v2sh[0x40] && v2sh[0x41]; v2_release(); InterlockedIncrement(&V.frames4);
    if (!drawn || !info) return info;
    InterlockedIncrement(&V.drawn4);
    n = *(const uint32_t *)((const uint8_t *)info + 0x1C); const void *const *l = *(const void *const *const *)((const uint8_t *)info + 0x20); if (!l || n > 30) return info;
    for (k = 0; k < n; k++) {
        ls[j++] = l[k]; const V2Proj *g = l[k]; if (done || !g || g->type != 35 || g->n != 2) continue;
        memset(pv, 0, sizeof pv); memset(&pr, 0, sizeof pr); pr.type = 35; pr.flags = V.alpha; /* 2 = Deckkraft aus dem Bild */ pr.space = g->space; pr.n = 2; pr.v = pv;
        for (i = 0; i < 2; i++) { pv[i].type = 48; memcpy(pv[i].q, V.view[i].q, 28 + 16); pv[i].sc = V2M(V.sc[i], 0x28, XrHandle (*)(void *))(V.sc[i]); v2_inset(&pv[i], (int)V.w, (int)V.h); }
        ls[j++] = &pr; done = 1;
    }
    if (!done) return info;
    memcpy(c, info, sizeof c); *(uint32_t *)(c + 0x1C) = j; *(const void ***)(c + 0x20) = ls; return c;
}

/* ---------- Messplan: laeuft von selbst, sobald man auf der Strecke ist ---------- */
static const struct { const char *name; int four, dlss, eye, outer, sec, cam, vrs, clean, scale, lut, pre, lod, far_, rnd, dl, dv, cull, small_, mir, s3, gfx; } v2p[] = { /* Testlauf (TestRun=1) der Reihe nach, sonst gilt nur die letzte Zeile */
    { "driving", 1, DL_DLAA, 1, 6, 25, 1, 2, 1, 77, 1, 1, 1, 100, 1, 100, 100, 2, 0, 0, 0 } };
#define V2_P ((int)(sizeof v2p / sizeof *v2p))
static int v2lodOk, v2test; static volatile LONG v2endBeep;
static float v2_med(float *a, int n, double p) { if (!n) return 0; qsort(a, n, sizeof *a, cmpf); return a[(int)(n * p)]; }
static LONG v2depN; static void v2_report(void) {
    int n = V.n[0]; if (n < 20) { logf_("V2 result %d: too few frames", V.phase); return; } double sum = 0; int i; for (i = 0; i < n; i++) sum += V.s[0][i];
    logf_("V2 result %d (%s, outside %d): %.1f fps | frame median %.2f p95 %.2f ms | processor drawing %.2f p95 %.2f | processor between frames %.2f | waiting %.2f | graphics card %.2f p95 %.2f ms | %d frames, missed refreshes %d, focus drawn %ld of %ld",
        V.phase, v2p[V.phase].name, (int)v2outer, n * 1000 / sum, v2_med(V.s[0], n, .5), v2_med(V.s[0], n, .95), v2_med(V.s[1], V.n[1], .5), v2_med(V.s[1], V.n[1], .95), v2_med(V.s[2], V.n[2], .5), v2_med(V.s[3], V.n[3], .5),
        v2_med(V.s[4], V.n[4], .5), v2_med(V.s[4], V.n[4], .95), n, g_missAll - V.miss0, V.drawn4, V.frames4);
    logf_("V2: focus window moved in %ld pictures, movement data corrected%s, unusable %ld", v2camN, v2p[V.phase].cam ? "" : " (off)", v2camBad);
    logf_("V2: outside shading rate %ld, drawing steps %ld, depth steps %ld, scene not known %ld", v2vrs, v2vrsN, v2preN, v2vrsSkip);
    { int i, n = 0; for (i = 0; i < 16; i++) n += v2lo[i].o && g_fn - v2lo[i].seen <= 2; logf_("V2: cloud shadow tables calculated %ld, saved %ld, moved %ld, objects %d", v2lutN, v2lutSkip, v2lutMove, n); }
    logf_("V2: model distance %ld %%, view distance %ld %%, used %ld times", v2dLod, v2dView, v2distN);
    logf_("V2: focus %ux%u, outside %ux%u, own size used: images %ld, scene %ld, targets %ld, DLSS %ld %ld", V.w, V.h, V.pw, V.ph, v2szN[0], v2szN[1], v2szN[5], v2szN[3], v2szN[4]);
    v2_viewreport();    v2_cullreport();
    logf_("V2: distance measured in %ld pictures", InterlockedExchange(&v2depN, 0));
    logf_("V2: corner radius %ld %%, coarser edge %s, drawing steps with it %ld; gaze lost, focus held in %d pictures", v2round, v2rim && v2rimOn ? "on" : "off", v2imgN, v2held); v2held = 0;
    if (v2clean) v2_clean_report();
    if (v2profOn) v2_prof_report();
}
static void v2_enter(int p, LONG64 t) {
    v2_viewreset(); V.phase = p; V.tEnter = t; memset(V.n, 0, sizeof V.n); V.miss0 = g_missAll; V.frames4 = V.drawn4 = 0; V.want = v2p[p].four; v2two = v2test && !v2p[p].four; V.eye = v2s.eye && (!v2test || v2p[p].eye); const int dm = v2test && v2p[p].dlss != DL_DLAA ? v2p[p].dlss : v2s.dlss; v2sNew = 0; if (g_preset != v2s.in) { g_preset = v2s.in; InterlockedOr(&g_preNew, 0x1C); } InterlockedExchange(&v2camFix, v2p[p].cam); InterlockedExchange(&v2vrs, v2p[p].vrs); g_uqScale = v2p[p].scale; InterlockedExchange(&v2lut, v2p[p].lut); InterlockedExchange(&v2lutN, 0); InterlockedExchange(&v2lutSkip, 0); InterlockedExchange(&v2lutMove, 0); InterlockedExchange(&v2pre, v2p[p].pre); InterlockedExchange(&v2lod, v2lodOk && v2p[p].lod); InterlockedExchange(&v2far, v2p[p].far_); InterlockedExchange(&v2preN, 0); InterlockedExchange(&v2rim, v2p[p].rnd); InterlockedExchange(&v2s3t, v2p[p].s3); InterlockedExchange(&v2imgN, 0); InterlockedExchange(&v2dLod, v2p[p].dl); InterlockedExchange(&v2dView, v2p[p].dv); InterlockedExchange(&v2distN, 0); InterlockedExchange(&v2cull, v2p[p].cull); memset(v2cuN, 0, sizeof v2cuN); memset(v2cuO, 0, sizeof v2cuO); memset(v2cuM, 0, sizeof v2cuM); memset(v2cuS, 0, sizeof v2cuS); InterlockedExchange(&v2small, v2p[p].small_); InterlockedExchange(&v2mir, v2p[p].mir ? v2p[p].mir : v2s.mir); v2gazeFroz = 0; InterlockedExchange(&v2clean, v2p[p].clean); InterlockedExchange(&v2cleanN, 0); InterlockedExchange(&v2vrsN, 0); InterlockedExchange(&v2vrsSkip, 0); InterlockedExchange(&v2camN, 0); InterlockedExchange(&v2camBad, 0); int ou = v2test && v2p[p].outer == 11 ? 11 : v2s.out; if (InterlockedExchange(&v2outer, ou) != ou) InterlockedOr(&g_preNew, 3); v2_prof(v2s.meas || v2test); if (g_dlss_mode != dm) { g_dlss_mode = dm; g_dlWait = 0; }
    if (v2test) InterlockedExchange(&V.beep, 1); logf_("V2 phase %d: %s, DLSS %d, model outside %d, focus %d, mirrors %s", p, v2p[p].name, dm, (int)v2outer, v2s.in, v2mir == 2 ? "off" : v2mir == 4 ? "by gaze" : v2mir == 3 ? "reduced" : "full");
}
static void v2_plan(int pl, LONG64 t) { /* nach jeder Abgabe */
    if (!V.ok) return;
    if (!pl) { /* Menue oder Laden: zwei Ansichten, Phase beginnt danach neu */ if (V.stereo > 0 && V.phase >= 0) { logf_("V2: picture for both eyes gone (menu)"); if (V.tEnter) v2_report(); } V.stereo = 0; V.want = 0; V.tEnter = 0; V.last = 0; return; }
    if (!V.stereo++) V.t0 = t;
    v2_cullcheck(); if (V.last) v2_push(0, ms_(t - V.last)); V.last = t;
    if (V.stereo < 36 || t - V.t0 < 2 * g_freq) return;
    if (V.phase < 0) { v2test = v2s.test; v2_enter(v2test ? 0 : V2_P - 1, t); }
    else if (!V.tEnter || v2sNew) v2_enter(V.phase, t);
    else if ((v2test || v2s.meas) && t - V.tEnter >= v2p[V.phase].sec * g_freq) /* sonst nur im Menue auswerten: kostet einige ms */ { v2_report(); v2_prof(0); if (V.phase + 1 < V2_P) v2_enter(V.phase + 1, t); else { if (v2test) { v2test = 0; logf_("V2: test run finished"); InterlockedExchange(&v2endBeep, 1); } v2_enter(V.phase, t); } }
}
static void v2_logwork(void) { LONG b = InterlockedExchange(&V.beep, 0); if (!V.on) return; vmem_log(); v2_keys(); v2_nvml(); if (InterlockedExchange(&v2frozBeep, 0) && v2s.snd) { int i; for (i = 0; i < 3; i++) { Beep(330, 220); Sleep(60); } } while (b-- > 0) { Beep(880, 110); Sleep(90); } if (InterlockedExchange(&v2endBeep, 0)) { WritePrivateProfileStringW(L"QuadViews", L"TestRun", L"0", v2ini); Beep(1320, 700); } }

/* ---------- Einbau ---------- */
static int v2_patch(uint8_t *base, int apply) { /* 1 = passt genau zu dieser Spielversion */
    static void *const hk[32] = { [0] = (void *)v2_dtor, [4] = (void *)v2_begin, [11] = (void *)v2_count, [12] = (void *)v2_scene, [13] = (void *)v2_type, [16] = (void *)v2_fov, [17] = (void *)v2_rect, [18] = (void *)v2_aspect,
        [22] = (void *)v2_eyeoff, [24] = (void *)v2_width, [25] = (void *)v2_height, [28] = (void *)v2_viewport, [29] = (void *)v2_bind, [30] = (void *)v2_finish };
    IMAGE_NT_HEADERS64 *nt = (void *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew); void **vt = (void **)(base + V2_VT); int i; DWORD old;
    if (nt->OptionalHeader.SizeOfImage < 0x2C00000) return 0;
    for (i = 0; i < (int)(sizeof v2sig / sizeof *v2sig); i++) {
        if (memcmp(base + v2sig[i].rva, v2sig[i].b, 16)) { logf_("V2: %s is different", v2sig[i].name); return 0; }
        if (v2sig[i].slot >= 0 && vt[v2sig[i].slot / 8] != (void *)(base + v2sig[i].rva)) { logf_("V2: table entry %s is different", v2sig[i].name); return 0; }
    }
    if (!apply) return 1;
    V.base = base; memcpy(v2o, vt, sizeof v2o);
    if (!VirtualProtect(vt, 0xF8, PAGE_READWRITE, &old)) return 0;
    for (i = 0; i < 31; i++) if (hk[i]) vt[i] = hk[i];
    VirtualProtect(vt, 0xF8, old, &old); v2_viewhooks(base); v2_sizehooks(base); v2_dbhook(base); logf_("V2: movement data correction %s", v2_camhook(base) ? "active" : "NOT applied"); logf_("V2: coarser shading outside %s", v2_drawhook(base) ? "available" : "NOT available"); logf_("V2: cloud shadow saving %s", v2_luthook(base) ? "available" : "NOT available"); v2lodOk = v2_lodhook(base); logf_("V2: object distances %s", v2_disthook(base) ? "available" : "NOT available"); logf_("V2: objects sorted per view %s", v2_cullhook(base) ? "available" : "NOT available"); logf_("V2: same detail in focus and outside %s", v2lodOk ? "available" : "NOT available"); return 1;
}
static int v2_init(void) {
    int i; V.phase = -1; for (i = 0; i < 5; i++) if (!(V.s[i] = malloc(V2_N * sizeof(float)))) return 0;
    v2_ini();
    return V.ok = v2_patch((uint8_t *)GetModuleHandleW(NULL), 1);
}
static void v2_scale(uint8_t *v, uint32_t n) { /* XrViewConfigurationView: 0x10 Breite, 0x18 Hoehe */
    uint32_t i; for (i = 0; i < n; i++, v += 0x28) { uint32_t *w = (uint32_t *)(v + 0x10), *h = (uint32_t *)(v + 0x18); static int once; if (!once++) logf_("V2: %ux%u per eye, focus %d %% wide, %d %% high", *w, *h, V.fw, V.fh); v2nat[0] = *w; v2nat[1] = *h; int sp = v2_split() && V.out; *w = (*w * (sp ? V.out : V.fw) + 50) / 100; *h = (*h * (sp ? V.out : V.fh) + 50) / 100; }
}
EXPORT XrResult xrEnumerateViewConfigurationViews(XrHandle inst, uint64_t sys, int32_t type, uint32_t cap, uint32_t *n, void *v) {
    XF((XrHandle, uint64_t, int32_t, uint32_t, uint32_t *, void *), xrEnumerateViewConfigurationViews); if (!p_xrEnumerateViewConfigurationViews) return -2;
    XrResult r = p_xrEnumerateViewConfigurationViews(inst, sys, type, cap, n, v); if (r >= 0 && V.ok && type == 2 && v && n && cap >= *n) v2_scale(v, *n); return r;
}
EXPORT XrResult xrCreateSwapchain(XrHandle s, const void *info, XrHandle *sc) {
    XF((XrHandle, const void *, XrHandle *), xrCreateSwapchain); if (!p_xrCreateSwapchain) return -2;
    XrResult r = p_xrCreateSwapchain(s, info, sc); const uint8_t *i = info;
    if (V.ok && r >= 0 && i && sc) {
        int k = v2nfmt < 16 ? v2nfmt : 0; if (v2nfmt == 16) { memmove(v2fmt, v2fmt + 1, sizeof v2fmt - sizeof *v2fmt); k = 15; }
        v2fmt[k].sc = *sc; v2fmt[k].fmt = *(const int64_t *)(i + 0x20); v2fmt[k].samples = *(const uint32_t *)(i + 0x28); v2fmt[k].w = *(const uint32_t *)(i + 0x2C); v2fmt[k].h = *(const uint32_t *)(i + 0x30); if (v2nfmt < 16) v2nfmt++;
        logf_("V2: images %ux%u format %lld", v2fmt[k].w, v2fmt[k].h, (long long)v2fmt[k].fmt);
    }
    return r;
}
