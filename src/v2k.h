/* Tiefenkorrektur: beide Fokusfelder treffen sich dort, wo man hinschaut.
 * Entfernung aus dem Tiefenbild des Umgebungsbilds auf der Blickseite, das DLSS ohnehin bekommt. Gelesen wird entlang der Blickrichtung OHNE Korrektur, damit nichts schwingt.
 * Gerechnet wird mit dem Kehrwert der Entfernung (1/m), weil der Winkel davon abhaengt. */
#include "v2dcs.h"
static struct { int st; ID3D12PipelineState *ps; ID3D12Resource *b, *rb; const uint32_t *map; uint32_t seq; } K7;
static struct { void *res; uint32_t state, w, h; } v2dt; static LONG v2depN; static uint32_t v2depSeen; static int v2depOld; static float v2depGoal; static int v2depGo;
static void v2_depth_tag(const uint8_t *res, uint32_t w, uint32_t h) { v2dt.res = *(void *const *)(res + 0x28); v2dt.state = *(const uint32_t *)(res + 0x40); v2dt.w = w; v2dt.h = h; }
static void v2_proj(const float *m) { /* Projektion des linken Auges: d = (A * z + B) / z */
    float c = m[11], b = m[14]; if (fabsf(fabsf(c) - 1) > .01f) { c = m[14]; b = m[11]; } if (fabsf(fabsf(c) - 1) > .01f || !(fabsf(b) > 1e-4f) || !(fabsf(b) < 10)) return;
    float a = m[10] / c; if (fabsf(a - v2pA) > 1e-6f || fabsf(b - v2pB) > 1e-6f) { static LONG n; v2pA = a; v2pB = b; if (n++ < 5) logf_("V2: depth image uses near plane %.4f, offset %.5f", b, a); }
}
static float v2_inv(float d) { float r = (d - v2pA) / v2pB; return r > 0 && r < 1000 ? r : 0; } /* Tiefenwert -> 1 / Abstand nach vorn */
static uint32_t v2_dfmt(uint32_t f) { return f == 39 || f == 40 || f == 41 ? 41 : f == 19 || f == 20 || f == 21 ? 21 : f == 44 || f == 45 || f == 46 ? 46 : f == 53 || f == 55 || f == 56 ? 56 : 0; }
static int v2_depth_run(ID3D12GraphicsCommandList *c, ID3D12Resource *in, uint32_t s) {
    D3D12_RESOURCE_DESC d; if (F3.st <= 0) return 0;
    if (!K7.st) { D3D12_COMPUTE_PIPELINE_STATE_DESC g = { F3.rs, { v2dcs, sizeof v2dcs } }; K7.b = v2_buf(F3.dv, D3D12_HEAP_TYPE_DEFAULT, 256, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COMMON); K7.rb = v2_buf(F3.dv, D3D12_HEAP_TYPE_READBACK, 256, 0, D3D12_RESOURCE_STATE_COPY_DEST);
        K7.st = K7.b && K7.rb && SUCCEEDED(ID3D12Device_CreateComputePipelineState(F3.dv, &g, &IID_ID3D12PipelineState, (void **)&K7.ps)) && SUCCEEDED(ID3D12Resource_Map(K7.rb, 0, NULL, (void **)&K7.map)) ? 1 : -1; logf_("V2: distance of the point looked at %s", K7.st > 0 ? "ready" : "NOT possible"); }
    if (K7.st < 0) return 0; ((D3D12_RESOURCE_DESC *(STDMETHODCALLTYPE *)(ID3D12Resource *, D3D12_RESOURCE_DESC *))in->lpVtbl->GetDesc)(in, &d); uint32_t f = v2_dfmt(d.Format);
    { static LONG n; if (n++ < 1) logf_("V2: depth image format %u, state %x, flags %x, %ux%u", d.Format, s, d.Flags, (uint32_t)d.Width, d.Height); }
    if (!f || d.SampleDesc.Count != 1 || d.DepthOrArraySize != 1 || (d.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE)) { static LONG n; if (n++ < 2) logf_("V2: depth image cannot be read"); return 0; }
    UINT i = F3.k++ % V2_CS * 2; D3D12_CPU_DESCRIPTOR_HANDLE h; D3D12_GPU_DESCRIPTOR_HANDLE gh; ((void (STDMETHODCALLTYPE *)(ID3D12DescriptorHeap *, D3D12_CPU_DESCRIPTOR_HANDLE *))F3.h->lpVtbl->GetCPUDescriptorHandleForHeapStart)(F3.h, &h); ((void (STDMETHODCALLTYPE *)(ID3D12DescriptorHeap *, D3D12_GPU_DESCRIPTOR_HANDLE *))F3.h->lpVtbl->GetGPUDescriptorHandleForHeapStart)(F3.h, &gh); h.ptr += (SIZE_T)i * F3.inc; gh.ptr += (UINT64)i * F3.inc;
    D3D12_SHADER_RESOURCE_VIEW_DESC sd = { f, D3D12_SRV_DIMENSION_TEXTURE2D, D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Texture2D = { 0, 1 } }; ID3D12Device_CreateShaderResourceView(F3.dv, in, &sd, h);
    h.ptr += F3.inc; D3D12_UNORDERED_ACCESS_VIEW_DESC ud = { DXGI_FORMAT_R32_FLOAT, D3D12_UAV_DIMENSION_TEXTURE2D }; ID3D12Device_CreateUnorderedAccessView(F3.dv, NULL, NULL, &ud, h);
    struct { uint32_t x, y, s, n; } q = { (uint32_t)(v2aim[0] * d.Width), (uint32_t)(v2aim[1] * d.Height), (uint32_t)d.Width / 150, ++K7.seq }; if (q.s < 2) q.s = 2; const uint32_t N = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, U = D3D12_RESOURCE_STATE_UNORDERED_ACCESS; uint32_t rd = s & N ? s : N;
    v2_bar(c, in, s, rd); ID3D12GraphicsCommandList_SetDescriptorHeaps(c, 1, &F3.h); ID3D12GraphicsCommandList_SetComputeRootSignature(c, F3.rs); ID3D12GraphicsCommandList_SetPipelineState(c, K7.ps);
    ID3D12GraphicsCommandList_SetComputeRoot32BitConstants(c, 0, 4, &q, 0); ID3D12GraphicsCommandList_SetComputeRootDescriptorTable(c, 1, gh); ID3D12GraphicsCommandList_SetComputeRootUnorderedAccessView(c, 2, ID3D12Resource_GetGPUVirtualAddress(K7.b)); ID3D12GraphicsCommandList_Dispatch(c, 1, 1, 1);
    v2_bar(c, in, rd, s); v2_bar(c, K7.b, U, D3D12_RESOURCE_STATE_COPY_SOURCE); ID3D12GraphicsCommandList_CopyBufferRegion(c, K7.rb, 0, K7.b, 0, 256); v2_bar(c, K7.b, D3D12_RESOURCE_STATE_COPY_SOURCE, U); return 1;
}
static void v2_depth(uint32_t e, void *cmd) { /* direkt vor DLSS des linken Umgebungsbilds, nach dem Ausreisserfilter */
    if ((LONG)e != v2aimE || !v2s.conv || !V.four || !cmd || !v2dt.res) return; uint32_t s = v2dt.state; void *r = v2dt.res; v2dt.res = NULL; if (v2aim[0] < 0) return;
    if (!s || s & ~(0x4u | 0x8u | 0x20u | 0x40u | 0x80u | 0x800u | 0x10u)) { static LONG n; if (n++ < 3) logf_("V2: depth image skipped, state %x", s); return; }
    AcquireSRWLockExclusive(&v2cl); if (v2_depth_run(v2_raw(cmd), r, s)) InterlockedIncrement(&v2depN); ReleaseSRWLockExclusive(&v2cl);
}
static float v2_converge(float want, float ms, int fast) { /* beruhigt: kleine Aenderungen nicht, sonst weich in rund 0,2 s; nach einem Blicksprung ueber 4 Grad fast sofort */
    if (want > 2.5f) want = 2.5f; if (fabsf(want - v2dpt) > .12f) v2depGo = 1; if (v2depGo) { if (ms > 50) ms = 50; v2dpt += (want - v2dpt) * (1 - expf(-ms / (fast ? 8.f : 70.f))); if (fabsf(want - v2dpt) < .02f) v2depGo = 0; } return v2dpt;
}
static void v2_depth_step(void) { /* am Bildanfang, vor dem Setzen der Fokusfelder */
    static LONG64 t0; LONG64 t = now(); float ms = t0 ? ms_(t - t0) : 14; t0 = t; if (!v2s.conv) { v2dpt = 0; v2depGo = 0; return; }
    if (K7.st > 0 && K7.map) { uint32_t s = K7.map[1]; float d; if (s != v2depSeen) { v2depSeen = s; v2depOld = 0; memcpy(&d, K7.map, 4); if (d == d) v2depGoal = v2_inv(d) / v2aimL; } else if (++v2depOld > 30) v2depGoal = 0; }
    v2_converge(v2depGoal, ms, v2jump && t - v2jump < g_freq / 4);
}
