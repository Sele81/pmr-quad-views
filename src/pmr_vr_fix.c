/* PMR VR Fix 1.2 by MJFox - unofficial VR fixes for Project Motor Racing (SPDX-License-Identifier: MIT)
 *
 * Installed as x64\openxr_loader.dll. All OpenXR calls are forwarded to the game's own loader, which
 * the installer keeps as openxr_loader_orig.dll. Game code is only changed in memory, never on disk.
 *
 *  SrgbFix    The game prefers linear UNORM swapchains. Some runtimes show those as if they were sRGB:
 *             too dark, too contrasty. Hide the UNORM formats so the game picks an sRGB one.
 *  DlssPerEye Both eyes share one DLSS history (one Streamline viewport). Give every eye its own.
 *  MvecFix    The motion vector texture for DLSS keeps the size of the 2D view after switching to VR.
 *             Make it follow the render resolution.
 *  MouseFix   In VR the 16:9 menu is centred in the monitor window, but the mouse is mapped over the
 *             whole window. Take the bars into account.
 *  HeightFix  The game's own recentring (at race start and with the "reset head tracking" key) handles
 *             direction, forward/back and sideways, but not the height. Switch the height on as well.
 *  FreezeFix  While you drive, the game now and then rewrites its whole shader archive (about 1 GB) and
 *             locks it for that time, so the picture can freeze for seconds. Postpone that in VR until a
 *             menu is open. The game always saves the archive when it is closed.
 *  PoolFix    The game throws away and rebuilds its whole pool of render targets as soon as one single memory block
 *             had to be added, which takes about 100 ms and can repeat every other frame. Allow a few new blocks.
 *  PumpFix    Fast wheels and pedals send thousands of input messages per second. The game fetches all of them
 *             in one frame, which can cost it 10-30 ms. Limit the time per frame; nothing is dropped.
 *  CenterFix  The game centres the view wrongly if the head is turned more than 90 degrees away from the zero
 *             direction of the headset. Calculate the direction correctly.
 *  AutoCenter Centre the view once after the start, as soon as the headset is worn.
 *  Foveated   Optional: full detail only where you look (eye tracker) or in the middle of the view.
 *  Dlss       Optional: DLSS mode in VR, which the game locks in its menu.
 *
 * Ctrl+Enter (see PanelKey) while driving opens a settings panel in the headset.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <emmintrin.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>
#define COBJMACROS
#define INITGUID
#include <d3d12.h>
#include <dxgi1_4.h>
/* D3D12 shading rates: 0 = every pixel, 5 = one result per 2x2 pixels, 10 = one per 4x4 pixels.
 * m: one byte per tile. t: tan of the view angles left, right, up, down. g: viewing direction (length 1, forward = 0,0,-1).
 * in/out: radius in degrees of full detail and of 2x2. add: keep the finer value that is already there. */
static void zones_fill(uint8_t *m, int pitch, int tw, int th, int w, int h, int tile, const float *t, const float *g, float in, float out, uint8_t far_, int add) {
    float ci = cosf(in / 57.29578f), co = cosf(out / 57.29578f); int x, y; ci *= ci; co *= co;
    for (y = 0; y < th; y++, m += pitch) {
        float vy = t[2] + (t[3] - t[2]) * ((y + 0.5f) * tile / h);
        x=0;
        // Four tiles in parallel, same angular cutoffs as the scalar tail.
        __m128 ypart=_mm_set1_ps(vy*g[1]), yy=_mm_set1_ps(vy*vy),zero=_mm_setzero_ps();
        for(;x+3<tw;x+=4){
            __m128 px=_mm_add_ps(_mm_set1_ps((float)x),_mm_setr_ps(.5f,1.5f,2.5f,3.5f));
            __m128 vx=_mm_add_ps(_mm_set1_ps(t[0]),_mm_mul_ps(_mm_set1_ps(t[1]-t[0]),_mm_div_ps(_mm_mul_ps(px,_mm_set1_ps((float)tile)),_mm_set1_ps((float)w))));
            __m128 dot=_mm_sub_ps(_mm_add_ps(_mm_mul_ps(vx,_mm_set1_ps(g[0])),ypart),_mm_set1_ps(g[2]));
            __m128 d2=_mm_mul_ps(dot,dot), len=_mm_add_ps(_mm_add_ps(_mm_mul_ps(vx,vx),yy),_mm_set1_ps(1));
            __m128 front=_mm_cmpgt_ps(dot,zero);
            __m128i nearMask=_mm_castps_si128(_mm_and_ps(front,_mm_cmpge_ps(d2,_mm_mul_ps(len,_mm_set1_ps(ci)))));
            __m128i midMask=_mm_castps_si128(_mm_and_ps(front,_mm_cmpge_ps(d2,_mm_mul_ps(len,_mm_set1_ps(co)))));
            __m128i val=_mm_andnot_si128(nearMask,_mm_or_si128(_mm_and_si128(midMask,_mm_set1_epi32(5)),_mm_andnot_si128(midMask,_mm_set1_epi32(far_))));
            val=_mm_packs_epi32(val,val); val=_mm_packus_epi16(val,val);
            if(add){int old;memcpy(&old,m+x,4);val=_mm_min_epu8(val,_mm_cvtsi32_si128(old));}
            int bits=_mm_cvtsi128_si32(val);memcpy(m+x,&bits,4);
        }
        for (; x < tw; x++) {
            float vx = t[0] + (t[1] - t[0]) * ((x + 0.5f) * tile / w), d = vx * g[0] + vy * g[1] - g[2], c = d * d, l = vx * vx + vy * vy + 1;
            uint8_t v = d <= 0 ? far_ : c >= ci * l ? 0 : c >= co * l ? 5 : far_;
            if (!add || v < m[x]) m[x] = v;
        }
    }
}
typedef struct { float msOn, msOff; uint32_t tOn, tOff; } GpuTimes; /* GPU time with/without foveation and when it was measured */

typedef int32_t XrResult;
typedef uint64_t XrHandle;
#define EXPORT __declspec(dllexport)

static HMODULE g_self, g_orig;
static wchar_t g_dir[MAX_PATH];
static int g_srgb = 1, g_dlss = 1, g_mvec = 1, g_mouse = 1, g_height = 1, g_freeze = 1, g_preset = 0;
static volatile LONG64 g_vrSeen; /* QPC time of the last xrEndFrame */
static CRITICAL_SECTION g_cs;
static FILE *g_log;

static char g_lb[65536]; static int g_ln; static int g_async;
static void log_flush(void) { /* the file is written by the log thread, never by a game thread while VR runs */
    static char t[65536]; EnterCriticalSection(&g_cs); int n = g_ln; memcpy(t, g_lb, n); g_ln = 0; LeaveCriticalSection(&g_cs);
    if (g_log && n) { fwrite(t, 1, n, g_log); fflush(g_log); }
}
static void logf_(const char *fmt, ...) {
    char b[1200]; SYSTEMTIME t; GetLocalTime(&t);
    int n = snprintf(b, 32, "%02d:%02d:%02d ", t.wHour, t.wMinute, t.wSecond);
    va_list a; va_start(a, fmt); int m = vsnprintf(b + n, sizeof b - n - 2, fmt, a); va_end(a);
    n += m < 0 ? 0 : m > (int)sizeof b - n - 3 ? (int)sizeof b - n - 3 : m; b[n++] = '\n';
    EnterCriticalSection(&g_cs); if (g_ln + n <= (int)sizeof g_lb) { memcpy(g_lb + g_ln, b, n); g_ln += n; } LeaveCriticalSection(&g_cs);
    if (!g_async) log_flush();
}

static char g_bad[160]; /* parts that do not fit this version of the game, shown in the settings panel */
static void bad(const char *n) { if (!strstr(g_bad, n) && strlen(g_bad) + strlen(n) + 3 < sizeof g_bad) { if (g_bad[0]) strcat(g_bad, ", "); strcat(g_bad, n); } }

static void *orig(const char *name) {
    if (!g_orig) {
        wchar_t p[MAX_PATH + 40];
        swprintf(p, MAX_PATH + 40, L"%lsopenxr_loader_orig.dll", g_dir);
        g_orig = LoadLibraryW(p);
        if (!g_orig) { logf_("ERROR: openxr_loader_orig.dll not loadable (%lu)", GetLastError()); return NULL; }
    }
    return (void *)GetProcAddress(g_orig, name);
}

/* ---------- OpenXR ---------- */
typedef XrResult (*PFN_fmt)(XrHandle, uint32_t, uint32_t *, int64_t *);
typedef XrResult (*PFN_end)(XrHandle, const void *);
typedef XrResult (*PFN_wait)(XrHandle, const void *, void *);
static LONG64 now(void); static int vr_active(void);

EXPORT XrResult xrEnumerateSwapchainFormats(XrHandle s, uint32_t cap, uint32_t *count, int64_t *out) {
    static PFN_fmt f; if (!f) f = (PFN_fmt)orig("xrEnumerateSwapchainFormats");
    if (!f) return -2; /* XR_ERROR_RUNTIME_FAILURE */
    if (!g_srgb || !count) return f(s, cap, count, out);
    int64_t all[256]; uint32_t n = 0;
    XrResult r = f(s, 0, &n, NULL);
    if (r < 0 || n == 0 || n > 256) return f(s, cap, count, out);
    r = f(s, n, &n, all);
    if (r < 0) return r;
    int have = 0; uint32_t i, k = 0;
    for (i = 0; i < n; i++) if (all[i] == 29 || all[i] == 91) have = 1;
    if (have) { for (i = 0; i < n; i++) if (all[i] != 28 && all[i] != 87) all[k++] = all[i]; }
    else k = n;
    static LONG once;
    if (!InterlockedExchange(&once, 1)) {
        char b[600]; int o = 0;
        for (i = 0; i < k && o < 560; i++) o += snprintf(b + o, sizeof b - o, " %lld", (long long)all[i]);
        logf_("swapchain formats: runtime %u, offered to game %u (sRGB available: %d):%s", n, k, have, b);
    }
    *count = k;
    if (cap == 0) return 0;
    if (cap < k || !out) return -11; /* XR_ERROR_SIZE_INSUFFICIENT */
    memcpy(out, all, k * sizeof *out);
    return 0;
}

static volatile LONG g_eye;          /* DLSS evaluations since the last xrEndFrame */
static LONG64 g_freq;
static volatile LONG g_drive; /* stereo picture right now */
static volatile LONG g_usedIds;
static int cmpf(const void *a, const void *b) { float x = *(float *)a, y = *(float *)b; return (x > y) - (x < y); }
static LONG64 now(void) { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart; }

/* ---------- centre the view once after the start ----------
 * The game only recentres at race start or on request, so its menu can be anywhere. Trigger the game's own function once
 * the headset is worn: head upright, calm for 1.5 s, but not perfectly still like a headset lying on a table.
 * Game object (found when it creates its VIEW space): +80h session, +90h raw LOCAL space, +98h VIEW space, vtable slot 7 = recentre. */
static int g_center, g_yaw, g_tilt; static LONG64 g_driveT; /* since when the stereo picture is on */ static uint8_t *g_hmd; static int g_cArmed = 1, g_cDriven, g_cStill, g_cGo;
static float g_cMin[6], g_cMax[6]; static int g_cN; static LONG64 g_cT0, g_cFirst;
/* The game takes the viewing direction from an arcsine, which only covers -90..90 degrees: with the headset's zero direction
 * further away than that, the view is mirrored to a wrong place. Same function with the correct angle.
 * +0Bh pose valid, +0Dh use x/z, +0Eh use height, +D0h head rotation (x,y,z,w), +E0h head position in the raw space. */
typedef uint8_t (*PFN_setpose)(void *, const float *);
static PFN_setpose g_setpose; static void (*o_recenter)(void *);
static void h_recenter(void *hmd) {
    const uint8_t *o = hmd; const float *q = (const float *)(o + 0xD0), *p = (const float *)(o + 0xE0);
    if (!o[0xB] || !*(const XrHandle *)(o + 0x80) || !*(const XrHandle *)(o + 0x90)) return;
    float sx = 2 * (q[0] * q[2] + q[3] * q[1]), cz = 1 - 2 * (q[0] * q[0] + q[1] * q[1]);
    if (sx * sx + cz * cz < 0.01f) { o_recenter(hmd); return; } /* looking straight up or down */
    float a = atan2f(sx, cz) / 2, s = sinf(a), c = cosf(a), n[7] = { 0, s, 0, c, o[0xD] ? p[0] : 0, o[0xE] ? p[1] : 0, o[0xD] ? p[2] : 0 };
    if (g_tilt) {
        /* Optional: take over the tilt of the head as well (1 = up/down, 2 = also sideways), up to 20 degrees. The game centres
         * by itself in the first seconds of a race; keep the previous tilt then, the driver may be looking at the wheel. */
        static float tx, tz; /* half angles */
        if (!(g_drive && now() - g_driveT < 12 * g_freq)) {
            float up = 2 * (q[3] * q[0] - q[1] * q[2]); /* height of the viewing direction = sin(pitch) */
            float pi = asinf(up > 1 ? 1 : up < -1 ? -1 : up) / 2, ro = atan2f(2 * (q[0] * q[1] + q[3] * q[2]), 1 - 2 * (q[0] * q[0] + q[2] * q[2])) / 2;
            tx = fabsf(pi) < 0.1746f ? pi : 0; tz = g_tilt > 1 && fabsf(ro) < 0.1746f ? ro : 0;
        }
        float x = sinf(tx), w = cosf(tx), z = sinf(tz), v = cosf(tz); /* yaw * pitch * roll */
        float px = c * x, py = s * w, pz = -s * x, pw = c * w;
        n[0] = px * v + py * z; n[1] = py * v - px * z; n[2] = pz * v + pw * z; n[3] = pw * v - pz * z;
        logf_("tilt: up/down %.1f, sideways %.1f deg", tx * 114.59156f, tz * 114.59156f);
    }
    g_setpose(hmd, n);
}
static int patch_yaw(uint8_t **slot, uint8_t *f, uint8_t *lo, uint8_t *hi) {
    static const uint8_t c[] = { 0x48,0x89,0x5C,0x24,0x18, 0x57, 0x48,0x83,0xEC,0x60 };
    DWORD old; int32_t d;
    if (f[0x131] != 0x48 || f[0x132] != 0x8B || f[0x133] != 0xCB || f[0x134] != 0xE8) return 0; /* mov rcx,rbx / call setpose */
    memcpy(&d, f + 0x135, 4); uint8_t *t = f + 0x139 + d;
    if (t < lo || t + sizeof c > hi || memcmp(t, c, sizeof c)) return 0;
    g_setpose = (PFN_setpose)t; o_recenter = (void (*)(void *))f;
    if (!VirtualProtect(slot, 8, PAGE_READWRITE, &old)) return 0;
    *slot = (uint8_t *)h_recenter; VirtualProtect(slot, 8, old, &old); return 1;
}
static void find_hmd(XrHandle s, XrHandle *space) {
    static const uint8_t a[] = { 0x48,0x89,0x5C,0x24,0x08, 0x55, 0x48,0x8B,0xEC, 0x48,0x81,0xEC,0x80,0x00,0x00,0x00, 0x80,0x79,0x0B,0x00, 0x48,0x8B,0xD9 };
    uint8_t *b = (uint8_t *)GetModuleHandleW(NULL), *o = (uint8_t *)space - 0x98; IMAGE_NT_HEADERS64 *nt = (void *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew);
    uint8_t *e = b + nt->OptionalHeader.SizeOfImage, *v = NULL, *f = NULL; int ok = 0;
    if (!g_center && !g_yaw) return;
    if (!((uintptr_t)o & 7) && *(XrHandle *)(o + 0x80) == s) {
        v = *(uint8_t **)o;
        if (v > b && v + 0x40 < e) { f = *(uint8_t **)(v + 0x38); ok = f == (uint8_t *)h_recenter || (f > b && f + 0x140 < e && !memcmp(f, a, sizeof a)); }
    }
    g_hmd = ok && g_center ? o : NULL; g_cN = 0;
    int y = ok && g_yaw && (f == (uint8_t *)h_recenter || patch_yaw((uint8_t **)(v + 0x38), f, b, e));
    if (g_yaw && !y) bad("CenterFix");
    if (g_center && !ok) bad("AutoCenter");
    logf_("CenterFix: %s", !g_yaw ? "off" : y ? "active" : "NOT applied (code not found, different game version?)");
    logf_("AutoCenter: %s", !g_center ? "off" : ok ? "ready" : "NOT possible (object not found, different game version?)");
}
typedef XrResult (*PFN_loc)(XrHandle, XrHandle, int64_t, void *);
EXPORT XrResult xrLocateSpace(XrHandle space, XrHandle base, int64_t time, void *loc) {
    static PFN_loc f; if (!f) f = (PFN_loc)orig("xrLocateSpace");
    if (!f) return -2;
    XrResult r = f(space, base, time, loc);
    if (!g_hmd || r < 0 || !loc || g_cDriven || space != *(XrHandle *)(g_hmd + 0x98) || base != *(XrHandle *)(g_hmd + 0x90)) return r;
    if (g_drive) { g_cDriven = 1; return r; } /* never during a race; the game centres at race start itself */
    LONG64 t = now(); if (!g_cFirst) g_cFirst = t;
    if (t - g_cFirst < 2 * g_freq) return r;
    const uint8_t *l = loc; const float *q = (const float *)(l + 0x18), *p = (const float *)(l + 0x28); int i, moved = 0, bad = (*(const uint64_t *)(l + 0x10) & 3) != 3;
    float c[6] = { p[0], p[1], p[2], -2 * (q[0] * q[2] + q[3] * q[1]), -2 * (q[1] * q[2] - q[3] * q[0]), -1 + 2 * (q[0] * q[0] + q[1] * q[1]) };
    if (1 - 2 * (q[0] * q[0] + q[2] * q[2]) < 0.85f) bad = 1; /* tilted by more than about 30 degrees */
    if (bad) { g_cN = 0; return r; }
    if (!g_cN) { memcpy(g_cMin, c, sizeof c); memcpy(g_cMax, c, sizeof c); g_cT0 = t; }
    g_cN++;
    for (i = 0; i < 6; i++) {
        if (c[i] < g_cMin[i]) g_cMin[i] = c[i]; if (c[i] > g_cMax[i]) g_cMax[i] = c[i];
        float d = g_cMax[i] - g_cMin[i]; if (d > (i < 3 ? 0.08f : 0.2f)) { g_cN = 0; g_cStill = 0; return r; } /* still moving a lot */
        if (d > (i < 3 ? 0.0015f : 0.005f)) moved = 1;
    }
    if (t - g_cT0 < g_freq * 3 / 2 || g_cN < 15) return r;
    g_cN = 0;
    if (!moved) { if (++g_cStill >= 4) g_cArmed = 1; } /* put down before the first race: centre again when it is put back on */
    else { g_cStill = 0; if (g_cArmed) { g_cArmed = 0; g_cGo = 1; } }
    return r;
}
static void center_now(void) { /* main loop, between two frames, where the game's scripts call it as well */
    g_cGo = 0; if (!g_hmd || g_cDriven) return;
    logf_("AutoCenter: headset is worn, centring the view");
    (*(void (***)(void *))g_hmd)[7](g_hmd);
}

/* ---------- frame timing (only for the log) ---------- */
static void gaze_update(int64_t time); static void fov_report(void); static void ini_watch(void); static void pn_work(void); static void fov_frame(const void *info, LONG ev); static const void *ring_layers(XrHandle sess, const void *info, LONG ev); static void dlss_apply(void); static volatile LONG g_preNew; /* DLSS model changed: bit per eye */ static int g_menuUp; /* menu frames are being sent */ static int g_hasPl; /* the game sent a stereo picture in the last frame */ static volatile int g_missAll, g_pnMiss; static volatile float g_pnFps; static int g_fov, g_fovOk, g_rState, g_pnState; static GpuTimes g_gt;
typedef struct { int32_t type; void *next; int64_t pdt, period; uint32_t render; } FState; /* XrFrameState */
static float g_ft[2][4096]; static int g_fi, g_nft, g_miss, g_ev, g_mLoop, g_mDraw; static LONG64 g_tWait, g_gp, g_gpOld, g_dp; static LONG64 g_last, g_winT, g_pdt, g_menuSince;
static void auto58(int stereo,LONG ev,LONG64 t);
typedef int (__cdecl *Bridge58)(void*,void*,void*,unsigned,int);
static Bridge58 cb58;
static volatile LONG width58,height58,ready58,good58;
static void *inputs58[2],*outputs58[2];
static LONG tags58[2][2];
static int armed58, fired58;
static int standalone59, switched59, valid59;
static unsigned width59,height59;
static void check59(const void *info) {
    valid59=0;
    if(!info)return;
    const unsigned count=*(const uint32_t*)((const uint8_t*)info+28);
    const uint8_t *const *layers=*(const uint8_t *const *const *)((const uint8_t*)info+32);
    for(unsigned i=0;layers && i<count;++i){
        const uint8_t *l=layers[i];
        if(!l || *(const int*)l!=35 || *(const unsigned*)(l+32)!=2)continue;
        const uint8_t *v=*(const uint8_t*const*)(l+40);
        if(!v || *(const int*)v!=48 || *(const int*)(v+96)!=48)continue;
        unsigned w=*(const unsigned*)(v+80),h=*(const unsigned*)(v+84);
        if(w<4900 || h<3900 || w>6000 || h>5000 || w!=*(const unsigned*)(v+176) || h!=*(const unsigned*)(v+180))continue;
        width59=w;height59=h;valid59=1;return;
    }
}
static void setup58(void);
EXPORT int __cdecl PMR58Connect(Bridge58 cb,unsigned w,unsigned h) {
    if(!cb || !w || !h || !g_dlss || !g_mvec) return 0;
    if(!armed58 || standalone59)return 0;
    setup58();
    width58=(LONG)w; height58=(LONG)h;
    InterlockedExchangePointer((PVOID volatile*)&cb58,(PVOID)cb);
    logf_("PMR58 connected, expected outer %ux%u",w,h);
    return 1;
}
EXPORT int __cdecl PMR58Ready(void){return InterlockedCompareExchange(&ready58,0,0);}
static volatile LONG g_fn;              /* frame number */
static uint32_t g_endTid;               /* thread of the game's main loop */
static struct { float *ft; int n, miss, ev, loop, draw; double sec; } g_rep; static volatile LONG g_repOn; static HANDLE g_evLog;
static float ms_(LONG64 d) { return (float)(d * 1000.0 / g_freq); }
static void pump_report(void);
static void v2_logwork(void);
static DWORD WINAPI log_thread(void *a) {
    (void)a; SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    for (;;) {
        WaitForSingleObject(g_evLog, 250); if (g_fov) pn_work(); ini_watch(); v2_logwork();
        if (g_repOn) {
            float *f = g_rep.ft; int n = g_rep.n; qsort(f, n, sizeof(float), cmpf);
            logf_("fps %.1f | missed refreshes %d (main loop %d, drawing on the CPU %d, GPU or other %d) | frame ms median %.1f p95 %.1f p99 %.1f max %.1f | DLSS evals/frame %.2f",
                  n / g_rep.sec, g_rep.miss, g_rep.loop, g_rep.draw, g_rep.miss - g_rep.loop - g_rep.draw, f[n / 2], f[(int)(n * 0.95)], f[(int)(n * 0.99)], f[n - 1], (double)g_rep.ev / n);
            pump_report(); if (g_fov) fov_report(); g_repOn = 0;
        }
        log_flush();
    }
}
static const void *v2_layers(const void *info); static void v2_plan(int pl, LONG64 t); static void v2_mark(int k); static void v2_push(int k, float ms); static void v2_free(void); static int v2_init(void);
static void v2_pass(void *rc, uint8_t *d, const uint64_t *box); static void v2_rate(void *rc, int r); static void v2_clean(uint32_t e, void *cmd); static void v2_clean_tag(uint32_t e, const uint8_t *res, uint32_t w, uint32_t h); static void v2_depth(uint32_t e, void *cmd); static void v2_depth_tag(const uint8_t *res, uint32_t w, uint32_t h); static void v2_proj(const float *m);
static uint8_t *g_exeBase;
static int v2_active; static LONG64 v2_in; /* 1 = Quad Views V2 laeuft */
EXPORT XrResult xrWaitFrame(XrHandle s, const void *i, void *st) {
    static PFN_wait f; if (!f) f = (PFN_wait)orig("xrWaitFrame");
    if (!f) return -2;
    v2_in = now(); if (v2_active && g_last) v2_push(2, ms_(v2_in - g_last)); g_gpOld = g_gp; g_gp = g_last ? now() - g_last : 0; /* main loop between two frames */
    XrResult r = f(s, i, st); FState *o = st; g_tWait = now(); if (v2_active) v2_push(3, ms_(g_tWait - v2_in));
    if (r >= 0 && o && o->period > 0) {
        LONG64 m = g_pdt ? (o->pdt - g_pdt + o->period / 2) / o->period - 1 : 0;
        if (m > 0 && m < 1000) {
            g_miss += (int)m; g_missAll += (int)m;
            if (g_gp > g_freq * 6 / 1000 || g_gpOld > g_freq * 6 / 1000) g_mLoop += (int)m; else if (g_dp > g_freq * 9 / 1000) g_mDraw += (int)m;
        }
        g_pdt = o->pdt;
    }
    if (r >= 0 && o && (g_fov || v2_active)) gaze_update(o->pdt);
    return r;
}
EXPORT XrResult xrEndFrame(XrHandle s, const void *info) {
    static PFN_end f; if (!f) f = (PFN_end)orig("xrEndFrame");
    if (!f) return -2;
    LONG ev = InterlockedExchange(&g_eye, 0); g_dp = g_tWait ? now() - g_tWait : 0;
    XrResult r;
    { static LONG64 t0; static int c, m0; LONG64 t = now(); c++; if (!t0) { t0 = t; c = 0; m0 = g_missAll; } if (t - t0 >= g_freq) { g_pnFps = (float)(c * (double)g_freq / (t - t0)); g_pnMiss = g_missAll - m0; t0 = t; c = 0; m0 = g_missAll; } }
    int pl = 0; if (info) { /* the menu is only made of quad layers, a projection layer (type 35) with two views means the stereo picture is on, with or without DLSS */
        uint32_t k, c = *(const uint32_t *)((const uint8_t *)info + 0x1C); const uint8_t *const *l = *(const uint8_t *const *const *)((const uint8_t *)info + 0x20);
        for (k = 0; l && k < c; k++) if (l[k] && *(const int *)l[k] == 35 && *(const uint32_t *)(l[k] + 0x20) == 2) pl = 1;
    }
    g_hasPl = pl; g_menuUp = !pl && info && *(const uint32_t *)((const uint8_t *)info + 0x1C) > 0;
    { const void *use = g_fov ? ring_layers(s, info, ev) : info;
      if (v2_active) { v2_push(1, ms_(g_dp)); v2_mark(1); use = v2_layers(info); r = f(s, use); if (r < 0 && use != info) { static LONG n; if (n++ < 5) logf_("V2: headset refused the focus layer (%d)", r); r = f(s, info); } } else
      r = f(s, use);
      if (!v2_active && r < 0 && use != info) { static LONG n; if (n++ < 5) logf_("rings: frame refused (%d), switched off", r); g_rState = g_pnState = -1; r = f(s, info); } }
    if (g_fov) fov_frame(info, ev);
    LONG64 t = now(); g_vrSeen = t; g_ev += ev; g_endTid = GetCurrentThreadId();
    if (ev >= 2 || pl) { if (!g_drive) g_driveT = t; g_drive = 1; g_menuSince = 0; }
    else if (g_drive) { if (!g_menuSince) g_menuSince = t; else if (t - g_menuSince > 5 * g_freq) g_drive = 0; }
    if (!g_evLog) { g_async = 1; g_evLog = CreateEventW(NULL, FALSE, FALSE, NULL); CloseHandle(CreateThread(NULL, 0, log_thread, NULL, 0, NULL)); g_winT = t; }
    else if (g_nft < 4096) g_ft[g_fi][g_nft++] = ms_(t - g_last);
    { static LONG n; if (g_last && t - g_last > g_freq / 2 && n++ < 60) logf_("long frame: %.0f ms%s", ms_(t - g_last), g_drive ? " (driving)" : ""); }
    g_last = t;
    if (t - g_winT >= 10 * g_freq && g_nft > 0 && !g_repOn) {
        g_rep.ft = g_ft[g_fi]; g_rep.n = g_nft; g_rep.miss = g_miss; g_rep.ev = g_ev; g_rep.loop = g_mLoop; g_rep.draw = g_mDraw; g_rep.sec = (double)(t - g_winT) / g_freq;
        g_fi ^= 1; g_nft = g_miss = g_ev = g_mLoop = g_mDraw = 0; g_winT = t; g_repOn = 1; SetEvent(g_evLog);
    }
    InterlockedIncrement(&g_fn);
    if (g_cGo) center_now();
    if(standalone59 && !switched59)check59(info);
    auto58(pl && r>=0,ev,t);
    if (v2_active) v2_plan(pl && r >= 0, t);
    dlss_apply();
    return r;
}

/* ---------- input messages ----------
 * Fast wheels and pedals (1000-2000 reports per second) flood the game's window with raw input messages. Now and then
 * fetching them gets slow, and since the main loop empties the queue in one go, a frame can take 10-30 ms longer.
 * Limit the time per frame; what is left stays in the queue, in order, and is fetched in the next frames. */
static volatile LONG g_pn; /* settings panel is open */
static int g_key = VK_RETURN; static wchar_t g_keyN[16] = L"Enter";
static void key_read(const wchar_t *ini) { /* PanelKey: Enter, F1-F12, Insert, Delete, Home, End, Space, a letter or a digit; always together with Ctrl */
    static const struct { const wchar_t *n; int k; } t[] = { { L"Enter", VK_RETURN }, { L"Insert", VK_INSERT }, { L"Delete", VK_DELETE }, { L"Home", VK_HOME }, { L"End", VK_END }, { L"Space", VK_SPACE } };
    wchar_t v[16]; int i, k = 0; GetPrivateProfileStringW(L"Fix", L"PanelKey", L"Enter", v, 16, ini);
    for (i = 0; i < 6; i++) if (!_wcsicmp(v, t[i].n)) { k = t[i].k; wcscpy(v, t[i].n); }
    if (!k && (v[0] | 32) == L'f' && v[1]) { i = _wtoi(v + 1); if (i >= 1 && i <= 12) { k = VK_F1 + i - 1; v[0] = L'F'; } }
    if (!k && v[0] && !v[1]) { wchar_t c = v[0] >= L'a' && v[0] <= L'z' ? v[0] - 32 : v[0]; if ((c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9')) { k = c; v[0] = c; } }
    if (k) { g_key = k; wcscpy(g_keyN, v); } else logf_("PanelKey: '%ls' is not known, using Enter", v);
}
static int g_pump; static BOOL (WINAPI *o_peek)(LPMSG, HWND, UINT, UINT, UINT);
static volatile LONG g_cut, g_pumpN, g_pumpMaxUs; /* per log line */
/* The game empties the queue several times per frame (once per SDL_PollEvent), so the limit is for all of them together. */
static LONG64 g_pStart, g_pUsed, g_pCutT; static int g_pCnt, g_pBehind, g_pCut; static LONG g_pFrame; /* main thread only */
static void pump_frame_end(void) {
    LONG us = (LONG)(g_pUsed * 1000000 / g_freq); if (us > g_pumpMaxUs) g_pumpMaxUs = us;
    InterlockedExchangeAdd(&g_pumpN, g_pCnt);
    if (g_pCut) { g_pBehind++; InterlockedIncrement(&g_cut); } else g_pBehind = 0;
    g_pUsed = 0; g_pCnt = 0; g_pCut = 0; g_pStart = 0;
}
static BOOL WINAPI h_peek(LPMSG m, HWND w, UINT a, UINT b, UINT f) {
    if (w || !g_drive || !vr_active() || GetCurrentThreadId() != g_endTid) return o_peek(m, w, a, b, f);
    if (g_pFrame != g_fn) { pump_frame_end(); g_pFrame = g_fn; }
    LONG64 t = now();
    if (g_pCut) { if (t - g_pCutT < g_freq / 20) return FALSE; pump_frame_end(); } /* no new frame for 50 ms: go on anyway */
    if (!g_pStart) g_pStart = t;
    /* 1.5 ms per frame; more if the queue does not get empty for half a second */
    if (g_pCnt && g_pUsed + t - g_pStart > g_freq * (g_pBehind > 90 ? 60 : g_pBehind > 45 ? 30 : 15) / 10000) {
        g_pCut = 1; g_pCutT = t; g_pUsed += t - g_pStart; g_pStart = 0; return FALSE;
    }
    BOOL r = o_peek(m, w, a, b, f);
    if (r && g_fov && m && (m->message == WM_KEYDOWN || m->message == WM_SYSKEYDOWN) && (m->wParam == (WPARAM)g_key || (g_pn && m->wParam >= VK_LEFT && m->wParam <= VK_DOWN)) && (GetAsyncKeyState(VK_CONTROL) & 0x8000)) m->message = WM_NULL; /* keys for the settings panel */
    if (r) g_pCnt++; else { g_pUsed += now() - g_pStart; g_pStart = 0; }
    return r;
}
static void pump_report(void) {
    LONG n = InterlockedExchange(&g_pumpN, 0), c = InterlockedExchange(&g_cut, 0), u = InterlockedExchange(&g_pumpMaxUs, 0);
    if (n) logf_("   input messages: %ld, longest %.1f ms per frame, %ld frames left some for the next", n, u / 1000.0, c);
}
static int patch_import(const char *dll, const char *fn, void *hook, void **old) {
    uint8_t *b = (uint8_t *)GetModuleHandleW(NULL); IMAGE_NT_HEADERS64 *nt = (void *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew);
    IMAGE_DATA_DIRECTORY *dd = &nt->OptionalHeader.DataDirectory[1]; IMAGE_IMPORT_DESCRIPTOR *d = (void *)(b + dd->VirtualAddress);
    if (!dd->VirtualAddress) return 0;
    for (; d->Name; d++) {
        if (_stricmp((char *)(b + d->Name), dll) || !d->OriginalFirstThunk) continue;
        IMAGE_THUNK_DATA64 *o = (void *)(b + d->OriginalFirstThunk), *f = (void *)(b + d->FirstThunk);
        for (; o->u1.AddressOfData; o++, f++) {
            if (IMAGE_SNAP_BY_ORDINAL64(o->u1.Ordinal) || strcmp((char *)((IMAGE_IMPORT_BY_NAME *)(b + o->u1.AddressOfData))->Name, fn)) continue;
            DWORD p; *old = (void *)f->u1.Function;
            if (!VirtualProtect(&f->u1.Function, 8, PAGE_READWRITE, &p)) return 0;
            f->u1.Function = (ULONGLONG)hook; VirtualProtect(&f->u1.Function, 8, p, &p); return 1;
        }
    }
    return 0;
}

/* ---------- foveated rendering ----------
 * The engine can bind a shading rate image per render pass (variable rate shading, tier 2), but only fills it by image
 * content, and the feature is off at the highest quality. Bind our own image to the scene passes of each eye instead: full
 * detail where you look, one shading result per 2x2 or 4x4 pixels further out. Edges of objects keep the full resolution.
 * The centre follows the eye tracker if the OpenXR runtime offers XR_EXT_eye_gaze_interaction, otherwise it is straight ahead. */
typedef ID3D12GraphicsCommandList5 CL;
static struct { int tier, tile, extra; } g_cap = { -1, 0, 0 };
static int g_fovOn = 1, g_fovFar = 4; static volatile LONG g_cfg; /* counts changes of the settings while the game is running */
static int g_fovEye = 1, g_fovTest, g_fovDiag; static float g_fovA[4] = { 15, 30, 24, 38 }; /* degrees: eye tracked inner/outer, fixed inner/outer */
static volatile LONG g_lastEv; static volatile LONG g_inW, g_inH; /* DLSS evaluations in the last frame, size of its input */
static CRITICAL_SECTION g_fcs;
static struct { float t[4], q[4]; int ok; } g_view[2]; /* tan of left/right/up/down, orientation; as submitted by the game */
static int g_nPass[3], g_nWrong; /* scene passes per eye and unknown ones, for the log */
/* Which OpenXR view (0 left, 1 right) the game draws first and second. PMR draws the right eye first; do not rely on it, but compare
 * the projection matrix the game gives to DLSS with the angles of the views. -1 = not known yet. */
static volatile LONG g_side[2] = { -1, -1 };
static void side_learn(uint32_t e, const float *m) { /* m: view to clip, m[2] = horizontal shift = (right + left) / (right - left) */
    if (e > 1 || !g_view[0].ok || !g_view[1].ok || !(m[0] > 0.1f)) return;
    float d[2]; int j; for (j = 0; j < 2; j++) { const float *t = g_view[j].t; d[j] = fabsf(m[2] - (t[1] + t[0]) / (t[1] - t[0])) + fabsf(m[0] - 2 / (t[1] - t[0])); }
    j = d[1] < d[0]; if (d[j] > 0.02f || fabsf(d[0] - d[1]) < 0.02f) return; /* not this projection, or both views are the same */
    if (g_side[e] != j) { static LONG n; g_side[e] = j; if (n++ < 20) logf_("Foveated: the game draws the %s eye %s", j ? "right" : "left", e ? "second" : "first"); }
}
static struct { float d[3]; int fixed; } g_ring[2]; /* direction in use, for the coloured rings */
static float g_gazeLag; static int g_gzN, g_gzBad, g_gzLost;
static volatile LONG g_gazeOk; static float g_gaze[3] = { 0, 0, -1 }; static LONG64 g_gazeT;
static CL *(*g_getcl)(void *); static void (*o_rate1)(void *, int); static void (*o_rate3)(void *, int, int, int);
static struct { void *volatile rc; volatile LONG on; } g_act[64];
static volatile LONG *act(void *rc, int add) {
    int i; for (i = 0; i < 64; i++) {
        if (g_act[i].rc == rc) return &g_act[i].on;
        if (!g_act[i].rc) { if (!add) return NULL; void *o = InterlockedCompareExchangePointer((void *volatile *)&g_act[i].rc, rc, NULL); if (!o || o == rc) return &g_act[i].on; }
    }
    return NULL;
}
static void set_rate(void *rc) { /* the engine sets rates per material without combiners, which would switch the image off */
    static const D3D12_SHADING_RATE_COMBINER cb[2] = { D3D12_SHADING_RATE_COMBINER_PASSTHROUGH, D3D12_SHADING_RATE_COMBINER_MAX };
    static const uint8_t map[7] = { 0, 1, 4, 5, 6, 9, 10 };
    int r = *(int *)((uint8_t *)rc + 0x2420); CL *c = g_getcl(rc);
    if (c) ID3D12GraphicsCommandList5_RSSetShadingRate(c, (D3D12_SHADING_RATE)(r >= 0 && r < 7 ? map[r] : 0), cb);
}
static void h_rate1(void *rc, int r) { int o = *(int *)((uint8_t *)rc + 0x2420); o_rate1(rc, r); if (v2_active) { v2_rate(rc, r); return; } if (o != r) { volatile LONG *a = act(rc, 0); if (a && *a) set_rate(rc); } }
static void h_rate3(void *rc, int r, int x, int y) { int o = *(int *)((uint8_t *)rc + 0x2420); o_rate3(rc, r, x, y); if (v2_active) { v2_rate(rc, r); return; } if (o != r) { volatile LONG *a = act(rc, 0); if (a && *a) set_rate(rc); } }
static ID3D12Resource *native(const uint8_t *t) {
    if (!t) return NULL;
    const uint8_t *p = *(const uint8_t *const *)(t + (*(const int *)(t + 0x10) == 4 ? 0xA0 : 0x98)); if (!p) return NULL;
    if (*(const int *)(t + 0x10) == 4) { p = *(const uint8_t *const *)(p + 0x38); return p ? *(ID3D12Resource *const *)(p + 0x38) : NULL; }
    return *(ID3D12Resource *const *)(p + 0x40);
}

/* GPU time from the first scene pass to the end of the right eye. The game records its passes on several threads, so every scene
 * pass gets a time stamp and the earliest one counts. Per frame: 0-3 before/after DLSS of the left and right eye, 4-15 scene passes. */
#define TSN 8
#define TSQ 16
static struct { ID3D12QueryHeap *h; ID3D12Resource *rb; const volatile uint64_t *m; double tick; uint32_t f; int bits, ns, on, bad; LONG fn; struct { int pend, on, ns; LONG fn; } s[TSN]; } T;
static float g_gpu[2][1024], g_gpuD[1024]; static volatile LONG g_ngpu[2], g_ngpuD; static ID3D12CommandQueue *g_queue;
static LONG64 g_phaseT; static volatile LONG g_phase = 1;
static ID3D12Resource *buffer(ID3D12Device *dv, UINT64 n, D3D12_HEAP_TYPE ty, D3D12_RESOURCE_STATES st) {
    D3D12_HEAP_PROPERTIES hp = { .Type = ty, .CreationNodeMask = 1, .VisibleNodeMask = 1 }; ID3D12Resource *r = NULL;
    D3D12_RESOURCE_DESC d = { .Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = n, .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1, .SampleDesc = { 1, 0 }, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR };
    return SUCCEEDED(ID3D12Device_CreateCommittedResource(dv, &hp, D3D12_HEAP_FLAG_NONE, &d, st, NULL, &IID_ID3D12Resource, (void **)&r)) ? r : NULL;
}
static ID3D12Device *device(CL *c) { static ID3D12Device *d; if (!d) ID3D12GraphicsCommandList5_GetDevice(c, &IID_ID3D12Device, (void **)&d); return d; }
static void ts_mark(CL *c, int i) { /* i: 0-3 as above, 4 = a scene pass */
    if (T.bad || !c || ID3D12GraphicsCommandList5_GetType(c) != D3D12_COMMAND_LIST_TYPE_DIRECT) return;
    if (!T.h) {
        ID3D12Device *dv = device(c); D3D12_QUERY_HEAP_DESC q = { D3D12_QUERY_HEAP_TYPE_TIMESTAMP, TSQ * TSN, 0 }; void *m = NULL; UINT64 fq = 0;
        if (!dv || !g_queue || FAILED(ID3D12CommandQueue_GetTimestampFrequency(g_queue, &fq)) || !fq || !(T.rb = buffer(dv, 8 * TSQ * TSN, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST))
            || FAILED(ID3D12Resource_Map(T.rb, 0, NULL, &m)) || FAILED(ID3D12Device_CreateQueryHeap(dv, &q, &IID_ID3D12QueryHeap, (void **)&T.h))) { T.bad = 1; logf_("GPU timer not available"); return; }
        T.m = m; T.tick = 1000.0 / fq;
    }
    uint32_t s = T.f % TSN;
    if (i == 4) {
        if (T.fn != g_fn) { /* first pass of a new frame: fetch old results */
            int k, j; for (k = 0; k < TSN; k++) if (T.s[k].pend && g_fn - T.s[k].fn >= 5) {
                T.s[k].pend = 0; const volatile uint64_t *m = T.m + TSQ * k; uint64_t a = m[4], b = m[3]; for (j = 1; j < T.s[k].ns; j++) if (m[4 + j] < a) a = m[4 + j];
                float ms = b > a ? (float)((b - a) * T.tick) : 0, dl = (float)((double)(m[1] - m[0] + m[3] - m[2]) * T.tick);
                int o = T.s[k].on; if (o >= 0 && ms > 0.2f && ms < 100) {
                    if (g_ngpu[o] < 1024) { g_gpu[o][g_ngpu[o]] = ms; InterlockedIncrement(&g_ngpu[o]); }
                    if (g_ngpuD < 1024) { g_gpuD[g_ngpuD] = dl; InterlockedIncrement(&g_ngpuD); } }
            }
            T.fn = g_fn; T.ns = 0; T.bits = T.s[s].pend ? -1 : 0; T.on = now() - g_phaseT < g_freq / 2 ? -1 : g_phase && g_fovOn; /* not right after switching */
        }
        if (T.bits || T.ns >= TSQ - 4) return;
        ID3D12GraphicsCommandList5_EndQuery(c, T.h, D3D12_QUERY_TYPE_TIMESTAMP, TSQ * s + 4 + T.ns++); return;
    }
    if (T.fn != g_fn || !T.ns || T.bits != (1 << i) - 1) return;
    ID3D12GraphicsCommandList5_EndQuery(c, T.h, D3D12_QUERY_TYPE_TIMESTAMP, TSQ * s + i); T.bits |= 1 << i;
    if (i == 3) {
        ID3D12GraphicsCommandList5_ResolveQueryData(c, T.h, D3D12_QUERY_TYPE_TIMESTAMP, TSQ * s, 4 + T.ns, T.rb, 8 * TSQ * s);
        T.s[s].on = T.on; T.s[s].ns = T.ns; T.s[s].fn = g_fn; T.s[s].pend = 1; T.f++;
    }
}
static void fov_report(void) {
    float md[2] = { 0, 0 }; int n[2], i;
    for (i = 0; i < 2; i++) { n[i] = g_ngpu[i]; if (n[i] > 0) { qsort(g_gpu[i], n[i], sizeof(float), cmpf); md[i] = g_gpu[i][n[i] / 2]; } g_ngpu[i] = 0; }
    if (n[0] + n[1] == 0) return;
    if (n[1] > 60) { g_gt.msOn = md[1]; g_gt.tOn = GetTickCount(); }
    if (n[0] > 60) { g_gt.msOff = md[0]; g_gt.tOff = GetTickCount(); }
    if (g_ngpuD > 0) { int k = g_ngpuD; qsort(g_gpuD, k, sizeof(float), cmpf); logf_("   GPU time of DLSS for both eyes: %.2f ms", g_gpuD[k / 2]); g_ngpuD = 0; }
    if (n[0] && n[1]) logf_("   GPU time for both eyes: foveated %.2f ms (%d frames), normal %.2f ms (%d frames), saved %.0f %%", md[1], n[1], md[0], n[0], 100 * (1 - md[1] / md[0]));
    else logf_("   GPU time for both eyes: %s %.2f ms (%d frames)", n[1] ? "foveated" : "normal", md[n[1] ? 1 : 0], n[0] + n[1]);
    logf_("   scene passes first eye %d, second eye %d, unknown %d, wrong guesses %d", g_nPass[0], g_nPass[1], g_nPass[2], g_nWrong); g_nPass[0] = g_nPass[1] = g_nPass[2] = g_nWrong = 0;
    if (g_gzN) logf_("   eye tracker: %d frames, %d without valid gaze, lost for more than 0.5 s %d times, age of the gaze at display time %.0f ms", g_gzN, g_gzBad, g_gzLost, g_gazeLag);
    g_gzN = g_gzBad = g_gzLost = 0;
    logf_("   eye tracking: %s, looking at %.0f deg right, %.0f deg up", g_gazeOk ? "active" : "not active", 57.29578 * atan2(g_gaze[0], -g_gaze[2]), 57.29578 * atan2(g_gaze[1], -g_gaze[2]));
}

/* the shading rate image */
#define RING 6
static struct { ID3D12Resource *tex, *up; uint8_t *map, *ram; int w, h, tw, th, pitch, ring, ok; LONG fn, cfg; float c[16]; } g_img[3]; /* left, right, both (for passes whose eye is not known) */
/* The image is updated with a command list of its own, which is submitted at once. The game records passes in parallel, so a copy inside one
 * of its lists could run after other passes that need it. */
static struct { ID3D12CommandAllocator *a[RING]; UINT64 v[RING]; ID3D12GraphicsCommandList *l; } g_up[3]; static ID3D12Fence *g_upF; static UINT64 g_upV;
static void rot_inv(const float *q, const float *v, float *o) { /* rotate v by the inverse of q */
    float x = -q[0], y = -q[1], z = -q[2], w = q[3], a = 2 * (y * v[2] - z * v[1]), b = 2 * (z * v[0] - x * v[2]), c = 2 * (x * v[1] - y * v[0]);
    o[0] = v[0] + w * a + y * c - z * b; o[1] = v[1] + w * b + z * a - x * c; o[2] = v[2] + w * c + x * b - y * a;
}
static void fov_dir(int e, float *d) { /* viewing direction in the space of this eye */
    float g[3] = { 0, 0, -1 }, h[4], r[4], n = 0; const float *a = g_view[0].q, *b = g_view[1].q; int i;
    if (g_gazeOk && g_fovEye) memcpy(g, g_gaze, sizeof g);
    float s = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3] < 0 ? -1 : 1; const float *q = g_view[e].q;
    for (i = 0; i < 4; i++) { h[i] = a[i] + s * b[i]; n += h[i] * h[i]; }
    n = 1 / sqrtf(n > 1e-6f ? n : 1); for (i = 0; i < 4; i++) h[i] *= n;
    /* r = inverse(head) * eye */
    r[0] = h[3] * q[0] - h[0] * q[3] - h[1] * q[2] + h[2] * q[1]; r[1] = h[3] * q[1] + h[0] * q[2] - h[1] * q[3] - h[2] * q[0];
    r[2] = h[3] * q[2] - h[0] * q[1] + h[1] * q[0] - h[2] * q[3]; r[3] = h[3] * q[3] + h[0] * q[0] + h[1] * q[1] + h[2] * q[2];
    rot_inv(r, g, d);
}
static ID3D12Resource *fov_image(CL *c, int e, int w, int h) {
    ID3D12Device *dv = device(c); if (!dv) return NULL;
    if (g_cap.tier < 0) {
        D3D12_FEATURE_DATA_D3D12_OPTIONS6 o = { 0 }; g_cap.tier = 0;
        if (SUCCEEDED(ID3D12Device_CheckFeatureSupport(dv, D3D12_FEATURE_D3D12_OPTIONS6, &o, sizeof o))) { g_cap.tier = o.VariableShadingRateTier; g_cap.tile = o.ShadingRateImageTileSize; g_cap.extra = o.AdditionalShadingRatesSupported; }
        logf_("Foveated: shading rate tier %d, tile %d, 4x4 %s", g_cap.tier, g_cap.tile, g_cap.extra ? "yes" : "no");
    }
    if (g_cap.tier < 2 || g_cap.tile < 1) return NULL;
    if (g_img[e].w != w || g_img[e].h != h) { /* old textures may still be in use by the GPU, so they are kept; this only happens on a change of resolution */
        int tw = (w + g_cap.tile - 1) / g_cap.tile, th = (h + g_cap.tile - 1) / g_cap.tile; void *m = NULL;
        D3D12_HEAP_PROPERTIES hp = { .Type = D3D12_HEAP_TYPE_DEFAULT, .CreationNodeMask = 1, .VisibleNodeMask = 1 };
        D3D12_RESOURCE_DESC d = { .Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = tw, .Height = th, .DepthOrArraySize = 1, .MipLevels = 1, .Format = DXGI_FORMAT_R8_UINT, .SampleDesc = { 1, 0 } };
        free(g_img[e].ram); memset(&g_img[e], 0, sizeof g_img[e]); g_img[e].w = w; g_img[e].h = h; g_img[e].tw = tw; g_img[e].th = th; g_img[e].pitch = (tw + 255) & ~255; g_img[e].fn = -1;
        HRESULT r = ID3D12Device_CreateCommittedResource(dv, &hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_SHADING_RATE_SOURCE, NULL, &IID_ID3D12Resource, (void **)&g_img[e].tex);
        g_img[e].up = buffer(dv, (UINT64)g_img[e].pitch * th * RING, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
        g_img[e].ok = SUCCEEDED(r) && g_img[e].up && SUCCEEDED(ID3D12Resource_Map(g_img[e].up, 0, NULL, &m)); g_img[e].map = m; g_img[e].ram = calloc(g_img[e].pitch, th); if (!g_img[e].ram) g_img[e].ok = 0;
        int v = e < 2 ? g_side[e] : 0; logf_("Foveated: %s eye, %dx%d, image %dx%d %s, view left %.1f right %.1f up %.1f down %.1f deg", e == 2 ? "any" : v ? "right" : "left", w, h, tw, th, g_img[e].ok ? "ok" : "FAILED",
              57.29578 * atan(g_view[v].t[0]), 57.29578 * atan(g_view[v].t[1]), 57.29578 * atan(g_view[v].t[2]), 57.29578 * atan(g_view[v].t[3]));
    }
    if (!g_img[e].ok) return NULL;
    if (g_img[e].fn == g_fn) return g_img[e].tex;
    g_img[e].fn = g_fn;
    float k[16] = { 0 }; int g = g_gazeOk && g_fovEye ? 0 : 2, i, j, same = 1, n = e == 2 ? 2 : 1;
    for (j = 0; j < n; j++) { int q = e == 2 ? j : g_side[e]; fov_dir(q, k + 8 * j); k[8 * j + 3] = g_fovA[g]; memcpy(k + 8 * j + 4, g_view[q].t, 16); if (e < 2) { memcpy(g_ring[q].d, k, 12); g_ring[q].fixed = g != 0; } }
    LONG cfg = g_cfg; if (cfg != g_img[e].cfg) same = 0;
    for (i = 0; i < 16; i++) if (fabsf(k[i] - g_img[e].c[i]) > 0.004f) same = 0;
    if (same) return g_img[e].tex;
    int sl = g_img[e].ring % RING; ID3D12GraphicsCommandList *ul;
    if (!g_queue || (!g_upF && FAILED(ID3D12Device_CreateFence(dv, 0, 0, &IID_ID3D12Fence, (void **)&g_upF)))) return NULL;
    if (g_up[e].v[sl] && ID3D12Fence_GetCompletedValue(g_upF) < g_up[e].v[sl]) return g_img[e].tex; /* GPU is far behind: keep the old picture */
    if (!g_up[e].a[sl]) { if (FAILED(ID3D12Device_CreateCommandAllocator(dv, D3D12_COMMAND_LIST_TYPE_DIRECT, &IID_ID3D12CommandAllocator, (void **)&g_up[e].a[sl]))) return NULL; }
    else ID3D12CommandAllocator_Reset(g_up[e].a[sl]);
    if (!g_up[e].l) { if (FAILED(ID3D12Device_CreateCommandList(dv, 0, D3D12_COMMAND_LIST_TYPE_DIRECT, g_up[e].a[sl], NULL, &IID_ID3D12GraphicsCommandList, (void **)&g_up[e].l))) return NULL; }
    else if (FAILED(ID3D12GraphicsCommandList_Reset(g_up[e].l, g_up[e].a[sl], NULL))) return g_img[e].tex;
    ul = g_up[e].l; g_img[e].ring++; g_img[e].cfg = cfg; memcpy(g_img[e].c, k, sizeof k);
    UINT64 off = (UINT64)g_img[e].pitch * g_img[e].th * sl;
    for (j = 0; j < n; j++) zones_fill(g_img[e].ram, g_img[e].pitch, g_img[e].tw, g_img[e].th, w, h, g_cap.tile, k + 8 * j + 4, k + 8 * j, g_fovA[g], g_fovA[g + 1], g_cap.extra && g_fovFar >= 4 ? 10 : 5, j);
    memcpy(g_img[e].map + off, g_img[e].ram, (size_t)g_img[e].pitch * g_img[e].th); /* reading back from upload memory, as the picture for both eyes needs it, takes 10 ms and more */
    D3D12_RESOURCE_BARRIER b = { .Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION, .Transition = { g_img[e].tex, 0, D3D12_RESOURCE_STATE_SHADING_RATE_SOURCE, D3D12_RESOURCE_STATE_COPY_DEST } };
    D3D12_TEXTURE_COPY_LOCATION dst = { .pResource = g_img[e].tex, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX }, src = { .pResource = g_img[e].up, .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT };
    src.PlacedFootprint.Offset = off; src.PlacedFootprint.Footprint = (D3D12_SUBRESOURCE_FOOTPRINT){ DXGI_FORMAT_R8_UINT, g_img[e].tw, g_img[e].th, 1, g_img[e].pitch };
    ID3D12GraphicsCommandList_ResourceBarrier(ul, 1, &b);
    ID3D12GraphicsCommandList_CopyTextureRegion(ul, &dst, 0, 0, 0, &src, NULL);
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST; b.Transition.StateAfter = D3D12_RESOURCE_STATE_SHADING_RATE_SOURCE;
    ID3D12GraphicsCommandList_ResourceBarrier(ul, 1, &b);
    if (SUCCEEDED(ID3D12GraphicsCommandList_Close(ul))) { ID3D12CommandList *x = (ID3D12CommandList *)ul; ID3D12CommandQueue_ExecuteCommandLists(g_queue, 1, &x); g_up[e].v[sl] = ++g_upV; ID3D12CommandQueue_Signal(g_queue, g_upF, g_upV); }
    return g_img[e].tex;
}
/* Most passes of both eyes are recorded in parallel, before DLSS runs for the left eye. Only the last pass of each eye is certain: it is
 * recorded by the thread that then calls DLSS for this eye. Remember which depth targets belong to which eye; the game uses several in turn. */
static struct { ID3D12Resource *z; int eye, n; LONG fn; } g_dep[16]; static __declspec(thread) ID3D12Resource *t_z;
static void eye_learn(ID3D12Resource *z, int e) {
    int i, o = 0; if (!z) return;
    for (i = 0; i < 16; i++) { if (g_dep[i].z == z) break; if (g_dep[i].fn < g_dep[o].fn) o = i; }
    if (i == 16) { i = o; g_dep[i].z = z; g_dep[i].eye = e; g_dep[i].n = 0; }
    else if (g_dep[i].fn == g_fn && g_dep[i].eye == e) return;
    if (g_dep[i].eye == e) g_dep[i].n++; else { if (g_dep[i].n >= 2) g_nWrong++; g_dep[i].eye = e; g_dep[i].n = 1; }
    g_dep[i].fn = g_fn;
}
static int eye_of(ID3D12Resource *z) { /* 0, 1 or 2 = not known (yet) */
    int i; for (i = 0; z && i < 16; i++) if (g_dep[i].z == z) return g_dep[i].n >= 2 && g_fn - g_dep[i].fn < 90 ? g_dep[i].eye : 2;
    return 2;
}
static int tdesc(const uint8_t *t, char *o, int n) {
    ID3D12Resource *r = native(t); uint64_t d[8] = { 0 }; if (!r) return snprintf(o, n, " (none)");
    ((void *(*)(void *, void *))((void **)*(void **)r)[10])(r, d);
    return snprintf(o, n, " %llux%u f%u @%04x", (unsigned long long)d[2], (uint32_t)d[3], ((uint32_t *)d)[8], (unsigned)((uintptr_t)r >> 8) & 0xffff);
}
/* Called by the engine right before it begins a render pass, instead of its own binding of the shading rate image.
 * Pass description: +0 number of colour targets, +8 colour targets (stride 30h), +C8h depth target, +100h shading rate image. box: x, y, w, h. */
static void fov_begin(void *rc, uint8_t *d, const uint64_t *box) {
    CL *c = g_getcl(rc); if (v2_active) v2_pass(rc, d, box); if (!c) return; if (v2_active) { ID3D12GraphicsCommandList5_RSSetShadingRateImage(c, native(*(uint8_t **)(d + 0x100))); return; }
    ID3D12Resource *img = native(*(uint8_t **)(d + 0x100)); volatile LONG *a = act(rc, 1); int on = 0;
    uint32_t nrt = *(uint32_t *)d, w = (uint32_t)box[2], h = (uint32_t)box[3]; LONG ev = g_eye;
    int stereo = vr_active() && g_lastEv >= 2, scene = stereo && nrt > 0 && nrt <= 4 && *(void **)(d + 0xC8) && !(uint32_t)box[0] && !(uint32_t)box[1] && (LONG)w == g_inW && (LONG)h == g_inH && ev < 2;
    if (stereo && g_fovDiag > 0) { /* list the render passes of a whole frame, twice */
        static LONG from = 0, cnt; LONG f = g_fn;
        if (!from) from = f + 200;
        if (f == from || f == from + 1500) {
            char b[600]; int o = 0; uint32_t i; LONG k = InterlockedIncrement(&cnt);
            if (k < 500) {
                for (i = 0; i < nrt && i < 4 && o < 400; i++) o += tdesc(*(uint8_t **)(d + 8 + 0x30 * i), b + o, sizeof b - o);
                b[o] = 0; char z[80] = " -"; if (*(void **)(d + 0xC8)) tdesc(*(uint8_t **)(d + 0xC8), z, sizeof z);
                logf_("pass %ld eye %ld thread %lu list %04x %ux%u+%u+%u colour%s depth%s%s%s", f - from, ev, GetCurrentThreadId(), (unsigned)((uintptr_t)rc >> 4) & 0xffff, w, h, (uint32_t)box[0], (uint32_t)box[1], b, z, img ? " VRS" : "", scene ? " *" : "");
            }
        }
    }
    if (scene) {
        EnterCriticalSection(&g_fcs);
        ID3D12Resource *z = native(*(uint8_t **)(d + 0xC8)); if (ev == 1) eye_learn(z, 1); t_z = z;
        int e = ev == 1 ? 1 : eye_of(z); if (e < 2 && g_side[e] < 0) e = 2; g_nPass[e]++;
        if (ev == 0 && (g_fovOn || g_pn)) ts_mark(c, 4);
        if (!cb58 && g_phase && g_fovOn && g_view[0].ok) { ID3D12Resource *m = fov_image(c, e, (int)w, (int)h); if (m) { img = m; on = 1; } }
        LeaveCriticalSection(&g_fcs);
    }
    ID3D12GraphicsCommandList5_RSSetShadingRateImage(c, (ID3D12Resource *)img);
    if (a) { LONG was = InterlockedExchange(a, on); if (on) set_rate(rc); else if (was) {
        static const uint8_t map[7] = { 0, 1, 4, 5, 6, 9, 10 }; int r = *(int *)((uint8_t *)rc + 0x2420); ID3D12GraphicsCommandList5_RSSetShadingRate(c, (D3D12_SHADING_RATE)(r >= 0 && r < 7 ? map[r] : 0), NULL); } }
}
/* End of a frame: remember the projection of both eyes. XrFrameEndInfo: 1Ch count, 20h layers. Projection layer (type 35): 20h count, 28h views;
 * each view (60h): 10h orientation, 2Ch angles left, right, up, down */
static void fov_frame(const void *info, LONG ev) {
    const uint8_t *i = info; uint32_t n, k; int e; if (!i) return;
    const uint8_t *const *l = *(const uint8_t *const *const *)(i + 0x20); n = *(const uint32_t *)(i + 0x1C);
    for (k = 0; l && k < n && k < 16; k++) {
        if (!l[k] || *(const int *)l[k] != 35 || *(const uint32_t *)(l[k] + 0x20) != 2) continue;
        const uint8_t *v = *(const uint8_t *const *)(l[k] + 0x28);
        for (e = 0; v && e < 2; e++, v += 0x60) { const float *a = (const float *)(v + 0x2C); int j; for (j = 0; j < 4; j++) g_view[e].t[j] = tanf(a[j]); memcpy(g_view[e].q, v + 0x10, 16); g_view[e].ok = a[1] > a[0] && a[2] > a[3]; }
        break;
    }
    g_lastEv = ev;
    if (!g_fovTest) g_phase = 1;
    else { LONG64 t = now(); if (!g_phaseT) g_phaseT = t; if (t - g_phaseT > (LONG64)g_fovTest * g_freq) { g_phaseT = t; g_phase ^= 1; } }
}
static int patch_fov(void) {
    static const uint8_t a[] = { 0x45,0x8B,0xF0,0x48,0x8B,0xF2,0x48,0x8B,0x01,0xFF,0x50,0x30,0x80,0xB8,0xE1,0,0,0,0,0x74,0x6A,0x48,0x83,0xBE,0,1,0,0,0,0x48,0x8B,0xCF,0x74,0x49,0xE8 };
    static const uint8_t r1[] = { 0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xEC,0x20,0x8B,0xF2,0x48,0x8B,0xF9,0x3B,0x91,0x20,0x24,0,0 };
    static const uint8_t r3[] = { 0x48,0x89,0x6C,0x24,0x18,0x56,0x57,0x41,0x56,0x48,0x83,0xEC,0x20,0x41,0x8B,0xE9,0x45,0x8B,0xF0,0x8B,0xF2,0x48,0x8B,0xF9,0x3B,0x91,0x20,0x24,0,0 };
    uint8_t *b = g_exeBase ? g_exeBase : (uint8_t *)GetModuleHandleW(NULL), *hit = NULL; int n = 0, i; int32_t rel; DWORD old;
    IMAGE_NT_HEADERS64 *nt = (void *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew); IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION(nt), *t = NULL;
    for (i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        if (!(s[i].Characteristics & IMAGE_SCN_MEM_EXECUTE) || s[i].Misc.VirtualSize < 256) continue;
        uint8_t *p = b + s[i].VirtualAddress, *e = p + s[i].Misc.VirtualSize - 200;
        for (; p < e && (p = memchr(p, a[0], e - p)); p++) if (!memcmp(p, a, sizeof a)) { hit = p; t = &s[i]; n++; }
    }
    if (n != 1) return -n - 1;
    memcpy(&rel, hit + sizeof a, 4); uint8_t *lo = b + t->VirtualAddress, *hi = lo + t->Misc.VirtualSize, *gc = hit + sizeof a + 4 + rel, *fn = hit - 0x1F;
    if (gc < lo || gc + 32 > hi || (gc[0] != 0x40 && gc[0] != 0x53)) return 0;
    /* the virtual function table that holds this function, for the two functions that set a rate */
    void **vt = NULL; n = 0;
    for (i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        if (memcmp(s[i].Name, ".rdata", 6)) continue;
        void **p = (void **)(b + s[i].VirtualAddress), **e = p + s[i].Misc.VirtualSize / 8 - 32;
        for (; p < e; p++) if (*p == (void *)fn) { vt = p; n++; }
    }
    if (n != 1 || (uint8_t *)vt[20] < lo || (uint8_t *)vt[20] + 64 > hi || (uint8_t *)vt[21] < lo || (uint8_t *)vt[21] + 64 > hi || memcmp(vt[20], r3, sizeof r3) || memcmp(vt[21], r1, sizeof r1)) return 0;
    uint8_t c[28] = { 0x48,0x8B,0xCF, 0x48,0x8B,0xD6, 0x4C,0x8D,0x84,0x24,0x90,0,0,0, 0x48,0xB8, 0,0,0,0,0,0,0,0, 0xFF,0xD0, 0xEB,0x4E }; void *q = (void *)fov_begin; memcpy(c + 16, &q, 8);
    g_getcl = (CL * (*)(void *))gc; o_rate3 = (void (*)(void *, int, int, int))vt[20]; o_rate1 = (void (*)(void *, int))vt[21];
    if (!VirtualProtect(vt + 20, 16, PAGE_READWRITE, &old)) return 0;
    vt[20] = (void *)h_rate3; vt[21] = (void *)h_rate1; VirtualProtect(vt + 20, 16, old, &old);
    if (!VirtualProtect(hit + 0x15, sizeof c, PAGE_EXECUTE_READWRITE, &old)) return 0;
    memcpy(hit + 0x15, c, sizeof c); VirtualProtect(hit + 0x15, sizeof c, old, &old); FlushInstructionCache(GetCurrentProcess(), hit, 64);
    return 1;
}

/* ---------- eye tracker (OpenXR extension XR_EXT_eye_gaze_interaction) ---------- */
static int v2maskExt; static XrHandle g_inst, g_sess, g_gSet, g_gAct, g_gSpace, g_gView; static int g_gExt, g_gReady;
#define XF(T, n, ...) typedef XrResult (*P_##n) T; static P_##n p_##n; if (!p_##n) p_##n = (P_##n)orig(#n)
typedef struct { int32_t type; void *next; } XrHead;
static void gaze_setup(XrHandle sess, uint64_t sys) {
    XF((XrHandle, uint64_t, void *), xrGetSystemProperties); XF((XrHandle, const char *, uint64_t *), xrStringToPath);
    XF((XrHandle, const void *, XrHandle *), xrCreateActionSet); XF((XrHandle, const void *, XrHandle *), xrCreateAction);
    XF((XrHandle, const void *), xrSuggestInteractionProfileBindings); XF((XrHandle, const void *, XrHandle *), xrCreateActionSpace);
    XF((XrHandle, const void *), xrAttachSessionActionSets); XF((XrHandle, const void *, XrHandle *), xrCreateReferenceSpace);
    g_gReady = 0; if (!g_gExt || !p_xrGetSystemProperties || !p_xrStringToPath || !p_xrCreateActionSet || !p_xrCreateAction || !p_xrSuggestInteractionProfileBindings || !p_xrCreateActionSpace || !p_xrAttachSessionActionSets || !p_xrCreateReferenceSpace) return;
    struct { XrHead h; uint32_t ok; } eg = { { 1000030000, NULL }, 0 }; uint64_t sp[80] = { 0 }; ((XrHead *)sp)->type = 5; ((XrHead *)sp)->next = &eg;
    XrResult r = p_xrGetSystemProperties(g_inst, sys, sp);
    if (r < 0 || !eg.ok) { logf_("eye tracking: not offered by the headset (%d, %u)", r, eg.ok); return; }
    if (!g_gSet) {
        struct { XrHead h; char name[64], loc[128]; uint32_t prio; } as = { { 28, NULL }, "pmr_vr_fix_gaze", "PMR VR Fix eye tracking", 0 };
        struct { XrHead h; char name[64]; int32_t type; uint32_t n; const uint64_t *p; char loc[128]; } ac = { { 29, NULL }, "gaze", 4, 0, NULL, "Gaze" };
        struct { XrHandle a; uint64_t p; } bd; struct { XrHead h; uint64_t prof; uint32_t n; const void *b; } sb = { { 51, NULL }, 0, 1, &bd };
        if ((r = p_xrCreateActionSet(g_inst, &as, &g_gSet)) < 0 || (r = p_xrCreateAction(g_gSet, &ac, &g_gAct)) < 0) { logf_("eye tracking: action failed (%d)", r); g_gSet = 0; return; }
        bd.a = g_gAct; if ((r = p_xrStringToPath(g_inst, "/user/eyes_ext/input/gaze_ext/pose", &bd.p)) < 0 || (r = p_xrStringToPath(g_inst, "/interaction_profiles/ext/eye_gaze_interaction", &sb.prof)) < 0
            || (r = p_xrSuggestInteractionProfileBindings(g_inst, &sb)) < 0) { logf_("eye tracking: binding failed (%d)", r); return; }
    }
    struct { XrHead h; XrHandle a; uint64_t sub; float pose[7]; } cs = { { 38, NULL }, g_gAct, 0, { 0, 0, 0, 1, 0, 0, 0 } }; struct { XrHead h; int32_t type; float pose[7]; } rs = { { 37, NULL }, 1, { 0, 0, 0, 1, 0, 0, 0 } };
    struct { XrHead h; uint32_t n; const XrHandle *s; } at = { { 60, NULL }, 1, &g_gSet };
    if ((r = p_xrCreateActionSpace(sess, &cs, &g_gSpace)) < 0 || (r = p_xrCreateReferenceSpace(sess, &rs, &g_gView)) < 0 || (r = p_xrAttachSessionActionSets(sess, &at)) < 0) { logf_("eye tracking: setup failed (%d)", r); return; }
    g_sess = sess; g_gReady = 1; logf_("eye tracking: ready");
}
static void gaze_update(int64_t time) { /* right after xrWaitFrame, before the game draws the frame */
    XF((XrHandle, const void *), xrSyncActions); XF((XrHandle, XrHandle, int64_t, void *), xrLocateSpace);
    if (!g_gReady || !p_xrSyncActions || !p_xrLocateSpace) return;
    struct { XrHandle s; uint64_t p; } aa = { g_gSet, 0 }; struct { XrHead h; uint32_t n; const void *a; } si = { { 61, NULL }, 1, &aa };
    struct { XrHead h; uint64_t flags; float q[4], p[3]; } l = { { 42, NULL }, 0, { 0, 0, 0, 1 }, { 0 } }; struct { XrHead h; int64_t t; } gt = { { 1000030001, NULL }, 0 }; l.h.next = &gt;
    XrResult r = p_xrSyncActions(g_sess, &si), z = r == 0 ? p_xrLocateSpace(g_gSpace, g_gView, time, &l) : -1; LONG64 t = now();
    static int last = 99; int st = r != 0 ? 1 : z < 0 ? 2 : !(l.flags & 1) ? 3 : 0; static LONG n;
    if (st != last && n < 40) { n++; last = st; logf_("eye tracking: %s (%d %d flags %llu)", st == 0 ? "receiving gaze" : st == 1 ? "no input focus" : st == 2 ? "error" : "no valid gaze", r, z, (unsigned long long)l.flags); }
    if (st == 0) {
        const float *q = l.q; float d[3] = { -2 * (q[0] * q[2] + q[3] * q[1]), -2 * (q[1] * q[2] - q[3] * q[0]), -1 + 2 * (q[0] * q[0] + q[1] * q[1]) };
        if (gt.t) g_gazeLag += ((float)((time - gt.t) * 1e-6) - g_gazeLag) * 0.05f;
        if (d[2] < -0.3f) { g_gzN++; memcpy(g_gaze, d, sizeof g_gaze); g_gazeT = t; g_gazeOk = 1; return; }
    }
    g_gzN++; g_gzBad++;
    if (g_gazeOk && t - g_gazeT > g_freq / 2) { g_gzLost++; g_gazeOk = 0; g_gaze[0] = g_gaze[1] = 0; g_gaze[2] = -1; } /* a blink keeps the last position */
}
/* ---------- coloured rings around the zones (only a test aid) ----------
 * One quad layer per eye in front of it, facing the direction in use: inner ring = limit of full detail, outer ring = limit of half detail.
 * Green/red with eye tracking, both blue while there is no valid gaze and the fixed zone in the middle is used. The picture is drawn once. */
static int g_rings; static XrHandle g_rsc, g_rscSess; /* 0 not created, 1 ready, -1 failed */
#define RS 1024
typedef struct { XrHead h; uint64_t flags; XrHandle space; int32_t eye; int32_t pad; XrHandle sc; int32_t off[2], ext[2]; uint32_t arr, pad2; float q[4], p[3], size[2]; } XrQuad;
static float ring_a(float r, float at, float w) { float d = fabsf(r - at) - w; return d < 0 ? 1 : d < 1 ? 1 - d : 0; }
static void ring_draw(uint8_t *m, int pitch) { /* green with centre, red, blue with centre, blue */
    static const uint8_t c[4][3] = { { 0, 255, 60 }, { 255, 40, 30 }, { 60, 140, 255 }, { 60, 140, 255 } }; int x, y, v;
    for (v = 0; v < 4; v++) for (y = 0; y < RS; y++) for (x = 0; x < RS; x++) {
        float r = hypotf(x + 0.5f - RS / 2, y + 0.5f - RS / 2), a = ring_a(r, RS / 2 / 1.05f, v & 1 ? 1.6f : 2.6f); uint8_t *p = m + (size_t)y * pitch + 4 * (x + v * RS); if (!(v & 1) && r < 6) a = 1;
        p[0] = (uint8_t)(c[v][0] * a); p[1] = (uint8_t)(c[v][1] * a); p[2] = (uint8_t)(c[v][2] * a); p[3] = (uint8_t)(255 * a);
    }
}
static int ring_create(XrHandle sess) {
    XF((XrHandle, const void *, XrHandle *), xrCreateSwapchain); XF((XrHandle, uint32_t, uint32_t *, void *), xrEnumerateSwapchainImages); XF((XrHandle, const void *, uint32_t *), xrAcquireSwapchainImage);
    XF((XrHandle, const void *), xrWaitSwapchainImage); XF((XrHandle, const void *), xrReleaseSwapchainImage);
    if (!p_xrCreateSwapchain || !p_xrEnumerateSwapchainImages || !p_xrAcquireSwapchainImage || !p_xrWaitSwapchainImage || !p_xrReleaseSwapchainImage || !g_queue) return -1;
    struct { XrHead h; uint64_t create, usage; int64_t fmt; uint32_t smp, w, hh, faces, arr, mips; } ci = { { 9, NULL }, 0, 1 | 0x10, 29, 1, 4 * RS, RS, 1, 1, 1 };
    XrResult r = p_xrCreateSwapchain(sess, &ci, &g_rsc); if (r < 0) { logf_("rings: swapchain failed (%d)", r); return -1; }
    struct { XrHead h; ID3D12Resource *t; } im[16] = { 0 }; uint32_t n = 0, i, ix = 0; for (i = 0; i < 16; i++) im[i].h.type = 1000028001;
    struct { XrHead h; int64_t to; } wi = { { 56, NULL }, 1000000000 };
    if ((r = p_xrEnumerateSwapchainImages(g_rsc, 16, &n, im)) < 0 || (r = p_xrAcquireSwapchainImage(g_rsc, NULL, &ix)) < 0 || ix >= n || (r = p_xrWaitSwapchainImage(g_rsc, &wi)) != 0) { logf_("rings: image failed (%d)", r); return -1; }
    ID3D12Device *dv = NULL; ID3D12CommandAllocator *al = NULL; ID3D12GraphicsCommandList *l = NULL; ID3D12Fence *f = NULL; void *m = NULL; int pitch = 4 * RS * 4, ok = 0; ID3D12Resource *up = NULL;
    ID3D12CommandQueue_GetDevice(g_queue, &IID_ID3D12Device, (void **)&dv);
    if (dv && (up = buffer(dv, (UINT64)pitch * RS, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ)) && SUCCEEDED(ID3D12Resource_Map(up, 0, NULL, &m))
        && SUCCEEDED(ID3D12Device_CreateCommandAllocator(dv, D3D12_COMMAND_LIST_TYPE_DIRECT, &IID_ID3D12CommandAllocator, (void **)&al)) && SUCCEEDED(ID3D12Device_CreateCommandList(dv, 0, D3D12_COMMAND_LIST_TYPE_DIRECT, al, NULL, &IID_ID3D12GraphicsCommandList, (void **)&l))
        && SUCCEEDED(ID3D12Device_CreateFence(dv, 0, 0, &IID_ID3D12Fence, (void **)&f))) {
        ring_draw(m, pitch); ID3D12Resource_Unmap(up, 0, NULL);
        D3D12_RESOURCE_BARRIER b = { .Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION, .Transition = { im[ix].t, 0, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_DEST } };
        D3D12_TEXTURE_COPY_LOCATION dst = { .pResource = im[ix].t, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX }, src = { .pResource = up, .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT };
        src.PlacedFootprint.Footprint = (D3D12_SUBRESOURCE_FOOTPRINT){ DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, 4 * RS, RS, 1, pitch };
        ID3D12GraphicsCommandList_ResourceBarrier(l, 1, &b); ID3D12GraphicsCommandList_CopyTextureRegion(l, &dst, 0, 0, 0, &src, NULL);
        b.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST; b.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET; ID3D12GraphicsCommandList_ResourceBarrier(l, 1, &b);
        if (SUCCEEDED(ID3D12GraphicsCommandList_Close(l))) {
            ID3D12CommandList *e = (ID3D12CommandList *)l; HANDLE ev = CreateEventW(NULL, FALSE, FALSE, NULL); ID3D12CommandQueue_ExecuteCommandLists(g_queue, 1, &e);
            ID3D12CommandQueue_Signal(g_queue, f, 1); ID3D12Fence_SetEventOnCompletion(f, 1, ev); ok = WaitForSingleObject(ev, 2000) == 0; CloseHandle(ev);
        }
    }
    r = p_xrReleaseSwapchainImage(g_rsc, NULL);
    if (ok) { ID3D12GraphicsCommandList_Release(l); ID3D12CommandAllocator_Release(al); ID3D12Fence_Release(f); ID3D12Resource_Release(up); }
    if (dv) ID3D12Device_Release(dv);
    logf_("rings: %s", ok && r >= 0 ? "ready" : "drawing failed"); return ok && r >= 0 ? 1 : -1;
}
/* ---------- DLSS mode ----------
 * The game locks DLSS in VR, but only in its menu. Call its own functions for it, from the main loop, where the game's scripts call them too.
 * Graphics settings object: +A0h anti-aliasing (0 off, 1 TAA, 2 DLAA, 3 FSR 3, 4 XeSS), +A4h DLSS (0 off, 1 ultra quality, 2 quality, 3 balanced, 4 performance) */
enum { DL_GAME, DL_OFF, DL_PERF, DL_BAL, DL_QUAL, DL_DLAA, DL_UQ, DL_N }; /* numbers as in the ini file */
static const uint8_t g_dlOrd[DL_N] = { DL_GAME, DL_OFF, DL_PERF, DL_BAL, DL_QUAL, DL_UQ, DL_DLAA }; /* order in the panel */
static volatile LONG g_uq, g_uqBad; static int g_uqScale = 77; /* ultra quality: the quality mode with a larger picture, see h_optimal */
static int g_dlss_mode, g_dlOk, g_dlRefused; static volatile LONG64 g_dlWait; /* let the user finish choosing, every change rebuilds the picture */ static uint8_t *(*g_mgr)(void); static uint8_t (*g_dlSup)(void *, int), (*g_aaSup)(void *, int); static void (*g_dlSet)(void *, int), (*g_aaSet)(void *, int); static uint32_t g_offSet, g_offRen; static uint8_t *volatile g_gfx;
static uint8_t *find_setter(uint32_t field) { /* the script function that sets this field */
    static const uint8_t a[] = { 0x48,0x89,0x5C,0x24,0x10,0x48,0x89,0x6C,0x24,0x18,0x56,0x57,0x41,0x56,0x48,0x83,0xEC,0x20,0x48,0x8B,0xD9,0xE8 }, z[] = { 0x8B,0x33,0x45,0x33,0xF6,0x8B,0xA8 };
    uint8_t *b = (uint8_t *)GetModuleHandleW(NULL), *hit = NULL; int n = 0, i; IMAGE_NT_HEADERS64 *nt = (void *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew); IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION(nt);
    for (i = 0; i < nt->FileHeader.NumberOfSections; i++, s++) {
        if (!(s->Characteristics & IMAGE_SCN_MEM_EXECUTE) || s->Misc.VirtualSize < 512) continue;
        uint8_t *p = b + s->VirtualAddress, *e = p + s->Misc.VirtualSize - 256;
        for (; p < e && (p = memchr(p, a[0], e - p)); p++) if (!memcmp(p, a, sizeof a) && !memcmp(p + 0x1A, z, sizeof z) && !memcmp(p + 0x21, &field, 4)) { hit = p; n++; }
    }
    if (n != 1 || hit[0x7C] != 0xE8 || hit[0xC2] != 0xE8 || hit[0x75] != 0x48 || hit[0x76] != 0x8B || hit[0x77] != 0x88 || hit[0xBB] != 0x48 || hit[0xBC] != 0x8D || hit[0xBD] != 0x88) return NULL;
    return hit;
}
static void *rel_(uint8_t *c) { int32_t d; memcpy(&d, c + 1, 4); return c + 5 + d; }
static int find_dlss(void) {
    uint8_t *d = find_setter(0x834), *a = find_setter(0x830); uint32_t o; if (!d || !a) return 0;
    g_mgr = (uint8_t *(*)(void))rel_(d + 0x15); g_dlSup = (uint8_t (*)(void *, int))rel_(d + 0x7C); g_aaSup = (uint8_t (*)(void *, int))rel_(a + 0x7C); g_dlSet = (void (*)(void *, int))rel_(d + 0xC2); g_aaSet = (void (*)(void *, int))rel_(a + 0xC2);
    memcpy(&g_offRen, d + 0x78, 4); memcpy(&g_offSet, d + 0xBE, 4); memcpy(&o, a + 0xBE, 4); return g_mgr == (uint8_t *(*)(void))rel_(a + 0x15) && o == g_offSet && g_offSet + 0xA4 == 0x834;
}
static int dlss_now(void) { /* what the game is using */
    const uint8_t *g = g_gfx; if (!g) return DL_GAME; int d = *(const int *)(g + 0xA4), a = *(const int *)(g + 0xA0);
    return d == 4 || d == 5 ? DL_PERF : d == 3 ? DL_BAL : d ? DL_QUAL : a == 2 ? DL_DLAA : DL_OFF;
}
#include "auto58.h"
static void setup58(void){g_dlss_mode=DL_OFF; g_fovOn=0;}
static void auto58(int stereo,LONG ev,LONG64 t){
    static Auto58 state;
    if(standalone59){
        if(!switched59 && armed58 && gate58(&state,stereo && valid59,t,g_freq)){
            switched59=1;g_dlss_mode=DL_PERF;g_dlWait=0;
            logf_("PMR59 stereo %ux%u stable: DLSS Performance once, model %d, VRS %d",width59,height59,g_preset,g_fovOn);
        }
        return;
    }
    if(!cb58) return;
    if(!fired58 && gate58(&state,stereo,t,g_freq)){
        fired58=1;
        g_dlss_mode=DL_QUAL;
        g_dlWait=0;
        logf_("PMR58 stable stereo -> DLSS Quality, automatic switch once");
    }
    const LONG bits=InterlockedExchange(&good58,0);
    int ok=stable58(&state,stereo && fired58 && ev==2 && bits==3 && g_dlss_mode==DL_QUAL);
    if(InterlockedExchange(&ready58,ok)!=ok)logf_("PMR58 paired DLSS verified=%d",ok);
}
static void dlss_apply(void) { /* main loop, between two frames */
    static int done = DL_GAME, d0, a0; static LONG64 next; static LONG n; LONG64 t = now(); if (!g_dlOk || t < g_dlWait || (g_dlss_mode == done && t < next)) return;
    next = t + g_freq / 2; uint8_t *m = g_mgr(), *g; if (!m || !*(void **)(m + g_offRen)) return;
    g = m + g_offSet; g_gfx = g; int d = *(int *)(g + 0xA4), a = *(int *)(g + 0xA0), wd = 0, wa = 0;
    if (g_dlss_mode == DL_GAME) { if (done == DL_GAME) return; wd = d0; wa = a0; } /* back to what it was */
    else { if (done == DL_GAME) { d0 = d; a0 = a; } if (g_dlss_mode == DL_OFF) wa = 1; else if (g_dlss_mode == DL_DLAA) wa = 2; else wd = g_dlss_mode == DL_QUAL || g_dlss_mode == DL_UQ ? 2 : g_dlss_mode == DL_BAL ? 3 : 4; }
    LONG uq = g_dlss_mode == DL_UQ; if (uq != g_uq) { if (d == 2 && wd == 2) { g_dlSet(g, 3); done = -1; return; } g_uq = uq; } /* one frame in another mode, so that DLSS starts again with the new size */
    g_dlRefused = uq && g_uqBad; if (d == wd && (wd || a == wa)) { done = g_dlss_mode; return; }
    if (wd ? !g_dlSup(*(void **)(m + g_offRen), wd) : wa > 1 && !g_aaSup(*(void **)(m + g_offRen), wa)) { g_dlRefused = 1; if (done != g_dlss_mode && n++ < 40) logf_("DLSS: mode %d is not available here", g_dlss_mode); done = g_dlss_mode; return; }
    if (wd) g_dlSet(g, wd); else { if (d) g_dlSet(g, 0); g_aaSet(g, wa); }
    done = g_dlss_mode; if (n++ < 40) logf_("DLSS: mode %d set (DLSS %d -> %d, anti-aliasing %d -> %d)", g_dlss_mode, d, wd, a, *(int *)(g + 0xA0));
}

/* ---------- settings: also takes over changes of the ini file while the game is running ---------- */
static wchar_t g_ini[MAX_PATH + 40]; static int g_rings; static FILETIME g_iniT;
static int ini_get(const wchar_t *k, int old) { int v = GetPrivateProfileIntW(L"Fix", k, -1, g_ini); return v < 0 ? old : v; } /* missing, or the file is being written right now */
static void ini_zones(void) {
    static const wchar_t *const k[4] = { L"FoveatedInner", L"FoveatedOuter", L"FoveatedFixedInner", L"FoveatedFixedOuter" }; int i, v;
    for (i = 0; i < 4; i++) { v = ini_get(k[i], (int)g_fovA[i]); if (v >= 1 && v <= 85) g_fovA[i] = (float)v; }
    v = ini_get(L"DlssUltraScale", g_uqScale); if (v >= 70 && v <= 95) g_uqScale = v;
    g_fovFar = ini_get(L"FoveatedOuterRate", g_fovFar); g_fovTest = ini_get(L"FoveatedTest", g_fovTest); g_rings = ini_get(L"FoveatedRings", g_rings);
}
static void ini_watch(void) { /* log thread */
    WIN32_FILE_ATTRIBUTE_DATA a; static int first = 1;
    if (!g_fov) return;
    if (GetFileAttributesExW(g_ini, GetFileExInfoStandard, &a) && CompareFileTime(&a.ftLastWriteTime, &g_iniT)) {
        g_iniT = a.ftLastWriteTime;
        if (!first) {
            int e = g_fovEye; ini_zones(); g_fovOn = ini_get(L"Foveated", g_fovOn) != 0; g_fovEye = ini_get(L"FoveatedEyeTracking", g_fovEye) != 0; InterlockedIncrement(&g_cfg); g_ngpu[0] = g_ngpu[1] = 0; /* measure anew */
            static LONG n; if (n++ < 200) logf_("settings: foveated %d, eye tracking %d, zones %.0f/%.0f, fixed %.0f/%.0f deg, outside %dx%d, rings %d, test %d", g_fovOn, g_fovEye, g_fovA[0], g_fovA[1], g_fovA[2], g_fovA[3], g_fovFar, g_fovFar, g_rings, g_fovTest);
            if (e != g_fovEye && g_fovEye && !g_gazeOk) logf_("eye tracking: only after a restart, if it was off when the game started");
        }
        first = 0;
    }
}
/* ---------- settings panel in the headset ----------
 * Ctrl+Enter opens and closes it, Ctrl+up/down selects a line, Ctrl+left/right changes it. The panel is drawn with GDI by the log thread
 * and shown as a quad layer in front of the driver, where the head was when it was opened. */
#define PW 1024
#define PH 880
enum { P_ON, P_PRESET, P_IN, P_OUT, P_RATE, P_RINGS, P_TEST, P_DLSS, P_MODEL, P_TILT, P_N }; /* the main switch comes first */
static volatile LONG g_pnDirty; static int g_pnSel, g_pnFixed; static XrHandle g_pnSc, g_pnSess; static volatile LONG64 g_pnSave;
static struct { ID3D12Resource *up; uint8_t *m; ID3D12CommandAllocator *a; UINT64 v; volatile LONG full; } g_pb[3]; static int g_pbShow = -1; static ID3D12Resource *g_pnTex[16]; static uint32_t g_pnTexN; static ID3D12GraphicsCommandList *g_pnL; static ID3D12Fence *g_pnF; static UINT64 g_pnV;
static float g_pnPose[7];
static void pn_text(HDC d, HFONT f, COLORREF c, int x, int y, const wchar_t *t, int right) { SelectObject(d, f); SetTextColor(d, c); SetTextAlign(d, right ? TA_RIGHT : TA_LEFT); ExtTextOutW(d, x, y, 0, NULL, t, (UINT)wcslen(t), NULL); }
static const int g_pre[3][5] = { { 22, 40, 32, 46, 2 }, { 15, 30, 24, 38, 4 }, { 11, 20, 18, 28, 4 } }; /* inner, outer, fixed inner, fixed outer, rate outside */
static int pn_preset(void) { int i, o = g_pnFixed ? 2 : 0; for (i = 0; i < 3; i++) if ((int)g_fovA[o] == g_pre[i][o] && (int)g_fovA[o + 1] == g_pre[i][o + 1] && (g_fovFar >= 4) == (g_pre[i][4] >= 4)) return i; return -1; }
static const struct { int p; const wchar_t *n; } g_mod[4] = { { 0, L"as set in the game" }, { 6, L"F (older)" }, { 10, L"J (transformer)" }, { 11, L"K (transformer)" } };
static int pn_model(void) { int i; for (i = 0; i < 4; i++) if (g_mod[i].p == g_preset) return i; return -1; }
static void pn_draw(void) { /* log thread: draw into a free buffer */
    static HDC dc; static HBITMAP bm; static uint8_t *px; static HFONT f[3]; static uint8_t *map; static int mapN; int i, b = -1;
    if (!dc) {
        BITMAPINFO bi = { { sizeof(BITMAPINFOHEADER), PW, -PH, 1, 32, BI_RGB } }; dc = CreateCompatibleDC(NULL); bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)&px, NULL, 0); if (!bm) return; SelectObject(dc, bm); SetBkMode(dc, TRANSPARENT);
        static const int h[3] = { 40, 34, 27 }; for (i = 0; i < 3; i++) f[i] = CreateFontW(-h[i], 0, 0, 0, i ? FW_NORMAL : FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Segoe UI");
    }
    for (i = 0; i < 3; i++) if (i != g_pbShow && !g_pb[i].full && g_pb[i].m) b = i;
    if (b < 0) { InterlockedExchange(&g_pnDirty, 1); return; }
    wchar_t t[260], v[120]; RECT c = { 0, 0, PW, PH }; HBRUSH br = CreateSolidBrush(RGB(24, 28, 35)); FillRect(dc, &c, br); DeleteObject(br);
    const COLORREF ink = RGB(240, 243, 247), soft = RGB(165, 174, 186), hi = RGB(80, 230, 130); int o = g_pnFixed ? 2 : 0; double part = 1, tot = 0;
    if (g_inW > 200 && g_view[0].ok) { /* same calculation as for the picture itself */
        int e, n[3] = { 0 }, tw = (g_inW + 15) / 16, th = (g_inH + 15) / 16; float g[3] = { 0, 0, -1 }; if (!g_pnFixed) memcpy(g, g_gaze, 12);
        if (tw * th > mapN) { free(map); mapN = tw * th; map = malloc(mapN); }
        if (map) { for (e = 0; e < 2; e++) { zones_fill(map, tw, tw, th, g_inW, g_inH, 16, g_view[e].t, g, g_fovA[o], g_fovA[o + 1], g_cap.extra && g_fovFar >= 4 ? 10 : 5, 0); for (i = 0; i < tw * th; i++) n[map[i] == 0 ? 0 : map[i] == 5 ? 1 : 2]++; }
            tot = 2.0 * g_inW * g_inH / 1e6; part = (n[0] + n[1] / 4.0 + n[2] / 16.0) / (n[0] + n[1] + n[2]); }
    }
    pn_text(dc, f[0], ink, 40, 24, L"PMR VR Fix", 0);
    swprintf(t, 160, L"%.0f fps, %d missed in the last second", g_pnFps, g_pnMiss); pn_text(dc, f[2], g_pnMiss ? RGB(255, 170, 70) : hi, PW - 40, 34, t, 1);
    int fl = g_fovOk && g_fovOn; if (g_lastEv < 2) wcscpy(t, L"Foveated rendering works while driving with DLSS or DLAA"); else if (fl) swprintf(t, 160, L"%.0f %% fewer pixels to shade (%.1f instead of %.1f million)", 100 * (1 - part), tot * part, tot); else wcscpy(t, L"Foveated rendering is off: all pixels are shaded");
    pn_text(dc, f[1], ink, 40, 82, t, 0);
    uint32_t tk = GetTickCount(); int both = g_gt.msOff > 0 && g_gt.msOn > 0 && g_gt.tOff && tk - g_gt.tOff < 25000 && tk - g_gt.tOn < 25000;
    if (g_fovTest && !both) swprintf(t, 160, L"%ls", L"Graphics card: measuring, takes 10 to 20 seconds ...");
    else if (both) swprintf(t, 160, L"Graphics card: %.1f ms instead of %.1f ms (%.0f %% less)", g_gt.msOn, g_gt.msOff, 100 * (1 - g_gt.msOn / g_gt.msOff));
    else if (g_gt.msOn > 0 && g_fovOn) swprintf(t, 160, L"Graphics card: %.1f ms per frame", g_gt.msOn); else t[0] = 0;
    pn_text(dc, f[2], both ? hi : soft, 40, 126, t, 0);
    static const wchar_t *const n[P_N] = { L"Foveated rendering", L"Preset", L"Full detail up to", L"Half detail up to", L"Outside of that", L"Always show rings", L"Measure (on/off every 5 s)", L"DLSS", L"DLSS model", L"Centring also resets tilt" };
    static const wchar_t *const pr[4] = { L"Quality", L"Balanced", L"Performance", L"own values" }, *const dl[DL_N] = { L"as set in the game", L"off (TAA)", L"Performance", L"Balanced", L"Quality", L"DLAA (sharpest, slowest)", L"Ultra Quality" };
    for (i = 0; i < P_N; i++) {
        int y = 172 + i * 56 + (i >= P_DLSS ? 22 : 0), sub = i > P_ON && i < P_DLSS, dim = (sub && !fl) || (i == P_ON && !g_fovOk) || (i == P_DLSS && !g_dlOk);
        if (i == P_DLSS) { RECT z = { 40, y - 13, PW - 40, y - 11 }; br = CreateSolidBrush(RGB(58, 66, 78)); FillRect(dc, &z, br); DeleteObject(br); }
        if (i == g_pnSel) { RECT z = { 24, y, PW - 24, y + 52 }; br = CreateSolidBrush(RGB(48, 62, 84)); FillRect(dc, &z, br); DeleteObject(br); }
        pn_text(dc, f[1], i == g_pnSel ? ink : dim ? RGB(95, 102, 113) : soft, 44, y + 3, n[i], 0);
        switch (i) {
        case P_ON: wcscpy(v, !g_fovOk ? L"not available" : !g_fovOn ? L"off" : g_pnFixed ? L"on, fixed zones" : L"on, eye tracking"); break;
        case P_PRESET: wcscpy(v, pr[pn_preset() < 0 ? 3 : pn_preset()]); break;
        case P_IN: case P_OUT: swprintf(v, 80, L"%.0f°", g_fovA[o + i - P_IN]); break;
        case P_RATE: wcscpy(v, g_fovFar >= 4 ? L"quarter detail (4 x 4)" : L"half detail (2 x 2)"); break;
        case P_DLSS: if (!g_dlOk) wcscpy(v, L"not available"); else if (g_dlss_mode == DL_GAME) swprintf(v, 80, L"%ls (%ls)", dl[0], g_gfx ? dlss_now() == DL_DLAA ? L"DLAA" : dl[dlss_now()] : L"?"); else if (g_dlRefused) swprintf(v, 80, L"%ls: not possible here", g_dlss_mode == DL_DLAA ? L"DLAA" : dl[g_dlss_mode]); else if (g_dlss_mode == DL_UQ) swprintf(v, 80, L"Ultra Quality (%d %%)", g_uqScale); else wcscpy(v, dl[g_dlss_mode]); break;
        case P_MODEL: { int q = pn_model(); if (q < 0) swprintf(v, 80, L"preset %c", g_preset + 64); else wcscpy(v, g_mod[q].n); break; }
        case P_TILT: wcscpy(v, g_tilt > 1 ? L"up/down and sideways" : g_tilt ? L"up/down" : L"off"); break;
        default: wcscpy(v, (i == P_RINGS ? g_rings : g_fovTest != 0) ? L"on" : L"off");
        }
        if (i == g_pnSel) { swprintf(t, 160, L"‹  %ls  ›", v); wcscpy(v, t); }
        pn_text(dc, f[1], i == g_pnSel ? hi : dim ? RGB(95, 102, 113) : ink, PW - 44, y + 3, v, 1);
    }
    wchar_t foot[120]; swprintf(foot, 120, L"Ctrl + arrow keys: select and change      Ctrl + %ls: close", g_keyN);
    if (g_bad[0]) { swprintf(t, 260, L"Not active in this version of the game: %hs", g_bad); pn_text(dc, f[2], RGB(255, 170, 70), 40, PH - 100, t, 0); }
    pn_text(dc, f[2], soft, 40, PH - 56, foot, 0);
    GdiFlush();
    { uint8_t *d = g_pb[b].m; const uint8_t *p = px; int x, y; for (y = 0; y < PH; y++, d += PW * 4, p += PW * 4) for (x = 0; x < PW; x++) { d[4 * x] = p[4 * x + 2]; d[4 * x + 1] = p[4 * x + 1]; d[4 * x + 2] = p[4 * x]; d[4 * x + 3] = 255; } }
    InterlockedExchange(&g_pb[b].full, 1);
}
static void pn_changed(void) { InterlockedIncrement(&g_cfg); g_pnSave = now(); g_ngpu[0] = g_ngpu[1] = 0; g_gt.tOff = 0; }
static void pn_key(int k) { /* 0 up, 1 down, 2 left, 3 right */
    float *a = g_fovA + (g_pnFixed ? 2 : 0); int d = k == 3 ? 1 : -1;
    if (k == 0) { g_pnSel = (g_pnSel + P_N - 1) % P_N; return; } if (k == 1) { g_pnSel = (g_pnSel + 1) % P_N; return; }
    if (g_pnSel < P_DLSS && !g_fovOk) return;
    switch (g_pnSel) {
    case P_DLSS: { int q = 0; while (g_dlOrd[q] != g_dlss_mode) q++; q += d; if (!g_dlOk || q < 0 || q >= DL_N) return; g_dlss_mode = g_dlOrd[q]; g_dlWait = now() + g_freq * 8 / 10; break; }
    case P_MODEL: { int q = pn_model(); q = q < 0 ? 0 : q + d; if (q < 0 || q > 3) return; g_preset = g_mod[q].p; InterlockedExchange(&g_preNew, 3); break; }
    case P_TILT: { int q = g_tilt + d; if (q < 0 || q > 2) return; g_tilt = q; break; }
    case P_PRESET: { int o = g_pnFixed ? 2 : 0, q = pn_preset(); q = q < 0 ? 1 : q + d; if (q < 0 || q > 2) return; a[0] = (float)g_pre[q][o]; a[1] = (float)g_pre[q][o + 1]; g_fovFar = g_pre[q][4]; break; }
    case P_IN: { float v = a[0] + d; if (v < 5 || v > 60) return; if (a[1] < v) a[1] = v; a[0] = v; break; }
    case P_OUT: { float v = a[1] + d; if (v < 5 || v > 70) return; if (a[0] > v) a[0] = v; a[1] = v; break; }
    case P_RATE: g_fovFar = g_fovFar >= 4 ? 2 : 4; break;
    case P_ON: g_fovOn = !g_fovOn; g_fovTest = 0; break;
    case P_RINGS: g_rings = !g_rings; break;
    case P_TEST: if (!g_fovOn) return; g_fovTest = g_fovTest ? 0 : 5; g_phaseT = 0; break;
    }
    pn_changed();
}
static void pn_input(LONG ev) { /* once per frame; only while the game has the keyboard */
    static int was, rep; static LONG64 t0; static const int vk[5] = { VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, 0 }; int i, k = -1; LONG64 t = now(); DWORD pid = 0;
    if (GetAsyncKeyState(VK_CONTROL) & 0x8000) for (i = 0; i < 5; i++) if (GetAsyncKeyState(i == 4 ? g_key : vk[i]) & 0x8000) k = i;
    if (k < 0) { was = -1; return; }
    if (k == was && (k == 4 || t - t0 < g_freq * (rep ? 80 : 400) / 1000)) return;
    rep = k == was; was = k; t0 = t; GetWindowThreadProcessId(GetForegroundWindow(), &pid); (void)ev; if (pid != GetCurrentProcessId() || !g_hasPl) return;
    if (k == 4) { g_pnFixed = !(g_fovEye && g_gazeOk); g_pn = !g_pn; g_pnPose[3] = 0; g_pnSel = 0; if (g_pn) logf_("panel: opened"); else if (g_fovTest) { g_fovTest = 0; pn_changed(); } }
    else if (g_pn) pn_key(k); else return;
    InterlockedExchange(&g_pnDirty, 1); if (g_evLog) SetEvent(g_evLog);
}
static void vmem_log(void) { /* every 10 s: how much video memory the game uses */
    static IDXGIAdapter3 *ad; static int st; static LONG64 t0; LONG64 t = now(); DXGI_QUERY_VIDEO_MEMORY_INFO v;
    if (!g_drive || !g_queue || t - t0 < 10 * g_freq) return;
    t0 = t;
    if (!st) {
        st = -1; HRESULT (WINAPI *cf)(REFIID, void **) = (void *)GetProcAddress(LoadLibraryW(L"dxgi.dll"), "CreateDXGIFactory1"); IDXGIFactory1 *f = NULL; ID3D12Device *d = NULL; LUID l; IDXGIAdapter1 *a; UINT i;
        if (!cf || FAILED(ID3D12CommandQueue_GetDevice(g_queue, &IID_ID3D12Device, (void **)&d)) || !d) return;
        ((LUID *(STDMETHODCALLTYPE *)(ID3D12Device *, LUID *))d->lpVtbl->GetAdapterLuid)(d, &l); /* COM returns structures through a hidden pointer */ ID3D12Device_Release(d);
        if (FAILED(cf(&IID_IDXGIFactory1, (void **)&f)) || !f) return;
        for (i = 0; !ad && IDXGIFactory1_EnumAdapters1(f, i, &a) == S_OK; i++) { DXGI_ADAPTER_DESC1 ds; if (SUCCEEDED(IDXGIAdapter1_GetDesc1(a, &ds)) && !memcmp(&ds.AdapterLuid, &l, sizeof l)) IDXGIAdapter1_QueryInterface(a, &IID_IDXGIAdapter3, (void **)&ad); IDXGIAdapter1_Release(a); }
        IDXGIFactory1_Release(f); if (ad) st = 1;
    }
    if (st == 1 && SUCCEEDED(IDXGIAdapter3_QueryVideoMemoryInfo(ad, 0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &v))) logf_("   video memory: %.2f of %.1f GB", v.CurrentUsage / 1073741824., v.Budget / 1073741824.);
}
static void pn_work(void) {
    vmem_log(); /* log thread */
    static LONG64 last; LONG64 t = now(); int i;
    if (g_pnState == 1 && !g_pn && g_pbShow < 0 && g_pnDirty == 1) { static int once; if (!once++) { InterlockedExchange(&g_pnDirty, 0); pn_draw(); } } /* fonts and memory are ready before the first use */
    if (g_pn && g_pnState == 1 && t - last > g_freq) InterlockedExchange(&g_pnDirty, 1); /* measured values change on their own */
    if (g_pn && g_pnState == 1 && InterlockedExchange(&g_pnDirty, 0)) { last = t; pn_draw(); }
    if (g_pnSave && t - g_pnSave > g_freq / 2) {
        static const wchar_t *const k[12] = { L"FoveatedInner", L"FoveatedOuter", L"FoveatedFixedInner", L"FoveatedFixedOuter", L"FoveatedOuterRate", L"FoveatedRings", L"FoveatedTest", L"Foveated", L"Dlss", L"DlssPreset", L"TiltReset", NULL };
        int v[11] = { (int)g_fovA[0], (int)g_fovA[1], (int)g_fovA[2], (int)g_fovA[3], g_fovFar, g_rings, 0, g_fovOn, g_dlss_mode, g_preset, g_tilt }; wchar_t b[20]; g_pnSave = 0; /* the measurement is never saved */
        for (i = 0; k[i]; i++) if (i != 6 && ini_get(k[i], -9) != v[i]) { swprintf(b, 20, L"%d", v[i]); WritePrivateProfileStringW(L"Fix", k[i], b, g_ini); }
        WIN32_FILE_ATTRIBUTE_DATA a; if (GetFileAttributesExW(g_ini, GetFileExInfoStandard, &a)) g_iniT = a.ftLastWriteTime;
        logf_("panel: zones %.0f/%.0f, fixed %.0f/%.0f deg, outside %dx%d, rings %d, foveated %d, DLSS %d, model %d, tilt %d", g_fovA[0], g_fovA[1], g_fovA[2], g_fovA[3], g_fovFar, g_fovFar, g_rings, g_fovOn, g_dlss_mode, g_preset, g_tilt);
    }
}
static int pn_create(XrHandle sess) {
    XF((XrHandle, const void *, XrHandle *), xrCreateSwapchain); XF((XrHandle, uint32_t, uint32_t *, void *), xrEnumerateSwapchainImages); ID3D12Device *dv = NULL; int i;
    if (!p_xrCreateSwapchain || !p_xrEnumerateSwapchainImages || !g_queue) return -1;
    struct { XrHead h; uint64_t create, usage; int64_t fmt; uint32_t smp, w, hh, faces, arr, mips; } ci = { { 9, NULL }, 0, 1 | 0x10, 29, 1, PW, PH, 1, 1, 1 }; XrResult r = p_xrCreateSwapchain(sess, &ci, &g_pnSc); if (r < 0) { logf_("panel: swapchain failed (%d)", r); return -1; }
    struct { XrHead h; ID3D12Resource *t; } im[16] = { 0 }; for (i = 0; i < 16; i++) im[i].h.type = 1000028001;
    if ((r = p_xrEnumerateSwapchainImages(g_pnSc, 16, &g_pnTexN, im)) < 0) { logf_("panel: images failed (%d)", r); return -1; }
    for (i = 0; i < 16; i++) g_pnTex[i] = im[i].t;
    ID3D12CommandQueue_GetDevice(g_queue, &IID_ID3D12Device, (void **)&dv); if (!dv) return -1;
    if (!g_pnF) {
        if (FAILED(ID3D12Device_CreateFence(dv, 0, 0, &IID_ID3D12Fence, (void **)&g_pnF))) return -1;
        for (i = 0; i < 3; i++) { void *m = NULL; if (FAILED(ID3D12Device_CreateCommandAllocator(dv, D3D12_COMMAND_LIST_TYPE_DIRECT, &IID_ID3D12CommandAllocator, (void **)&g_pb[i].a)) || !(g_pb[i].up = buffer(dv, PW * 4 * PH, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ)) || FAILED(ID3D12Resource_Map(g_pb[i].up, 0, NULL, &m))) return -1; g_pb[i].m = m; }
        if (FAILED(ID3D12Device_CreateCommandList(dv, 0, D3D12_COMMAND_LIST_TYPE_DIRECT, g_pb[0].a, NULL, &IID_ID3D12GraphicsCommandList, (void **)&g_pnL))) return -1;
        ID3D12GraphicsCommandList_Close(g_pnL);
    }
    ID3D12Device_Release(dv); g_pbShow = -1; InterlockedExchange(&g_pnDirty, 1); if (g_evLog) SetEvent(g_evLog); return 1;
}
static void pn_upload(void) { /* frame thread: copy a finished drawing into the swapchain */
    XF((XrHandle, const void *, uint32_t *), xrAcquireSwapchainImage); XF((XrHandle, const void *), xrWaitSwapchainImage); XF((XrHandle, const void *), xrReleaseSwapchainImage); int i, b = -1; uint32_t ix = 0;
    UINT64 done = ID3D12Fence_GetCompletedValue(g_pnF); for (i = 0; i < 3; i++) { if (g_pb[i].full == 2 && done >= g_pb[i].v) InterlockedExchange(&g_pb[i].full, 0); if (g_pb[i].full == 1) b = i; }
    if (b < 0 || !p_xrAcquireSwapchainImage || !p_xrWaitSwapchainImage || !p_xrReleaseSwapchainImage) return;
    struct { XrHead h; int64_t to; } wi = { { 56, NULL }, 100000000 }; if (p_xrAcquireSwapchainImage(g_pnSc, NULL, &ix) < 0) { g_pnState = -1; return; }
    if (p_xrWaitSwapchainImage(g_pnSc, &wi) != 0 || ix >= g_pnTexN) { g_pnState = -1; return; }
    ID3D12CommandAllocator_Reset(g_pb[b].a); ID3D12GraphicsCommandList_Reset(g_pnL, g_pb[b].a, NULL);
    D3D12_RESOURCE_BARRIER br = { .Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION, .Transition = { g_pnTex[ix], 0, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_DEST } };
    D3D12_TEXTURE_COPY_LOCATION dst = { .pResource = g_pnTex[ix], .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX }, src = { .pResource = g_pb[b].up, .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT };
    src.PlacedFootprint.Footprint = (D3D12_SUBRESOURCE_FOOTPRINT){ DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, PW, PH, 1, PW * 4 };
    ID3D12GraphicsCommandList_ResourceBarrier(g_pnL, 1, &br); ID3D12GraphicsCommandList_CopyTextureRegion(g_pnL, &dst, 0, 0, 0, &src, NULL);
    br.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST; br.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET; ID3D12GraphicsCommandList_ResourceBarrier(g_pnL, 1, &br);
    if (SUCCEEDED(ID3D12GraphicsCommandList_Close(g_pnL))) { ID3D12CommandList *e = (ID3D12CommandList *)g_pnL; ID3D12CommandQueue_ExecuteCommandLists(g_queue, 1, &e); g_pb[b].v = ++g_pnV; ID3D12CommandQueue_Signal(g_queue, g_pnF, g_pnV); InterlockedExchange(&g_pb[b].full, 2); g_pbShow = b; }
    p_xrReleaseSwapchainImage(g_pnSc, NULL);
}
static void pn_place(const uint8_t *v) { /* 1.3 m in front of the head, a little lower and turned up towards the eyes */
    const float *a = (const float *)(v + 0x10), *b = (const float *)(v + 0x70), *p = (const float *)(v + 0x20), *q = (const float *)(v + 0x80); float io[4] = { -a[0], -a[1], -a[2], a[3] }, f[3] = { 0, 0, -1 }, w[3]; rot_inv(io, f, w); (void)b;
    float y = atan2f(-w[0], -w[2]) / 2, x = -0.12f; g_pnPose[0] = cosf(y) * sinf(x); g_pnPose[1] = sinf(y) * cosf(x); g_pnPose[2] = -sinf(y) * sinf(x); g_pnPose[3] = cosf(y) * cosf(x);
    g_pnPose[4] = (p[0] + q[0]) / 2 - sinf(2 * y) * 1.27f; g_pnPose[5] = (p[1] + q[1]) / 2 - 0.26f; g_pnPose[6] = (p[2] + q[2]) / 2 - cosf(2 * y) * 1.27f;
}
/* Adds rings and panel to the frame. Returns the changed frame info or the original one. */
static const void *ring_layers(XrHandle sess, const void *info, LONG ev) {
    static uint8_t c[0x28]; static XrQuad q[5]; static const void *ls[40]; const uint8_t *i = info, *pl = NULL; uint32_t n, k, cnt; int e;
    pn_input(ev); if (!i) return info;
    if (!g_hasPl) { /* create panel and rings in the menu, so that opening the panel does not cost frames in the car */
        static XrHandle ses; static LONG64 since; LONG64 t = now(); if (ses != sess) { ses = sess; since = t; }
        if (g_queue && g_menuUp && t - since > 3 * g_freq && !g_drive) {
            if (g_pnState == 0) { g_pnSess = sess; g_pnState = pn_create(sess); logf_("panel: %s", g_pnState > 0 ? "ready" : "NOT possible"); }
            else if (g_rState == 0 && g_fovOk) { g_rscSess = sess; g_rState = ring_create(sess); }
        }
    }
    int rings = ev >= 2 && (g_rings || g_pn) && g_phase && g_fovOk && g_fovOn && g_rState >= 0, pan = g_pn && g_pnState >= 0; if (!rings && !pan) return info;
    if (rings) { if (g_rscSess != sess) { g_rscSess = sess; g_rState = 0; } if (!g_rState) g_rState = ring_create(sess); if (g_rState < 0) rings = 0; }
    if (pan) { if (g_pnSess != sess) { g_pnSess = sess; g_pnState = 0; } if (!g_pnState) { g_pnState = pn_create(sess); logf_("panel: %s", g_pnState > 0 ? "ready" : "NOT possible"); } if (g_pnState < 0) pan = 0; }
    const void *const *l = *(const void *const *const *)(i + 0x20); n = *(const uint32_t *)(i + 0x1C); if (!l || n > 30) return info;
    for (k = 0; k < n; k++) { ls[k] = l[k]; if (!pl && l[k] && *(const int *)l[k] == 35 && *(const uint32_t *)((const uint8_t *)l[k] + 0x20) == 2) pl = l[k]; }
    if (!pl) return info;
    cnt = n;
    const uint8_t *v = *(const uint8_t *const *)(pl + 0x28);
    if (pan) { if (!g_pnPose[3]) pn_place(v); pn_upload(); }
    if (rings) for (e = 0; e < 2; e++, v += 0x60) {
        float d[3], o[4], w[3], a[4]; const float *p = (const float *)(v + 0x20); int fx = g_ring[e].fixed; memcpy(d, g_ring[e].d, sizeof d); memcpy(o, v + 0x10, sizeof o);
        if (d[2] > -0.1f) break;
        /* a = turn from straight ahead (0,0,-1) to d; both have length 1 */
        a[0] = d[1]; a[1] = -d[0]; a[2] = 0; a[3] = 1 - d[2]; float t = 1 / sqrtf(a[0] * a[0] + a[1] * a[1] + a[3] * a[3]); a[0] *= t; a[1] *= t; a[3] *= t;
        float io[4] = { -o[0], -o[1], -o[2], o[3] }; rot_inv(io, d, w);
        memset(&q[e], 0, sizeof q[e]); q[e].h.type = 36; q[e].flags = 2; q[e].space = *(const XrHandle *)(pl + 0x18); q[e].eye = e + 1; q[e].sc = g_rsc; q[e].off[0] = fx ? 3 * RS : RS; q[e].ext[0] = q[e].ext[1] = RS;
        q[e].q[0] = o[3] * a[0] + o[0] * a[3] + o[1] * a[2] - o[2] * a[1]; q[e].q[1] = o[3] * a[1] - o[0] * a[2] + o[1] * a[3] + o[2] * a[0];
        q[e].q[2] = o[3] * a[2] + o[0] * a[1] - o[1] * a[0] + o[2] * a[3]; q[e].q[3] = o[3] * a[3] - o[0] * a[0] - o[1] * a[1] - o[2] * a[2];
        q[e].p[0] = p[0] + 2 * w[0]; q[e].p[1] = p[1] + 2 * w[1]; q[e].p[2] = p[2] + 2 * w[2];
        q[e].size[0] = q[e].size[1] = 4 * 1.05f * tanf(g_fovA[fx ? 3 : 1] / 57.29578f);
        q[e + 2] = q[e]; q[e + 2].off[0] -= RS; q[e + 2].size[0] = q[e + 2].size[1] = 4 * 1.05f * tanf(g_fovA[fx ? 2 : 0] / 57.29578f); ls[cnt++] = &q[e]; ls[cnt++] = &q[e + 2];
    }
    if (pan && g_pbShow >= 0) {
        memset(&q[4], 0, sizeof q[4]); q[4].h.type = 36; q[4].space = *(const XrHandle *)(pl + 0x18); q[4].sc = g_pnSc; q[4].ext[0] = PW; q[4].ext[1] = PH;
        memcpy(q[4].q, g_pnPose, 16); memcpy(q[4].p, g_pnPose + 4, 12); q[4].size[0] = 0.72f; q[4].size[1] = 0.72f * PH / PW; ls[cnt++] = &q[4];
    }
    if (cnt == n) return info;
    memcpy(c, info, sizeof c); *(uint32_t *)(c + 0x1C) = cnt; *(const void ***)(c + 0x20) = ls; return c;
}
EXPORT XrResult xrCreateInstance(const void *info, XrHandle *inst) {
    XF((const void *, XrHandle *), xrCreateInstance); XF((const char *, uint32_t, uint32_t *, void *), xrEnumerateInstanceExtensionProperties);
    if (!p_xrCreateInstance) return -2;
    static const char want[] = "XR_EXT_eye_gaze_interaction", mask[] = "XR_KHR_visibility_mask"; int hm = 0; g_gExt = 0; g_gSet = 0; g_gReady = 0;
    if ((g_fov || v2_active) && g_fovEye && info && p_xrEnumerateInstanceExtensionProperties) {
        typedef struct { XrHead h; char name[128]; uint32_t v; } Ext; uint32_t n = 0, i; int have = 0;
        if (p_xrEnumerateInstanceExtensionProperties(NULL, 0, &n, NULL) >= 0 && n && n < 1000) {
            Ext *x = calloc(n, sizeof *x); if (x) { for (i = 0; i < n; i++) x[i].h.type = 2;
                if (p_xrEnumerateInstanceExtensionProperties(NULL, n, &n, x) >= 0) for (i = 0; i < n; i++) { if (!strcmp(x[i].name, want)) have = 1; if (v2_active && !strcmp(x[i].name, mask)) hm = 1; } free(x); }
        }
        logf_("eye tracking: OpenXR runtime %s it", have ? "supports" : "does NOT support");
        uint8_t c[0x148]; const char *nm[64]; uint32_t k = *(const uint32_t *)((const uint8_t *)info + 0x138);
        if ((have || hm) && k < 62) {
            memcpy(c, info, sizeof c); const char *const *o = *(const char *const *const *)(c + 0x140); for (i = 0; i < k; i++) nm[i] = o[i];
            *(const char ***)(c + 0x140) = nm;
            if (hm) { /* erst mit Linsenmaske versuchen, sonst wie bisher */ uint32_t q = k; for (i = 0; i < k; i++) if (!strcmp(nm[i], mask)) break; if (i == k) nm[q++] = mask; if (have) nm[q++] = want; *(uint32_t *)(c + 0x138) = q; XrResult r = p_xrCreateInstance(c, inst); if (r >= 0) { v2maskExt = 1; g_gExt = have; g_inst = *inst; return r; } logf_("V2: lens mask extension refused (%d)", r); }
            if (!have) goto plain; nm[k] = want; *(uint32_t *)(c + 0x138) = k + 1;
            XrResult r = p_xrCreateInstance(c, inst); if (r >= 0) { g_gExt = 1; g_inst = *inst; return r; }
            logf_("eye tracking: extension refused (%d)", r);
        }
    }
plain:; XrResult r = p_xrCreateInstance(info, inst); if (r >= 0 && inst) g_inst = *inst; return r;
}
EXPORT XrResult xrCreateSession(XrHandle inst, const void *info, XrHandle *sess) {
    XF((XrHandle, const void *, XrHandle *), xrCreateSession); if (!p_xrCreateSession) return -2;
    XrResult r = p_xrCreateSession(inst, info, sess);
    if (r >= 0 && (g_fov || v2_active) && info && sess) {
        const XrHead *h = ((const XrHead *)info)->next; int i;
        for (i = 0; h && i < 16; i++, h = h->next) if (h->type == 1000028000) g_queue = *(ID3D12CommandQueue *const *)((const uint8_t *)h + 0x18); /* D3D12 binding: device, queue */
        gaze_setup(*sess, *(const uint64_t *)((const uint8_t *)info + 0x18));
    }
    return r;
}
EXPORT XrResult xrDestroySession(XrHandle sess) {
    XF((XrHandle), xrDestroySession); if (!p_xrDestroySession) return -2;
    if (v2_active) v2_free();
    if (sess == g_pnSess) { g_pnSess = 0; g_pnState = 0; g_pn = 0; }
    if (sess == g_rscSess) { g_rscSess = 0; g_rState = 0; }
    if (sess == g_sess) { g_gReady = 0; g_gazeOk = 0; g_sess = 0; }
    return p_xrDestroySession(sess);
}

/* ---------- Streamline (only via the exe's GetProcAddress import) ----------
 * sl::ViewportHandle: 0x00 next, 0x08 type guid, 0x18 version, 0x20 uint32 id. */
typedef struct { uint8_t b[0x28]; } VP;
typedef int (*PFN_const)(const void *, const void *, const void *);
typedef int (*PFN_tag)(const void *, const void *, const void *, uint32_t, void *);
typedef int (*PFN_eval)(uint32_t, const void *, const void **, uint32_t, void *);
typedef int (*PFN_getf)(uint32_t, const char *, void **);
typedef int (*PFN_free)(uint32_t, const void *);
typedef int (*PFN_opt)(const void *, const void *);
static PFN_const o_const; static PFN_tag o_tag; static PFN_eval o_eval; static PFN_getf o_getf; static PFN_free o_free; static PFN_opt o_opt;
static uint8_t g_guid[16]; static volatile LONG g_haveGuid;

/* Without a running VR session nothing is remapped, so DLSS and frame generation on the monitor are untouched. */
static int vr_active(void) { LONG64 t = g_vrSeen; return t && now() - t < 3 * g_freq; }
static uint32_t v2_id(uint32_t k); static void v2_idnote(uint32_t k); static volatile LONG v2aimE;
static uint32_t eye(void) { LONG e = g_eye; return !vr_active() || e < 0 ? 0 : v2_active ? v2_id((uint32_t)e) : e > 3 ? 3 : (uint32_t)e; }
static const void *vp(const void *h, VP *t, uint32_t e) {
    if (!h || e == 0) return h;
    memcpy(t->b, h, sizeof t->b); *(uint32_t *)(t->b + 0x20) += e; return t;
}
static VP g_lastVp; static uint8_t g_lastOpt[0x58]; static volatile LONG g_optSet; /* bit per eye */
static volatile LONG v2outer = 11; /* Modell der beiden Umgebungsbilder: 11 = K, 6 = F */
static void v2_optsize(uint8_t *c, uint32_t e);
static const void *opt_preset(const void *o, uint8_t *c, uint32_t e) { /* options with the model from the settings */
    uint32_t p = (uint32_t)(v2_active && e < 2 ? v2outer : g_preset), i; if (!o || !p || !vr_active()) return o;
    memcpy(c, o, 0x58); for (i = 0; i < 6; i++) memcpy(c + 0x3c + 4 * i, &p, 4); if (v2_active) v2_optsize(c, e); if (v2_active && p == 6) c[0x54] = 1; return c; /* F ohne Belichtungsangabe blitzte: DLSS misst sie hier selbst */
}
static int h_opt(const void *h, const void *o) {
    if (h && !g_haveGuid) { memcpy(g_guid, (const uint8_t *)h + 8, 16); g_haveGuid = 1; }
    uint8_t c[0x58];
    if (o) {
        const uint32_t *u = o; static LONG once;
        if (!once++) logf_("DLSS options: struct v%u mode %u out %ux%u hdr %u autoexp %u presets %u %u %u %u %u %u", u[6], u[8], u[9], u[10],
                           ((const uint8_t *)o)[0x38], ((const uint8_t *)o)[0x54], u[15], u[16], u[17], u[18], u[19], u[20]);
    }
    VP t; int r = o_opt(vp(h, &t, eye()), opt_preset(o, c, eye()));
    if (h && o && r == 0) {
        memcpy(&g_lastVp, h, sizeof g_lastVp); memcpy(g_lastOpt, o, sizeof g_lastOpt); memset(g_lastOpt, 0, 8);
        InterlockedOr(&g_optSet, 1L << eye());
    }
    if (r) { static LONG n; if (n++ < 10) logf_("slDLSSSetOptions eye %u -> %d", eye(), r); }
    return r;
}
/* sl::DLSSOptimalSettings: 0x20 best width, height, 0x28 sharpness, 0x2c smallest width, height, 0x34 largest width, height. The game renders in the size it is told here
 * and derives everything else from it. Ultra quality = quality mode with a size between quality (67 %) and DLAA (100 %), which DLSS allows (dynamic resolution). */
static PFN_opt o_optimal;
static int h_optimal(const void *o, void *s) {
    int r = o_optimal(o, s); const uint32_t *u = o; uint32_t *q = (uint32_t *)((uint8_t *)s + 0x20);
    if (r == 0 && o && s && g_uq && !g_uqBad && vr_active() && u[8] == 3) {
        uint32_t w = u[9] * g_uqScale / 100 & ~3u, h = u[10] * g_uqScale / 100 & ~3u; static uint32_t lw, lh;
        int ok = w > q[0] && h > q[1] && w <= q[5] && h <= q[6];
        if (w != lw || h != lh) { lw = w; lh = h; logf_("DLSS ultra quality: %ux%u for %ux%u, recommended %ux%u, allowed %ux%u to %ux%u%s", w, h, u[9], u[10], q[0], q[1], q[3], q[4], q[5], q[6], ok ? "" : " - NOT possible"); }
        if (ok) { q[0] = w; q[1] = h; } else g_uqBad = 1;
    }
    return r;
}
static int h_const(const void *c, const void *f, const void *h) {
    VP t;
    if (c) { static float ls; static LONG n; const float *q = (const float *)((const uint8_t *)c + 0x168);
        if (q[0] != ls && q[0] > 0 && q[1] > 0) { ls = q[0]; if (n++ < 30) logf_("motion vectors scaled for %.0fx%.0f", 1 / q[0], 1 / q[1]); } }
    if (c && g_fov && g_lastEv >= 2) side_learn(eye(), (const float *)((const uint8_t *)c + 0x20));
    if (c && v2_active && !eye()) v2_proj((const float *)((const uint8_t *)c + 0x20));
    return o_const(c, f, vp(h, &t, eye()));
}
/* Logs the size of the textures DLSS gets, whenever it changes.
 * sl::ResourceTag: 0x20 Resource*, 0x28 type, stride 0x40. sl::Resource: 0x28 native ID3D12Resource*. */
static void v2_tagcheck(const uint8_t *g, uint32_t n, uint32_t e);
static void tagsizes(const uint8_t *g, uint32_t n) {
    static uint32_t last[2][5][2]; static LONG lines;
    static const char *const nm[5] = { "depth", "motion vectors", NULL, "colour in", "colour out" };
    uint32_t i, e = eye();
    if (g && e > 1 && e < 4 && v2_active) v2_tagcheck(g, n, e);
    if (!g || e > 1) return;
    for (i = 0; i < n && i < 8; i++, g += 0x40) {
        uint32_t ty = *(const uint32_t *)(g + 0x28); const uint8_t *res = *(const uint8_t *const *)(g + 0x20);
        if (ty > 4 || !nm[ty] || !res) continue;
        void **obj = *(void ***)(res + 0x28); if (!obj) continue;
        uint64_t d[8] = { 0 };
        ((void *(*)(void *, void *))((void **)*obj)[10])(obj, d); /* ID3D12Resource::GetDesc */
        uint32_t w = (uint32_t)d[2], hh = (uint32_t)d[3];
        if(cb58 && (ty==3 || ty==4)){
            if(ty==3) inputs58[e]=obj; else outputs58[e]=obj;
            tags58[e][ty-3]=g_fn;
        }
        if (ty == 0 && (LONG)e == v2aimE && v2_active) v2_depth_tag(res, w, hh);
        if (ty == 3 && v2_active) v2_clean_tag(e, res, w, hh);
        if (ty == 3 && vr_active()) { g_inW = (LONG)w; g_inH = (LONG)hh; }
        if (w == last[e][ty][0] && hh == last[e][ty][1]) continue;
        last[e][ty][0] = w; last[e][ty][1] = hh;
        if (lines++ < 60) logf_("texture eye %u %s: %ux%u", e, nm[ty], w, hh);
    }
}
static int h_tag(const void *f, const void *h, const void *g, uint32_t n, void *cmd) {
    tagsizes(g, n); VP t; return o_tag(f, vp(h, &t, eye()), g, n, cmd); }
static int h_eval(uint32_t feat, const void *f, const void **in, uint32_t n, void *cmd) {
    if (feat != 0 || !in || n == 0 || n > 8) return o_eval(feat, f, in, n, cmd);
    uint32_t e = eye(), i; const void *loc[8]; VP t[8];
    for (i = 0; i < n; i++)
        loc[i] = (in[i] && g_haveGuid && !memcmp((const uint8_t *)in[i] + 8, g_guid, 16)) ? vp(in[i], &t[i], e) : in[i];
    if (e && g_optSet && !(g_optSet & (1L << e))) { /* the game set its options before VR was running */
        VP o; uint8_t c[0x58]; int q = o_opt(vp(&g_lastVp, &o, e), opt_preset(g_lastOpt, c, e)); InterlockedOr(&g_optSet, 1L << e);
        logf_("options copied to eye %u -> %d", e, q);
    }
    if (e < (v2_active ? 8u : 2u) && (g_preNew & (1L << e)) && g_optSet) { /* another model was selected while the game is running */
        VP o; uint8_t c[0x58]; int q = o_opt(vp(&g_lastVp, &o, e), opt_preset(g_lastOpt, c, e)); InterlockedAnd(&g_preNew, ~(1L << e)); logf_("DLSS model %d for eye %u -> %d", v2_active && e < 2 ? (int)v2outer : g_preset, e, q);
    }
    int ts = g_fov && e < 2 && g_lastEv >= 2;
    if (ts) { EnterCriticalSection(&g_fcs); if (e == 0) eye_learn(t_z, 0); t_z = NULL; ts_mark(cmd, (int)e * 2); LeaveCriticalSection(&g_fcs); }
    Bridge58 bridge=cb58;
    int capture58=0;
    if(bridge && e<2 && tags58[e][0]==g_fn && tags58[e][1]==g_fn && inputs58[e] && outputs58[e]){
        uint64_t desc58[8]={0};
        void **obj58=(void**)outputs58[e];
        ((void *(*)(void *,void *))((void **)*obj58)[10])(obj58,desc58);
        if(llabs((LONG)desc58[2]-width58)<=8 && llabs((LONG)desc58[3]-height58)<=8)
            capture58=bridge(cmd,inputs58[e],outputs58[e],e,1);
        inputs58[e]=outputs58[e]=NULL;
    }
    if (v2_active) v2_clean(e, cmd);
    if (v2_active) v2_depth(e, cmd);
    int r = o_eval(feat, f, loc, n, cmd);
    if(capture58){
        bridge(cmd,NULL,NULL,e,0);
        if(!r)InterlockedOr(&good58,1L<<e);
    }
    { static int bad_; if (r && g_uq && vr_active()) { if (++bad_ == 10) { g_uqBad = 1; logf_("DLSS ultra quality: refused (%d), back to quality", r); } } else bad_ = 0; }
    if (ts) { EnterCriticalSection(&g_fcs); ts_mark(cmd, (int)e * 2 + 1); LeaveCriticalSection(&g_fcs); }
    if (e < 32) InterlockedOr(&g_usedIds, 1L << e);
    static LONG c; if (c < 6 || (r && c < 40)) { c++; logf_("slEvaluateFeature(DLSS) viewport %u -> %d", e, r); }
    if (vr_active()) { LONG k = InterlockedIncrement(&g_eye) - 1; if (v2_active) v2_idnote((uint32_t)k); }
    return r;
}
static int h_free(uint32_t feat, const void *h) {
    int r = o_free(feat, h);
    if (feat == 0 && h) { VP t; uint32_t e; LONG u = InterlockedExchange(&g_usedIds, 0); g_optSet &= 1;
        for (e = 1; e < 32; e++) if (u & (1L << e)) o_free(feat, vp(h, &t, e)); }
    return r;
}
static int h_getf(uint32_t feat, const char *name, void **fn) {
    int r = o_getf(feat, name, fn);
    if (r == 0 && fn && *fn && name && !strcmp(name, "slDLSSSetOptions") && *fn != (void *)h_opt) {
        o_opt = (PFN_opt)*fn; *fn = (void *)h_opt; logf_("hooked slDLSSSetOptions");
    }
    if (r == 0 && fn && *fn && name && !strcmp(name, "slDLSSGetOptimalSettings") && *fn != (void *)h_optimal) { o_optimal = (PFN_opt)*fn; *fn = (void *)h_optimal; }
    return r;
}

#include "v2.h"
static FARPROC(WINAPI *o_gpa)(HMODULE, LPCSTR);
static FARPROC WINAPI h_gpa(HMODULE m, LPCSTR name) {
    FARPROC p = o_gpa(m, name);
    if (!p || !g_dlss || (uintptr_t)name < 0x10000 || name[0] != 's' || name[1] != 'l') return p;
    DWORD le = GetLastError();
#define H(n, o, h, T) if (!strcmp(name, n)) { o = (T)p; p = (FARPROC)h; logf_("hooked %s", n); }
    H("slSetConstants", o_const, h_const, PFN_const)
    else H("slSetTagForFrame", o_tag, h_tag, PFN_tag)
    else H("slEvaluateFeature", o_eval, h_eval, PFN_eval)
    else H("slGetFeatureFunction", o_getf, h_getf, PFN_getf)
    else H("slFreeResources", o_free, h_free, PFN_free)
    SetLastError(le);
    return p;
}

static int patch_iat(void) {
    uint8_t *b = (uint8_t *)GetModuleHandleW(NULL);
    IMAGE_NT_HEADERS64 *nt = (void *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew);
    IMAGE_DATA_DIRECTORY dd = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dd.VirtualAddress) return 0;
    IMAGE_IMPORT_DESCRIPTOR *d = (void *)(b + dd.VirtualAddress);
    for (; d->Name; d++) {
        if (!d->OriginalFirstThunk) continue;
        IMAGE_THUNK_DATA64 *n = (void *)(b + d->OriginalFirstThunk), *a = (void *)(b + d->FirstThunk);
        for (; n->u1.AddressOfData; n++, a++) {
            if (n->u1.Ordinal & IMAGE_ORDINAL_FLAG64) continue;
            if (strcmp((char *)((IMAGE_IMPORT_BY_NAME *)(b + n->u1.AddressOfData))->Name, "GetProcAddress")) continue;
            DWORD old;
            if (!VirtualProtect(&a->u1.Function, 8, PAGE_READWRITE, &old)) return 0;
            o_gpa = (void *)a->u1.Function; a->u1.Function = (ULONGLONG)(uintptr_t)h_gpa;
            VirtualProtect(&a->u1.Function, 8, old, &old);
            return 1;
        }
    }
    return 0;
}

/* The game keeps the size of its "Converted Motion Vector Target" from the 2D view when it switches
 * to VR. Skip the "nothing changed" branch so the size always follows the render resolution:
 *   cmp byte [r14+2C8h], r15b / je skip / mov eax,[r14+238h] / xor edx,edx   -> je becomes nops */
static int patch_mvec(void) {
    static const uint8_t a[] = { 0x45, 0x38, 0xBE, 0xC8, 0x02, 0, 0, 0x0F, 0x84 }, z[] = { 0x41, 0x8B, 0x86, 0x38, 0x02, 0, 0, 0x33, 0xD2 };
    uint8_t *b = (uint8_t *)GetModuleHandleW(NULL), *hit = NULL; int n = 0, i;
    IMAGE_NT_HEADERS64 *nt = (void *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew);
    IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION(nt);
    for (i = 0; i < nt->FileHeader.NumberOfSections; i++, s++) {
        if (!(s->Characteristics & IMAGE_SCN_MEM_EXECUTE) || s->Misc.VirtualSize < 32) continue;
        uint8_t *p = b + s->VirtualAddress, *e = p + s->Misc.VirtualSize - 24;
        for (; p < e && (p = memchr(p, 0x45, e - p)); p++)
            if (!memcmp(p, a, sizeof a) && !memcmp(p + 13, z, sizeof z)) { hit = p; n++; }
    }
    if (n != 1) return -n - 1;
    DWORD old;
    if (!VirtualProtect(hit + 7, 6, PAGE_EXECUTE_READWRITE, &old)) return 0;
    memset(hit + 7, 0x90, 6);
    VirtualProtect(hit + 7, 6, old, &old); FlushInstructionCache(GetCurrentProcess(), hit + 7, 6);
    return 1;
}

/* Constructor of the game's OpenXR headset class: +0Dh = recentre x/z (on), +0Eh = recentre height (off).
 *   mov word [rcx+0Ch],100h / mov byte [rcx+0Eh],dl  ->  mov dword [rcx+0Ch],10100h / nop
 * (+0Fh is padding.) Runs before the game creates the object, as this DLL is a static import. */
static int patch_height(void) {
    static const uint8_t a[] = { 0x89,0x51,0x08, 0x66,0xC7,0x41,0x0C,0x00,0x01, 0x88,0x51,0x0E, 0x48,0x89,0x51,0x70 };
    static const uint8_t n9[] = { 0xC7,0x41,0x0C,0x00,0x01,0x01,0x00, 0x66,0x90 };
    uint8_t *b = (uint8_t *)GetModuleHandleW(NULL), *hit = NULL; int n = 0, i;
    IMAGE_NT_HEADERS64 *nt = (void *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew);
    IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION(nt);
    for (i = 0; i < nt->FileHeader.NumberOfSections; i++, s++) {
        if (!(s->Characteristics & IMAGE_SCN_MEM_EXECUTE) || s->Misc.VirtualSize < 32) continue;
        uint8_t *p = b + s->VirtualAddress, *e = p + s->Misc.VirtualSize - sizeof a;
        for (; p < e && (p = memchr(p, 0x89, e - p)); p++)
            if (!memcmp(p, a, sizeof a)) { hit = p; n++; }
    }
    if (n != 1) return -n - 1;
    DWORD old;
    if (!VirtualProtect(hit + 3, sizeof n9, PAGE_EXECUTE_READWRITE, &old)) return 0;
    memcpy(hit + 3, n9, sizeof n9);
    VirtualProtect(hit + 3, sizeof n9, old, &old); FlushInstructionCache(GetCurrentProcess(), hit + 3, sizeof n9);
    return 1;
}
/* Only logs what the game recentres to. XrReferenceSpaceCreateInfo: 10h type (2 = LOCAL), 24h position */
typedef XrResult (*PFN_refs)(XrHandle, const void *, XrHandle *);
EXPORT XrResult xrCreateReferenceSpace(XrHandle s, const void *info, XrHandle *space) {
    static PFN_refs f; if (!f) f = (PFN_refs)orig("xrCreateReferenceSpace");
    if (!f) return -2;
    XrResult r = f(s, info, space);
    if (r >= 0 && info && space && *(const int32_t *)((const uint8_t *)info + 0x10) == 1) find_hmd(s, space);
    if (info && *(const int32_t *)((const uint8_t *)info + 0x10) == 2) {
        const float *p = (const float *)((const uint8_t *)info + 0x24); static LONG n;
        if ((p[0] || p[1] || p[2]) && n++ < 50) logf_("recentred: x %.2f  height %.2f  z %.2f m  direction %.0f deg -> %d", p[0], p[1], p[2], 114.59156 * atan2(p[-3], p[-1]), r);
    }
    return r;
}

/* Called every frame: void f(shaderManager, uint8 all, uint8 async). Starts rewriting the shader archive
 * after 60 s with more than 128 new shaders (or 10 min with any). The writer holds the lock that every
 * shader lookup needs. Skip the check while driving; the counters stay, so it is made up for in a menu. */
typedef void (*PFN_save)(void *, uint8_t, uint8_t);
static PFN_save o_save;
static void h_save(void *m, uint8_t all, uint8_t async) {
    if (vr_active() && g_drive) { static LONG n; if (!n++) logf_("FreezeFix: saving of shaders postponed"); return; }
    o_save(m, all, async);
}
/* ---- PoolFix ----
 * The engine takes its render targets from a pool of memory blocks. If one single block had to be added in a frame, the
 * next frame throws the whole pool away (about 135 blocks) and builds it again, which takes 100 ms. When effects come and
 * go this repeats, in the worst case every other frame for seconds. The limit is raised from 0 to 32 new blocks per
 * frame; a few additional blocks are simply kept. The pool is still rebuilt when resolution or DLSS mode change. */
static int g_pool = 1;
static int patch_pool(void) {
    static const uint8_t p1[] = { 0x41,0x80,0xBF,0xA8,0,0,0,0,0x75 }, p2[] = { 0x41,0x83,0xBF,0x10,0x02,0,0,0,0x76 }, p3[] = { 0x49,0x8B,0xD6,0x49,0x8B,0xCF,0xE8 };
    uint8_t *b = (uint8_t *)GetModuleHandleW(NULL), *hit = NULL, *q, *e; DWORD old; int i;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew); IMAGE_SECTION_HEADER *sc = IMAGE_FIRST_SECTION(nt);
    for (i = 0; i < nt->FileHeader.NumberOfSections; i++, sc++) {
        if (!(sc->Characteristics & IMAGE_SCN_MEM_EXECUTE) || sc->Misc.VirtualSize < 64) continue;
        for (q = b + sc->VirtualAddress, e = q + sc->Misc.VirtualSize - 32; q < e; q++)
            if (*q == 0x41 && !memcmp(q, p1, 9) && !memcmp(q + 10, p2, 9) && !memcmp(q + 20, p3, 7)) { if (hit) return 0; hit = q + 17; }
    }
    if (!hit) return 0;
    if (!VirtualProtect(hit, 1, PAGE_EXECUTE_READWRITE, &old)) return 0;
    *hit = 32; VirtualProtect(hit, 1, old, &old); FlushInstructionCache(GetCurrentProcess(), hit, 1); return 1;
}
static int patch_freeze(void) {
    static const uint8_t a[] = { 0x40,0x53,0x55,0x56,0x48,0x83,0xEC,0x20,0x48,0x83,0x39,0x00,0x41,0x0F,0xB6,0xF0,0x0F,0xB6,0xEA,0x48,0x8B,0xD9,0x0F,0x84 };
    uint8_t *b = (uint8_t *)GetModuleHandleW(NULL), *hit = NULL; int n = 0, i;
    IMAGE_NT_HEADERS64 *nt = (void *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew);
    IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION(nt);
    for (i = 0; i < nt->FileHeader.NumberOfSections; i++, s++) {
        if (!(s->Characteristics & IMAGE_SCN_MEM_EXECUTE) || s->Misc.VirtualSize < 32) continue;
        uint8_t *p = b + s->VirtualAddress, *e = p + s->Misc.VirtualSize - sizeof a;
        for (; p < e && (p = memchr(p, a[0], e - p)); p++)
            if (!memcmp(p, a, sizeof a)) { hit = p; n++; }
    }
    if (n != 1) return -n - 1;
    uint8_t *t = VirtualAlloc(NULL, 64, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); DWORD old; void *q;
    if (!t) return 0;
    memcpy(t, hit, 16); t[16] = 0xFF; t[16 + 1] = 0x25; memset(t + 16 + 2, 0, 4); q = hit + 16; memcpy(t + 16 + 6, &q, 8);
    if (!VirtualProtect(t, 64, PAGE_EXECUTE_READ, &old)) return 0;
    o_save = (PFN_save)t;
    if (!VirtualProtect(hit, 16, PAGE_EXECUTE_READWRITE, &old)) return 0;
    hit[0] = 0xFF; hit[1] = 0x25; memset(hit + 2, 0, 4); q = (void *)h_save; memcpy(hit + 6, &q, 8); memset(hit + 14, 0x90, 16 - 14);
    VirtualProtect(hit, 16, old, &old); FlushInstructionCache(GetCurrentProcess(), hit, 16);
    return 1;
}

/* In VR the game shows its 16:9 menu centred in the monitor window (bars left and right on wider
 * windows) but maps the mouse over the whole window. Hook the function that turns window pixels into
 * 0..1 and undo the bars:  bool f(this, window, dx, dy, x, y, float *ox, float *oy)  (oy counts upwards) */
typedef uint8_t (*PFN_mouse)(void *, uint32_t, int, int, int, int, float *, float *);
static PFN_mouse o_mouse;
static uint8_t h_mouse(void *self, uint32_t win, int dx, int dy, int x, int y, float *ox, float *oy) {
    static float W, H; static LONG once;
    uint8_t ok = o_mouse(self, win, dx, dy, x, y, ox, oy);
    if (!ok || !ox || !oy || ((uint8_t *)self)[0x6a]) return ok;       /* 0x6a: relative mode */
    if (x > 0 && *ox > 0) W = x / *ox;
    if (y > 0 && *oy < 1) H = y / (1 - *oy);
    if (W < 1 || H < 1 || !vr_active()) return ok;
    float s = (16.0f / 9.0f) / (W / H);
    if (s >= 0.999f) return ok;
    float v = (*ox - (1 - s) * 0.5f) / s;
    *ox = v < 0 ? 0 : v > 1 ? 1 : v;
    if (!once++) logf_("MouseFix: window %.0fx%.0f, menu width %.1f %%", W, H, s * 100);
    return ok;
}
static int patch_mouse(void) {
    static const uint8_t a[] = { 0x48,0x89,0x5C,0x24,0x08, 0x48,0x89,0x74,0x24,0x10, 0x57, 0x48,0x83,0xEC,0x30,
                                 0x48,0x8B,0xD9, 0x41,0x8B,0xF9, 0x8B,0xCA, 0x41,0x8B,0xF0, 0xE8 }, z[] = { 0x80,0x7B,0x6A,0x00 };
    uint8_t *b = (uint8_t *)GetModuleHandleW(NULL), *hit = NULL; int n = 0, i;
    IMAGE_NT_HEADERS64 *nt = (void *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew);
    IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION(nt);
    for (i = 0; i < nt->FileHeader.NumberOfSections; i++, s++) {
        if (!(s->Characteristics & IMAGE_SCN_MEM_EXECUTE) || s->Misc.VirtualSize < 128) continue;
        uint8_t *p = b + s->VirtualAddress, *e = p + s->Misc.VirtualSize - 80;
        for (; p < e && (p = memchr(p, 0x48, e - p)); p++)
            if (!memcmp(p, a, sizeof a) && !memcmp(p + 0x3a, z, sizeof z)) { hit = p; n++; }
    }
    if (n != 1) return -n - 1;
    uint8_t *t = VirtualAlloc(NULL, 64, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); DWORD old; void *q;
    if (!t) return 0;
    memcpy(t, hit, 15); t[15] = 0xFF; t[16] = 0x25; memset(t + 17, 0, 4); q = hit + 15; memcpy(t + 21, &q, 8);
    if (!VirtualProtect(t, 64, PAGE_EXECUTE_READ, &old)) return 0;
    o_mouse = (PFN_mouse)t;
    if (!VirtualProtect(hit, 15, PAGE_EXECUTE_READWRITE, &old)) return 0;
    hit[0] = 0xFF; hit[1] = 0x25; memset(hit + 2, 0, 4); q = (void *)h_mouse; memcpy(hit + 6, &q, 8); hit[14] = 0x90;
    VirtualProtect(hit, 15, old, &old); FlushInstructionCache(GetCurrentProcess(), hit, 15);
    return 1;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD why, LPVOID r) {
    (void)r;
    if (why == DLL_PROCESS_DETACH) { if (TryEnterCriticalSection(&g_cs)) { LeaveCriticalSection(&g_cs); log_flush(); } }
    if (why == DLL_PROCESS_ATTACH) {
        g_self = h; DisableThreadLibraryCalls(h); InitializeCriticalSection(&g_cs); InitializeCriticalSection(&g_fcs);
        LARGE_INTEGER f; QueryPerformanceFrequency(&f); g_freq = f.QuadPart;
        GetModuleFileNameW(h, g_dir, MAX_PATH);
        wchar_t *s = wcsrchr(g_dir, L'\\'); if (s) s[1] = 0;
        wchar_t p[MAX_PATH + 40];
        swprintf(p, MAX_PATH + 40, L"%lspmr_vr_fix.ini", g_dir);
        g_srgb = GetPrivateProfileIntW(L"Fix", L"SrgbFix", 1, p);
        g_dlss = GetPrivateProfileIntW(L"Fix", L"DlssPerEye", 1, p);
        g_preset = GetPrivateProfileIntW(L"Fix", L"DlssPreset", 0, p); if (g_preset < 0 || g_preset > 15) g_preset = 0;
        g_height = GetPrivateProfileIntW(L"Fix", L"HeightFix", 1, p);
        g_freeze = GetPrivateProfileIntW(L"Fix", L"FreezeFix", 1, p);
        g_pool = GetPrivateProfileIntW(L"Fix", L"PoolFix", 1, p);
        g_pump = GetPrivateProfileIntW(L"Fix", L"PumpFix", 1, p); 
        g_yaw = GetPrivateProfileIntW(L"Fix", L"CenterFix", 1, p);
        g_tilt = GetPrivateProfileIntW(L"Fix", L"TiltReset", 0, p);
        g_center = GetPrivateProfileIntW(L"Fix", L"AutoCenter", 1, p);
        g_mvec = GetPrivateProfileIntW(L"Fix", L"MvecFix", 1, p);
        g_mouse = GetPrivateProfileIntW(L"Fix", L"MouseFix", 1, p);
        g_fov = GetPrivateProfileIntW(L"Fix", L"FoveatedMenu", 1, p); /* 0 = nothing of this part is installed */
        g_fovOn = GetPrivateProfileIntW(L"Fix", L"Foveated", 0, p) != 0;
        g_fovEye = GetPrivateProfileIntW(L"Fix", L"FoveatedEyeTracking", 1, p);
        g_fovDiag = GetPrivateProfileIntW(L"Fix", L"FoveatedDiag", 0, p); wcscpy(g_ini, p); ini_zones();
        g_dlss_mode = GetPrivateProfileIntW(L"Fix", L"Dlss", 0, p); if (g_dlss_mode < 0 || g_dlss_mode >= DL_N) g_dlss_mode = 0;
        wchar_t run59[16]={0};
        DWORD n59=GetEnvironmentVariableW(L"PMR_LOCAL_TEST59",run59,16);
        if(n59==1 && (run59[0]==L'K'||run59[0]==L'F')){
            standalone59=1;g_dlss_mode=DL_OFF;g_preset=run59[0]==L'K'?11:6;
            g_fovOn=1;g_fovEye=1;g_fovTest=0;g_rings=0;
        }
        { wchar_t e[8] = {0}; if (GetEnvironmentVariableW(L"PMR_QUADVIEWS_V2", e, 8) == 1 && e[0] == L'1') { v2_active = 1; g_fovEye = 1; g_fov = 0; g_fovOn = 0; g_dlss_mode = DL_OFF; g_preset = 11; standalone59 = 0; } }
        swprintf(p, MAX_PATH + 40, L"%lspmr_vr_fix.log", g_dir);
        g_log = _wfopen(p, L"w"); key_read(g_ini);
        int ok = g_dlss ? patch_iat() : 0;
        int mv = g_mvec ? patch_mvec() : 0;
        { int hf = g_height ? patch_height() : 0;
          if (g_height && hf != 1) bad("HeightFix");
          logf_("HeightFix: %s", !g_height ? "off" : hf == 1 ? "active" : "NOT applied (code not found, different game version?)"); }
        { int ff = g_freeze ? patch_freeze() : 0;
          if (g_freeze && ff != 1) bad("FreezeFix");
          logf_("FreezeFix: %s", !g_freeze ? "off" : ff == 1 ? "active" : "NOT applied (code not found, different game version?)"); }
        { int pf = g_pool ? patch_pool() : 0; if (g_pool && !pf) bad("PoolFix");
          logf_("PoolFix: %s", !g_pool ? "off" : pf ? "active" : "NOT applied (code not found, different game version?)"); }
        { int pf = g_pump ? patch_import("USER32.dll", "PeekMessageW", (void *)h_peek, (void **)&o_peek) : 0;
          if (g_pump && !pf) bad("PumpFix");
          logf_("PumpFix: %s", !g_pump ? "off" : pf ? "active" : "NOT applied (function not found, different game version?)"); }
        if (g_mvec && mv != 1) bad("MvecFix");
        logf_("MvecFix: %s", !g_mvec ? "off" : mv == 1 ? "active" : "NOT applied (code not found, different game version?)");
        int mo = g_mouse ? patch_mouse() : 0;
        if (g_mouse && mo != 1) bad("MouseFix");
        logf_("MouseFix: %s", !g_mouse ? "off" : mo == 1 ? "active" : "NOT applied (code not found, different game version?)");
        g_dlOk = find_dlss(); if (!g_dlOk) bad("DLSS mode"); logf_("DLSS mode: %s, set to %d", g_dlOk ? "available" : "NOT available (code not found, different game version?)", g_dlss_mode);
        { int fv = g_fov || v2_active ? patch_fov() : 0; if (g_fov && fv != 1) bad("Foveated rendering"); g_fovOk = fv == 1;
          logf_("Foveated: %s", fv == 1 ? g_fovOn ? "switched on" : "switched off, Ctrl and the panel key open the settings while driving" : fv ? "NOT applied (code not found, different game version?)" : "off"); }
        if (v2_active) { V.on = 1; int v = v2_init(); if (!v) v2_active = 0; logf_("Quad Views V2 stage 1: %s", v ? "active" : "NOT active, different game version"); }
        armed58=ok && g_dlOk && mv==1;
        if(standalone59)logf_("PMR59 start TAA model %d automatic available=%d",g_preset,armed58);
        logf_("PMR VR Fix 1.2 + PMR58 | SrgbFix=%d DlssPerEye=%d DlssPreset=%d (GetProcAddress hook %s)", g_srgb, g_dlss, g_preset, ok ? "ok" : "off");
    }
    return TRUE;
}

#include "exports.h"
