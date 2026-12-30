/* Stufe 2: Eye-Tracking mit Ruhezone, weicher Rand, Zeitmesser des Spiels, Einstellungen zur Laufzeit */
static int v2pics; /* quadviews.ini: Pictures=1 speichert je Phase Bilder */ static wchar_t v2ini[MAX_PATH]; static FILETIME v2iniT;
static int v2_get(const wchar_t *k, int d, int lo, int hi) { int v = GetPrivateProfileIntW(L"QuadViews", k, d, v2ini); return v < lo ? lo : v > hi ? hi : v; }
static void v2_settings(void); static int v2_grade(ID3D12Resource **foc, ID3D12Resource **per);
static volatile LONG v2round; /* CornerRadius: 0 eckig bis 100 ganz rund */
static volatile LONG v2rim, v2rimOn = 1; /* EdgeSaving: fast durchsichtiger Rand des Fokusbilds wird groeber eingefaerbt, auch bei eckigem Feld */
static volatile LONG v2mark; /* HighlightFocus: 0 aus, 1 Magenta, 2 Rot, 3 Gruen */
static void v2_live(void) { v2_settings(); InterlockedExchange(&v2round, v2_get(L"CornerRadius", 0, 0, 100)); { LONG m = v2_get(L"HighlightFocus", 0, 0, 3); if (InterlockedExchange(&v2mark, m) != m) logf_("V2: focus highlight %s", m == 1 ? "magenta" : m == 2 ? "red" : m == 3 ? "green" : "off"); } InterlockedExchange(&v2rimOn, v2_get(L"EdgeSaving", 1, 0, 1)); V.dz10 = v2_get(L"DeadZoneTenths", 15, 0, 150); V.edge = v2_get(L"SoftEdge", 20, 0, 40); }
static void v2_ini(void) {
    if (!GetEnvironmentVariableW(L"PMR_QUADVIEWS_INI", v2ini, MAX_PATH)) wcscpy(v2ini, g_ini);
    V.fw = v2_get(L"FocusWidth", 25, 15, 80); V.fh = v2_get(L"FocusHeight", 23, 15, 80); V.out = v2_get(L"Outside", 0, 0, 60); if (V.out < 12) V.out = 0; V.dens = v2_get(L"FocusDensity", 100, 60, 150); v2pics = v2_get(L"Pictures", 0, 0, 1); v2_live();
    WIN32_FILE_ATTRIBUTE_DATA a; if (GetFileAttributesExW(v2ini, GetFileExInfoStandard, &a)) v2iniT = a.ftLastWriteTime;
    if (V.out || V.dens != 100) logf_("V2 settings: outside %d %%, focus density %d %%", V.out, V.dens);
    logf_("V2 settings: focus %d x %d %%, dead zone %.1f deg, soft edge %d %%, corner radius %ld %%", V.fw, V.fh, V.dz10 / 10., V.edge, v2round);
}
static volatile LONG v2eyeOff;
static void v2_keys(void) { /* Protokoll-Faden, alle 250 ms. Strg+Bild auf/ab: Ruhezone, Strg+Pos1: Eye-Tracking an/aus */
    WIN32_FILE_ATTRIBUTE_DATA a; if (GetFileAttributesExW(v2ini, GetFileExInfoStandard, &a) && CompareFileTime(&a.ftLastWriteTime, &v2iniT)) { v2iniT = a.ftLastWriteTime; v2_live(); logf_("V2 settings: dead zone %.1f deg, soft edge %d %%, corner radius %ld %%", V.dz10 / 10., V.edge, v2round); }
    DWORD pid = 0; GetWindowThreadProcessId(GetForegroundWindow(), &pid); int up = GetAsyncKeyState(VK_PRIOR) & 1, dn = GetAsyncKeyState(VK_NEXT) & 1, hm = GetAsyncKeyState(VK_HOME) & 1;
    if (pid != GetCurrentProcessId() || !(GetAsyncKeyState(VK_CONTROL) & 0x8000)) return;
    if (up || dn) {
        int v = V.dz10 + (up ? 5 : -5); wchar_t b[16]; v = v < 0 ? 0 : v > 150 ? 150 : v; V.dz10 = v; swprintf(b, 16, L"%d", v); WritePrivateProfileStringW(L"QuadViews", L"DeadZoneTenths", b, v2ini);
        if (GetFileAttributesExW(v2ini, GetFileExInfoStandard, &a)) v2iniT = a.ftLastWriteTime; logf_("V2: dead zone %.1f deg", v / 10.); Beep(up ? 1200 : 500, 70);
    }
    if (hm) { v2eyeOff = !v2eyeOff; logf_("V2: eye tracking %s by key", v2eyeOff ? "off" : "on"); Beep(v2eyeOff ? 400 : 1000, 150); }
}

/* Blick: der Ausschnitt bleibt liegen, solange der Blick innerhalb der Ruhezone bleibt, und springt sonst zur neuen Stelle. */
static float v2c[3] = { 0, 0, -1 }; static int v2moves, v2gazeN, v2gazeLost, v2gazeFroz, v2frozen; static volatile LONG v2frozBeep;
static int v2_froz(const float *g, LONG64 t) { /* Pimax liefert nach einem Aussetzer manchmal gueltige, aber stehende Blickdaten. Ein echtes Auge zittert immer: 3 s ohne 0,006 Grad Bewegung = steht */
    static float r[3]; static LONG64 t0, tb; if (!t0 || fabsf(g[0] - r[0]) > 1e-4f || fabsf(g[1] - r[1]) > 1e-4f || fabsf(g[2] - r[2]) > 1e-4f) { memcpy(r, g, sizeof r); t0 = t; if (v2frozen) logf_("V2: eye tracking moves again"); return v2frozen = 0; }
    if (t - t0 < 3 * g_freq) return v2frozen; if (!v2frozen || t - tb > 30 * g_freq) { if (!v2frozen) logf_("V2: eye tracking stands still, focus in the middle"); tb = t; InterlockedExchange(&v2frozBeep, 1); } return v2frozen = 1;
}
static LONG64 v2lostT; static int v2held; /* Blick weg: Fokus bleibt noch 2 s liegen, erst dann Mitte */
static LONG64 v2jump; /* letzter grosser Blicksprung */
static void v2_gaze(float *out) {
    static const float mid[3] = { 0, 0, -1 }; int ok = V.eye && !v2eyeOff && g_gazeOk; float g[3], l; if (ok && v2_froz(g_gaze, now())) { ok = 0; v2gazeFroz++; }
    if (V.eye && !v2eyeOff) { v2gazeN++; if (!ok) v2gazeLost++; }
    if (ok || !V.eye || v2eyeOff || v2frozen) v2lostT = 0; else { LONG64 t = now(); if (!v2lostT) v2lostT = t; if (t - v2lostT < 2 * g_freq) { v2held++; memcpy(out, v2c, sizeof v2c); return; } }
    memcpy(g, ok ? g_gaze : mid, sizeof g); l = sqrtf(g[0] * g[0] + g[1] * g[1] + g[2] * g[2]);
    if (l > .5f && g[2] < -.2f) { int i; for (i = 0; i < 3; i++) g[i] /= l; float d = g[0] * v2c[0] + g[1] * v2c[1] + g[2] * v2c[2]; if (d < cosf((ok ? V.dz10 : 0) / 10.f / 57.29578f)) { if (d < .99756f) v2jump = now(); memcpy(v2c, g, sizeof g); v2moves++; } }
    memcpy(out, v2c, sizeof v2c);
}

/* ---------- weicher Rand: das Fokusbild wird zum Rand hin durchsichtig, die Brillensoftware blendet es ueber die Umgebung.
 * Pimax mischt sRGB-Zahlenwerte und beachtet UNPREMULTIPLIED nicht (Befund aus Sim-QVFR, focus_layer_alpha 7; bestaetigt durch die Laeufe 9 und 10: heller Rahmen). ---------- */
#include "v2vs.h"
#include "v2ps.h"
#include "v2hl.h"
#define V2_INSET 4
#define V2_F 6
static struct { int st; ID3D12Device *dv; ID3D12RootSignature *rs; ID3D12PipelineState *ps[2], *hl[2]; ID3D12DescriptorHeap *rtv; UINT inc; ID3D12CommandAllocator *al[V2_F]; ID3D12GraphicsCommandList *cl[V2_F]; ID3D12Fence *fe; uint64_t v, need[V2_F]; } F2;
static int v2_mix_init(void) {
    int i; if (!g_queue || FAILED(ID3D12CommandQueue_GetDevice(g_queue, &IID_ID3D12Device, (void **)&F2.dv))) return -1;
    HMODULE d3 = GetModuleHandleW(L"d3d12.dll"); if (!d3) d3 = LoadLibraryW(L"d3d12.dll");
    PFN_D3D12_SERIALIZE_ROOT_SIGNATURE ser = (PFN_D3D12_SERIALIZE_ROOT_SIGNATURE)GetProcAddress(d3, "D3D12SerializeRootSignature"); if (!ser) return -1;
    D3D12_ROOT_PARAMETER p = { .ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, .Constants = { 0, 0, 8 }, .ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL }; D3D12_ROOT_SIGNATURE_DESC rd = { 1, &p };
    ID3DBlob *b = NULL, *e = NULL; if (FAILED(ser(&rd, D3D_ROOT_SIGNATURE_VERSION_1, &b, &e))) return -1;
    HRESULT r = ID3D12Device_CreateRootSignature(F2.dv, 0, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), &IID_ID3D12RootSignature, (void **)&F2.rs); ID3D10Blob_Release(b); if (FAILED(r)) return -1;
    D3D12_GRAPHICS_PIPELINE_STATE_DESC g = { 0 }; g.pRootSignature = F2.rs; g.VS.pShaderBytecode = v2vs; g.VS.BytecodeLength = sizeof v2vs; g.PS.pShaderBytecode = v2ps; g.PS.BytecodeLength = sizeof v2ps;
    D3D12_RENDER_TARGET_BLEND_DESC bl = { TRUE, FALSE, D3D12_BLEND_ZERO, D3D12_BLEND_SRC_COLOR, D3D12_BLEND_OP_ADD, D3D12_BLEND_ONE, D3D12_BLEND_ZERO, D3D12_BLEND_OP_ADD, D3D12_LOGIC_OP_NOOP, D3D12_COLOR_WRITE_ENABLE_ALL }; g.BlendState.RenderTarget[0] = bl; g.SampleMask = ~0u;
    g.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID; g.RasterizerState.CullMode = D3D12_CULL_MODE_NONE; g.RasterizerState.DepthClipEnable = TRUE; g.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE; g.NumRenderTargets = 1; g.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB; g.SampleDesc.Count = 1;
    for (i = 0; i < 2; i++) { g.RTVFormats[0] = i ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM; if (FAILED(ID3D12Device_CreateGraphicsPipelineState(F2.dv, &g, &IID_ID3D12PipelineState, (void **)&F2.ps[i]))) return -1; }
    g.PS.pShaderBytecode = v2hl; g.PS.BytecodeLength = sizeof v2hl; D3D12_RENDER_TARGET_BLEND_DESC bm = { TRUE, FALSE, D3D12_BLEND_ONE, D3D12_BLEND_INV_SRC_ALPHA, D3D12_BLEND_OP_ADD, D3D12_BLEND_ONE, D3D12_BLEND_INV_SRC_ALPHA, D3D12_BLEND_OP_ADD, D3D12_LOGIC_OP_NOOP, D3D12_COLOR_WRITE_ENABLE_ALL }; g.BlendState.RenderTarget[0] = bm;
    for (i = 0; i < 2; i++) { g.RTVFormats[0] = i ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM; if (FAILED(ID3D12Device_CreateGraphicsPipelineState(F2.dv, &g, &IID_ID3D12PipelineState, (void **)&F2.hl[i]))) return -1; }
    D3D12_DESCRIPTOR_HEAP_DESC h = { D3D12_DESCRIPTOR_HEAP_TYPE_RTV, V2_F * 2, 0, 0 };
    if (FAILED(ID3D12Device_CreateDescriptorHeap(F2.dv, &h, &IID_ID3D12DescriptorHeap, (void **)&F2.rtv)) || FAILED(ID3D12Device_CreateFence(F2.dv, 0, 0, &IID_ID3D12Fence, (void **)&F2.fe))) return -1;
    F2.inc = ID3D12Device_GetDescriptorHandleIncrementSize(F2.dv, D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    for (i = 0; i < V2_F; i++) { if (FAILED(ID3D12Device_CreateCommandAllocator(F2.dv, D3D12_COMMAND_LIST_TYPE_DIRECT, &IID_ID3D12CommandAllocator, (void **)&F2.al[i])) || FAILED(ID3D12Device_CreateCommandList(F2.dv, 0, D3D12_COMMAND_LIST_TYPE_DIRECT, F2.al[i], F2.ps[0], &IID_ID3D12GraphicsCommandList, (void **)&F2.cl[i])) || FAILED(ID3D12GraphicsCommandList_Close(F2.cl[i]))) return -1; }
    return 1;
}
static void v2_fade_images(int i) { int k; for (k = 0; k < v2nfmt; k++) if (v2fmt[k].sc == V2M(V.sc[i], 0x28, XrHandle (*)(void *))(V.sc[i])) V.fade = v2fmt[k].fmt == 29 && v2fmt[k].samples == 1; }
static D3D12_CPU_DESCRIPTOR_HANDLE v2_cpu(ID3D12DescriptorHeap *h, UINT i, UINT inc) { D3D12_CPU_DESCRIPTOR_HANDLE r; ((void (STDMETHODCALLTYPE *)(ID3D12DescriptorHeap *, D3D12_CPU_DESCRIPTOR_HANDLE *))h->lpVtbl->GetCPUDescriptorHandleForHeapStart)(h, &r); r.ptr += (SIZE_T)i * inc; return r; }
static int v2pimax = -1; /* 1: Laufzeit mischt sRGB-Zahlenwerte (Pimax), 0: lineares Licht wie im OpenXR-Standard */
static int v2_is_pimax(const char *n) { char l[128]; int i; for (i = 0; i < 127 && n[i]; i++) l[i] = (char)tolower((unsigned char)n[i]); l[i] = 0; return strstr(l, "pimax") != NULL; }
static void v2_runtime(void) {
    struct { int32_t type; void *next; uint64_t ver; char name[128]; } p = { 32 }; if (v2pimax >= 0) return; v2pimax = 1; XF((XrHandle, void *), xrGetInstanceProperties);
    if (!p_xrGetInstanceProperties || !g_inst || p_xrGetInstanceProperties(g_inst, &p) < 0) { logf_("V2: headset software unknown, blending as for Pimax"); return; }
    p.name[127] = 0; v2pimax = v2_is_pimax(p.name); logf_("V2: headset software \"%s\", blending %s", p.name, v2pimax ? "for Pimax" : "as in the OpenXR standard");
}
static int v2_shot_copy(ID3D12GraphicsCommandList *c, ID3D12Resource **foc, ID3D12Resource **per, uint32_t w, uint32_t h); static void v2_shot_go(uint64_t need);
static void v2_blink_copy(ID3D12GraphicsCommandList *c, ID3D12Resource **foc, ID3D12Resource **per, uint32_t w, uint32_t h, DXGI_FORMAT vf); static void v2_blink_go(uint64_t need);
static int v2_mix(ID3D12Resource **foc, ID3D12Resource **per, uint32_t w, uint32_t h, float edge) { /* foc: Fokusbilder, per: Umgebungsbilder (nur fuer Bilder zum Nachsehen). Alle im Zustand RENDER_TARGET und danach wieder. */
    int k, i; if (!F2.st) { F2.st = v2_mix_init(); logf_("V2: soft edge %s", F2.st > 0 ? "ready" : "NOT possible"); } if (F2.st < 0) return 0;
    uint64_t done = ID3D12Fence_GetCompletedValue(F2.fe); for (k = 0; k < V2_F; k++) if (F2.need[k] <= done) break; if (k == V2_F) return 0;
    D3D12_RESOURCE_DESC rd; ((D3D12_RESOURCE_DESC *(STDMETHODCALLTYPE *)(ID3D12Resource *, D3D12_RESOURCE_DESC *))foc[0]->lpVtbl->GetDesc)(foc[0], &rd); v2_runtime(); int srgb = !v2pimax || rd.Format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB; { static LONG o; if (!o++) logf_("V2: soft edge on image format %u", rd.Format); }
    ID3D12GraphicsCommandList *c = F2.cl[k]; if (FAILED(ID3D12CommandAllocator_Reset(F2.al[k])) || FAILED(ID3D12GraphicsCommandList_Reset(c, F2.al[k], F2.ps[srgb]))) return 0;
    int same = !V.pw || (V.pw == w && V.ph == h); if (same) v2_blink_copy(c, foc, per, w, h, srgb ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM); ID3D12GraphicsCommandList_SetPipelineState(c, F2.ps[srgb]);
    D3D12_VIEWPORT vp_ = { 0, 0, (float)w, (float)h, 0, 1 }; D3D12_RECT sr = { 0, 0, (LONG)w, (LONG)h }; LONG mk = v2mark; float q[8] = { (float)w, (float)h, edge, srgb && v2pimax ? 2.2f : 1.f, v2round / 100.f, mk == 1 || mk == 2, mk == 3, mk == 1 };
    ID3D12GraphicsCommandList_SetGraphicsRootSignature(c, F2.rs); ID3D12GraphicsCommandList_RSSetViewports(c, 1, &vp_); ID3D12GraphicsCommandList_RSSetScissorRects(c, 1, &sr); ID3D12GraphicsCommandList_IASetPrimitiveTopology(c, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST); ID3D12GraphicsCommandList_SetGraphicsRoot32BitConstants(c, 0, 8, q, 0);
    for (i = 0; i < 2; i++) {
        if (mk) ID3D12GraphicsCommandList_SetPipelineState(c, F2.ps[srgb]); D3D12_CPU_DESCRIPTOR_HANDLE r = v2_cpu(F2.rtv, k * 2 + i, F2.inc); D3D12_RENDER_TARGET_VIEW_DESC vd = { srgb ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RTV_DIMENSION_TEXTURE2D };
        ID3D12Device_CreateRenderTargetView(F2.dv, foc[i], &vd, r); ID3D12GraphicsCommandList_OMSetRenderTargets(c, 1, &r, FALSE, NULL); ID3D12GraphicsCommandList_DrawInstanced(c, 3, 1, 0, 0); if (mk) { ID3D12GraphicsCommandList_SetPipelineState(c, F2.hl[srgb]); ID3D12GraphicsCommandList_DrawInstanced(c, 3, 1, 0, 0); }
    }
    int shot = same && v2_shot_copy(c, foc, per, w, h);
    if (FAILED(ID3D12GraphicsCommandList_Close(c))) { F2.st = -1; return 0; }
    ID3D12CommandList *l = (ID3D12CommandList *)c; ID3D12CommandQueue_ExecuteCommandLists(g_queue, 1, &l); F2.need[k] = ++F2.v; ID3D12CommandQueue_Signal(g_queue, F2.fe, F2.v); if (same) v2_blink_go(F2.v); if (shot) v2_shot_go(F2.v); return 1;
}
static ID3D12Resource *v2_image(uint8_t *s) { /* aktuelles Bild, nur wenn Klasse und Zustand stimmen */
    uint8_t *im = *(uint8_t **)(s + 0x38), *tx = V2M(s, 0x30, uint8_t *(*)(void *))(s); uint32_t ix = *(uint32_t *)(s + 0x30); size_t n = im ? (size_t)(*(uint8_t **)(s + 0x40) - im) / 0x18 : 0;
    if (!tx || ix >= n || *(uint8_t **)tx != V.base + 0x251B3B0) return NULL; const uint32_t *state = *(uint32_t **)(tx + 0x78); ID3D12Resource *t = *(ID3D12Resource **)(im + ix * 0x18 + 0x10);
    if (!t || !state || *state != D3D12_RESOURCE_STATE_RENDER_TARGET) { static LONG c; if (c++ < 5) logf_("V2: soft edge skipped, image state %u", state ? *state : ~0u); return NULL; }
    D3D12_RESOURCE_DESC d; ((D3D12_RESOURCE_DESC *(STDMETHODCALLTYPE *)(ID3D12Resource *, D3D12_RESOURCE_DESC *))t->lpVtbl->GetDesc)(t, &d); if (d.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE) { static LONG c; if (c++ < 2) logf_("V2: soft edge not possible, images cannot be read"); return NULL; }
    return t;
}
#include "v2j.h"
static void v2_place(const float *a, const float *f, float *m) { /* Winkel links, rechts, oben, unten */
    float l = tanf(a[0]), r = tanf(a[1]), u = tanf(a[2]), d = tanf(a[3]); m[0] = (tanf(f[0]) - l) / (r - l); m[1] = (u - tanf(f[2])) / (u - d); m[2] = (tanf(f[1]) - tanf(f[0])) / (r - l); m[3] = (tanf(f[2]) - tanf(f[3])) / (u - d);
}
static int v2_soft(void) { /* alle Bilder sind fertig beauftragt und noch nicht freigegeben */
    ID3D12Resource *f[2], *p[2]; int i; if (!V.fade || !v2sh[0x40] || !v2sh[0x41]) return 0;
    for (i = 0; i < 2; i++) { if (!V.eyeW[i] || !(f[i] = v2_image(V.sc[i])) || !(p[i] = v2_image(V.eyeW[i]))) return 0; }
    v2_grade(f, p);
    return v2_mix(f, p, V.w, V.h, (V.edge < 3 ? 3 : V.edge) / 100.f);
}
EXPORT XrResult xrReleaseSwapchainImage(XrHandle sc, const void *info) {
    XF((XrHandle, const void *), xrReleaseSwapchainImage); if (!p_xrReleaseSwapchainImage) return -2;
    if (V.ok && V.acq && !V.mixed && V.eyeW[0] && V.eyeW[1] && (sc == V2M(V.eyeW[0], 0x28, XrHandle (*)(void *))(V.eyeW[0]) || sc == V2M(V.eyeW[1], 0x28, XrHandle (*)(void *))(V.eyeW[1]))) { V.mixed = 1; V.alpha = v2_soft() ? 2 : 0; }
    return p_xrReleaseSwapchainImage(sc, info);
}

/* ---------- Zeitmesser des Spiels: 66 Arbeitsschritte, je 278h Bytes, Verlauf der letzten 128 Bilder ab +10h ---------- */
#define V2_PROF 0x2CD3240u
static int v2profOn;
static struct { double s[66]; uint32_t n[66], last, skip; double bs, lo, hi; int bn; } v2pa; /* Mittel ueber den ganzen Abschnitt; lo, hi: kleinster und groesster 5-Sekunden-Block */
static int v2test; static void v2_prof(int on) { v2profOn = on; memset(&v2pa, 0, sizeof v2pa); v2pa.skip = v2test ? 432 : 60; } /* im Testlauf 6 s warten, bis das Spiel umgestellt ist */
static void v2_prof_add(const uint8_t *p) { /* je Bild einmal: der fertige Wert von vor 20 Bildern */
    uint32_t cur = *(const uint32_t *)(p + 0xAEBC); double t = 0; int i; if (!cur || cur == v2pa.last) return; v2pa.last = cur; if (v2pa.skip) { v2pa.skip--; return; }
    for (i = 0; i < 66; i++) { uint32_t r = *(const uint32_t *)(p + i * 0x278 + 0x10 + 4 * ((cur - 20) & 127)); if (r >= 0x7FFFFFFF) continue; v2pa.s[i] += r; v2pa.n[i]++; if (!i) t = r; } /* Bloecke: Schritt 0 = ganzes Bild; die Ebene (+214h) ist hier im Spiel noch nicht gesetzt */
    v2pa.bs += t; if (++v2pa.bn == 360) { t = v2pa.bs / 360; if (!v2pa.lo || t < v2pa.lo) v2pa.lo = t; if (t > v2pa.hi) v2pa.hi = t; v2pa.bs = 0; v2pa.bn = 0; }
}
static void v2_prof_tick(void) { /* das Spiel misst, solange jemand liest; hoechstens 256 Marken je Bild, daher ohne die vielen MDI-Schritte */
    static int thin, seen; uint8_t *p = V.base ? V.base + V2_PROF : NULL; int i; uint32_t s, n = 0; if (!p || !v2profOn || !*(void **)(p + 0x278)) return;
    if (!thin) { for (i = 0; i < 66 && (i < 61 || !*(uint32_t *)(p + i * 0x278 + 0x21C)); i++) ; if (i == 66) { thin = 1; for (i = 61; i < 66; i++) *(void **)(p + i * 0x278) = NULL; } }
    s = *(uint32_t *)(p + 0xAEB8); if (thin && s < 3 && ++seen == 200) { for (i = 0; i < 66; i++) n += *(uint32_t *)(p + i * 0x278 + 0x268 + 4 * s); logf_("V2 game timer: %u marks per frame (limit 256)", n * 2); }
    v2_prof_add(p);
    *(uint32_t *)(p + 0xAEC0) = *(uint32_t *)(p + 0xAEBC);
}
static void v2_prof_report(void) {
    uint8_t *p = V.base ? V.base + V2_PROF : NULL; if (!p || !*(void **)(p + 0x278) || !*(uint32_t *)(p + 0xAEBC)) return;
    uint32_t cur = *(uint32_t *)(p + 0xAEBC) & 127; double m[66], sum = 0, unit; int i, k, n; char line[900]; int len = 0;
    for (i = 0; i < 66; i++) { const uint32_t *r = (uint32_t *)(p + i * 0x278 + 0x10); double s = 0; n = 0; for (k = 0; k < 128; k++) { uint32_t age = (cur - k) & 127; if (age >= 8 && age < 108 && r[k] < 0x7FFFFFFF) { s += r[k]; n++; } } m[i] = n ? s / n : 0; if (v2pa.n[i] > 200) m[i] = v2pa.s[i] / v2pa.n[i]; if (*(void **)(p + i * 0x278) && *(uint32_t *)(p + i * 0x278 + 0x214) == 1) sum += m[i]; }
    unit = 1e3;
    logf_("V2 game timer (phase %d): sum of top level %.2f ms, outside model %d, mean of %u pictures, whole picture in 5 second blocks %.2f to %.2f ms", V.phase, sum / unit, (int)v2outer, v2pa.n[0], v2pa.lo / unit, v2pa.hi / unit);
    for (k = 0; k < 66; k++) {
        int b = 0; for (i = 1; i < 66; i++) if (m[i] > m[b]) b = i; if (m[b] / unit < 0.02 || m[b] <= 0) break;
        const char *nm = *(const char **)(p + b * 0x278); if (nm) { len += snprintf(line + len, sizeof line - len, "%s%s %.2f(d%u #%d x%u)", len ? " | " : "   ", nm, m[b] / unit, *(uint32_t *)(p + b * 0x278 + 0x214), b, *(uint32_t *)(p + b * 0x278 + 0x268 + 4 * (*(uint32_t *)(p + 0xAEB8) & 1))); if (len > 700) { logf_("%s", line); len = 0; } } m[b] = -1;
    }
    if (len) logf_("%s", line);
}
/* Takt und Auslastung der Grafikkarte, nur lesend ueber die NVIDIA-Bibliothek */
static void v2_nvml(void) {
    typedef struct { unsigned gpu, mem; } Ut; static int st; static void *dev; static int (*clk)(void *, int, unsigned *), (*ut)(void *, Ut *), (*pw)(void *, unsigned *); static LONG64 last; LONG64 t = now(); unsigned c = 0, w = 0; Ut u = { 0 };
    if (st < 0 || t - last < 5 * g_freq) return; last = t;
    if (!st) { HMODULE h = LoadLibraryExW(L"nvml.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32); int (*in)(void) = h ? (int (*)(void))GetProcAddress(h, "nvmlInit_v2") : NULL, (*gd)(unsigned, void **) = h ? (int (*)(unsigned, void **))GetProcAddress(h, "nvmlDeviceGetHandleByIndex_v2") : NULL;
        if (h) { *(void **)&clk = (void *)GetProcAddress(h, "nvmlDeviceGetClockInfo"); *(void **)&ut = (void *)GetProcAddress(h, "nvmlDeviceGetUtilizationRates"); *(void **)&pw = (void *)GetProcAddress(h, "nvmlDeviceGetPowerUsage"); }
        st = in && gd && clk && ut && pw && !in() && !gd(0, &dev) ? 1 : -1; if (st < 0) return; }
    clk(dev, 0, &c); ut(dev, &u); pw(dev, &w); if (V.stereo > 0) logf_("V2 graphics card: %u MHz, %u %% busy, %u W | gaze lost %d, frozen %d of %d, focus moved %d times, looking at %.1f m", c, u.gpu, w / 1000, v2gazeLost, v2gazeFroz, v2gazeN, v2moves, v2dpt > .01f ? 1 / v2dpt : 99.9f);
}
