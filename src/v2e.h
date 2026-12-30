/* v2clean: 1 = Himmel zwischen Blaettern bleibt, 2 = Verhalten bis Stufe 29 (Testlauf).
 * Ausreisser vor DLSS entfernen (nur Umgebung, Ansichten 0 und 1).
 * Grobe Einfaerbung kann einzelne ungueltige oder viel zu helle Punkte erzeugen, Modell F blaeht sie zu Blitzen auf.
 * Farbbild lesen, bereinigt in ein eigenes Bild schreiben, zurueckkopieren. Danach laeuft DLSS auf derselben Liste und setzt seinen Zustand selbst. */
#include "v2cs.h"
#define V2_CS 64
static struct { void *res; uint32_t state, w, h; } v2in[4]; /* aus h_tag */
static volatile LONG v2clean, v2cleanN; static SRWLOCK v2cl = SRWLOCK_INIT;
static struct { int st; ID3D12Device *dv; ID3D12RootSignature *rs; ID3D12PipelineState *ps; ID3D12DescriptorHeap *h; UINT inc, k; ID3D12Resource *cnt, *rb; const uint32_t *map; struct { ID3D12Resource *t; uint32_t w, h, f, e; } t[8]; } F3;
static ID3D12Resource *v2_buf(ID3D12Device *dv, D3D12_HEAP_TYPE ht, UINT64 n, D3D12_RESOURCE_FLAGS fl, D3D12_RESOURCE_STATES s) {
    D3D12_HEAP_PROPERTIES hp = { ht }; D3D12_RESOURCE_DESC d = { D3D12_RESOURCE_DIMENSION_BUFFER, 0, n, 1, 1, 1, DXGI_FORMAT_UNKNOWN, { 1, 0 }, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, fl }; ID3D12Resource *r = NULL;
    return SUCCEEDED(ID3D12Device_CreateCommittedResource(dv, &hp, 0, &d, s, NULL, &IID_ID3D12Resource, (void **)&r)) ? r : NULL;
}
static int v2_clean_init(ID3D12GraphicsCommandList *c) {
    if (FAILED(ID3D12GraphicsCommandList_GetDevice(c, &IID_ID3D12Device, (void **)&F3.dv))) return -1;
    HMODULE d3 = GetModuleHandleW(L"d3d12.dll"); if (!d3) d3 = LoadLibraryW(L"d3d12.dll"); PFN_D3D12_SERIALIZE_ROOT_SIGNATURE ser = (PFN_D3D12_SERIALIZE_ROOT_SIGNATURE)GetProcAddress(d3, "D3D12SerializeRootSignature"); if (!ser) return -1;
    D3D12_DESCRIPTOR_RANGE rg[2] = { { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0 }, { D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0, 0, 1 } };
    D3D12_ROOT_PARAMETER p[3] = { { .ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, .Constants = { 0, 0, 4 } }, { .ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, .DescriptorTable = { 2, rg } }, { .ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV, .Descriptor = { 1, 0 } } };
    D3D12_ROOT_SIGNATURE_DESC rd = { 3, p }; ID3DBlob *b = NULL, *e = NULL; if (FAILED(ser(&rd, D3D_ROOT_SIGNATURE_VERSION_1, &b, &e))) return -1;
    HRESULT r = ID3D12Device_CreateRootSignature(F3.dv, 0, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), &IID_ID3D12RootSignature, (void **)&F3.rs); ID3D10Blob_Release(b); if (FAILED(r)) return -1;
    D3D12_COMPUTE_PIPELINE_STATE_DESC g = { F3.rs, { v2cs, sizeof v2cs } }; if (FAILED(ID3D12Device_CreateComputePipelineState(F3.dv, &g, &IID_ID3D12PipelineState, (void **)&F3.ps))) return -1;
    D3D12_DESCRIPTOR_HEAP_DESC h = { D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, V2_CS * 2, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0 }; if (FAILED(ID3D12Device_CreateDescriptorHeap(F3.dv, &h, &IID_ID3D12DescriptorHeap, (void **)&F3.h))) return -1;
    F3.inc = ID3D12Device_GetDescriptorHandleIncrementSize(F3.dv, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    F3.cnt = v2_buf(F3.dv, D3D12_HEAP_TYPE_DEFAULT, 256, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COMMON); F3.rb = v2_buf(F3.dv, D3D12_HEAP_TYPE_READBACK, 256, 0, D3D12_RESOURCE_STATE_COPY_DEST);
    return F3.cnt && F3.rb && SUCCEEDED(ID3D12Resource_Map(F3.rb, 0, NULL, (void **)&F3.map)) ? 1 : -1;
}
static ID3D12Resource *v2_clean_tex(uint32_t e, uint32_t w, uint32_t h, uint32_t f) {
    int i; for (i = 0; i < 8 && F3.t[i].t; i++) if (F3.t[i].e == e && F3.t[i].w == w && F3.t[i].h == h && F3.t[i].f == f) return F3.t[i].t; if (i == 8) return NULL;
    D3D12_HEAP_PROPERTIES hp = { D3D12_HEAP_TYPE_DEFAULT }; D3D12_RESOURCE_DESC d = { D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, w, h, 1, 1, f, { 1, 0 }, D3D12_TEXTURE_LAYOUT_UNKNOWN, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS };
    if (FAILED(ID3D12Device_CreateCommittedResource(F3.dv, &hp, 0, &d, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, NULL, &IID_ID3D12Resource, (void **)&F3.t[i].t))) return NULL; F3.t[i].w = w; F3.t[i].h = h; F3.t[i].f = f; F3.t[i].e = e; return F3.t[i].t;
}
static void v2_bar(ID3D12GraphicsCommandList *c, ID3D12Resource *r, uint32_t a, uint32_t b) { if (a == b) return; D3D12_RESOURCE_BARRIER x = { 0 }; x.Transition.pResource = r; x.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES; x.Transition.StateBefore = a; x.Transition.StateAfter = b; ID3D12GraphicsCommandList_ResourceBarrier(c, 1, &x); }
static ID3D12GraphicsCommandList *v2_raw(void *cmd) { /* Streamline huellt die Liste ein; auf der echten Liste arbeiten, damit Streamline seinen gemerkten Zustand behaelt */
    static const GUID g = { 0xADEC44E2, 0x61F0, 0x45C3, { 0xAD, 0x9F, 0x1B, 0x37, 0x37, 0x92, 0x84, 0xFF } }; ID3D12GraphicsCommandList *r = NULL;
    if (SUCCEEDED(IUnknown_QueryInterface((IUnknown *)cmd, &g, (void **)&r)) && r) { IUnknown_Release((IUnknown *)r); return r; } return cmd;
}
static int v2_clean_run(ID3D12GraphicsCommandList *c, ID3D12Resource *in, uint32_t s, uint32_t e, uint32_t slot, float k) {
    D3D12_RESOURCE_DESC d; if (!F3.st) { F3.st = v2_clean_init(c); logf_("V2: outlier filter %s", F3.st > 0 ? "ready" : "NOT possible"); } if (F3.st < 0) return 0;
    ((D3D12_RESOURCE_DESC *(STDMETHODCALLTYPE *)(ID3D12Resource *, D3D12_RESOURCE_DESC *))in->lpVtbl->GetDesc)(in, &d);
    ID3D12Resource *t = (d.Format == 26 || d.Format == 10) && d.SampleDesc.Count == 1 && d.MipLevels == 1 && d.DepthOrArraySize == 1 && !(d.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE) ? v2_clean_tex(e, (uint32_t)d.Width, d.Height, d.Format) : NULL;
    if (!t) { static LONG n; if (n++ < 3) logf_("V2: outlier filter skipped, format %u, flags %u, levels %u", d.Format, d.Flags, d.MipLevels); return 0; }
    UINT i = F3.k++ % V2_CS * 2; D3D12_CPU_DESCRIPTOR_HANDLE h; D3D12_GPU_DESCRIPTOR_HANDLE gh; ((void (STDMETHODCALLTYPE *)(ID3D12DescriptorHeap *, D3D12_CPU_DESCRIPTOR_HANDLE *))F3.h->lpVtbl->GetCPUDescriptorHandleForHeapStart)(F3.h, &h); ((void (STDMETHODCALLTYPE *)(ID3D12DescriptorHeap *, D3D12_GPU_DESCRIPTOR_HANDLE *))F3.h->lpVtbl->GetGPUDescriptorHandleForHeapStart)(F3.h, &gh);
    h.ptr += (SIZE_T)i * F3.inc; gh.ptr += (UINT64)i * F3.inc;
    D3D12_SHADER_RESOURCE_VIEW_DESC sd = { d.Format, D3D12_SRV_DIMENSION_TEXTURE2D, D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Texture2D = { 0, 1 } }; ID3D12Device_CreateShaderResourceView(F3.dv, in, &sd, h); h.ptr += F3.inc;
    D3D12_UNORDERED_ACCESS_VIEW_DESC ud = { d.Format, D3D12_UAV_DIMENSION_TEXTURE2D }; ID3D12Device_CreateUnorderedAccessView(F3.dv, t, NULL, &ud, h);
    struct { uint32_t w, h, s; float k; } q = { (uint32_t)d.Width, d.Height, slot * 16, k }; const uint32_t N = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, U = D3D12_RESOURCE_STATE_UNORDERED_ACCESS; uint32_t rd = s & N ? s : N;
    v2_bar(c, in, s, rd); ID3D12GraphicsCommandList_SetDescriptorHeaps(c, 1, &F3.h); ID3D12GraphicsCommandList_SetComputeRootSignature(c, F3.rs); ID3D12GraphicsCommandList_SetPipelineState(c, F3.ps);
    ID3D12GraphicsCommandList_SetComputeRoot32BitConstants(c, 0, 4, &q, 0); ID3D12GraphicsCommandList_SetComputeRootDescriptorTable(c, 1, gh); ID3D12GraphicsCommandList_SetComputeRootUnorderedAccessView(c, 2, ID3D12Resource_GetGPUVirtualAddress(F3.cnt));
    ID3D12GraphicsCommandList_Dispatch(c, (q.w + 7) / 8, (q.h + 7) / 8, 1);
    v2_bar(c, t, U, D3D12_RESOURCE_STATE_COPY_SOURCE); v2_bar(c, in, rd, D3D12_RESOURCE_STATE_COPY_DEST); ID3D12GraphicsCommandList_CopyResource(c, in, t); v2_bar(c, in, D3D12_RESOURCE_STATE_COPY_DEST, s); v2_bar(c, t, D3D12_RESOURCE_STATE_COPY_SOURCE, U);
    v2_bar(c, F3.cnt, U, D3D12_RESOURCE_STATE_COPY_SOURCE); ID3D12GraphicsCommandList_CopyBufferRegion(c, F3.rb, 0, F3.cnt, 0, 256); v2_bar(c, F3.cnt, D3D12_RESOURCE_STATE_COPY_SOURCE, U); return 1;
}
static void v2_clean_tag(uint32_t e, const uint8_t *res, uint32_t w, uint32_t h) { /* sl::Resource: +28h Bild, +40h Zustand, +44h Breite, +48h Hoehe */
    static LONG n; uint32_t s = *(const uint32_t *)(res + 0x40), x = *(const uint32_t *)(res + 0x44), y = *(const uint32_t *)(res + 0x48); if (e > 3) return; v2in[e].res = *(void *const *)(res + 0x28); v2in[e].state = s; v2in[e].w = w; v2in[e].h = h;
    if (n++ < 2) logf_("V2: colour before DLSS: state %x, size noted %ux%u, real %ux%u", s, x, y, w, h);
}
static void v2_clean(uint32_t e, void *cmd) {
    if (!v2clean || e > 1 || !V.four || !cmd || !v2in[e].res) return; uint32_t s = v2in[e].state; /* nur Lesezustaende, UAV oder Zeichenziel */
    if (!s || s & ~(0x4u | 0x8u | 0x40u | 0x80u | 0x800u)) { static LONG n; if (n++ < 3) logf_("V2: outlier filter skipped, state %x", s); v2in[e].res = NULL; return; }
    AcquireSRWLockExclusive(&v2cl); if (v2_clean_run(v2_raw(cmd), v2in[e].res, s, e, V.phase & 15, v2clean == 2 ? -4.f : 4.f)) InterlockedIncrement(&v2cleanN); ReleaseSRWLockExclusive(&v2cl); v2in[e].res = NULL;
}
static void v2_clean_report(void) { const uint32_t *m = F3.map; int p = V.phase & 15; float x; if (F3.st <= 0 || !m) return; m += p * 4; memcpy(&x, m + 2, 4); logf_("V2: outlier filter used %ld times, invalid pixels %u, far too bright %u, brightest value %.1f", InterlockedExchange(&v2cleanN, 0), m[0], m[1], x); }

/* Bilder zum Nachsehen: einmal je Phase Umgebung und fertiger Fokus, neben quadviews.ini */
static struct { ID3D12Resource *b[4]; uint32_t w, h, pitch; uint64_t need; volatile LONG st; int phase, last; } v2ph = { .last = -1 };
static DWORD WINAPI v2_shot_write(void *a) {
    int i; for (i = 0; i < 500 && ID3D12Fence_GetCompletedValue(F2.fe) < v2ph.need; i++) Sleep(10);
    for (i = 0; i < 4; i++) { uint8_t *p; wchar_t f[MAX_PATH + 40], *q; uint32_t x, y; if (FAILED(ID3D12Resource_Map(v2ph.b[i], 0, NULL, (void **)&p))) continue;
        wcscpy(f, v2ini); q = wcsrchr(f, L'\\'); q = q ? q + 1 : f; swprintf(q, 40, L"Bild-%d-%ls-%ls.bmp", v2ph.phase + 1, i < 2 ? L"Fokus" : L"Umgebung", i & 1 ? L"rechts" : L"links");
        FILE *o = _wfopen(f, L"wb"); if (o) { uint32_t w = v2ph.w, h = v2ph.h; uint8_t *l = malloc(w * 4); struct { uint32_t s, r, off, hs; int32_t w, h; uint16_t pl, bp; uint32_t c[6]; } hd = { w * h * 4 + 54, 0, 54, 40, (int32_t)w, -(int32_t)h, 1, 32 };
            fwrite("BM", 1, 2, o); fwrite(&hd, 1, 52, o); for (y = 0; l && y < h; y++) { const uint8_t *s = p + (size_t)y * v2ph.pitch; for (x = 0; x < w; x++) { l[x * 4] = s[x * 4 + 2]; l[x * 4 + 1] = s[x * 4 + 1]; l[x * 4 + 2] = s[x * 4]; l[x * 4 + 3] = 255; } fwrite(l, 4, w, o); } free(l); fclose(o); }
        ID3D12Resource_Unmap(v2ph.b[i], 0, NULL); }
    for (i = 0; i < 4; i++) { ID3D12Resource_Release(v2ph.b[i]); v2ph.b[i] = NULL; } logf_("V2: pictures of phase %d saved", v2ph.phase); InterlockedExchange(&v2ph.st, 0); return 0;
}
static int v2_shot_copy(ID3D12GraphicsCommandList *c, ID3D12Resource **foc, ID3D12Resource **per, uint32_t w, uint32_t h) { /* alle Bilder im Zustand RENDER_TARGET */
    int i; if (!v2pics || V.phase < 0 || V.phase == v2ph.last || !V.tEnter || now() - V.tEnter < 8 * g_freq || InterlockedCompareExchange(&v2ph.st, 1, 0)) return 0;
    v2ph.last = v2ph.phase = V.phase; v2ph.w = w; v2ph.h = h; v2ph.pitch = (w * 4 + 255) & ~255u;
    for (i = 0; i < 4; i++) if (!(v2ph.b[i] = v2_buf(F2.dv, D3D12_HEAP_TYPE_READBACK, (UINT64)v2ph.pitch * h, 0, D3D12_RESOURCE_STATE_COPY_DEST))) { while (i--) ID3D12Resource_Release(v2ph.b[i]); InterlockedExchange(&v2ph.st, 0); return 0; }
    for (i = 0; i < 4; i++) { ID3D12Resource *r = i < 2 ? foc[i] : per[i - 2]; D3D12_BOX bx = { 0, 0, 0, w, h, 1 }; D3D12_TEXTURE_COPY_LOCATION s = { r, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX }, d = { v2ph.b[i], D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT }; d.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB; d.PlacedFootprint.Footprint.Width = w; d.PlacedFootprint.Footprint.Height = h; d.PlacedFootprint.Footprint.Depth = 1; d.PlacedFootprint.Footprint.RowPitch = v2ph.pitch;
        v2_bar(c, r, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE); ID3D12GraphicsCommandList_CopyTextureRegion(c, &d, 0, 0, 0, &s, &bx); v2_bar(c, r, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET); }
    return 1;
}
static void v2_shot_go(uint64_t need) { v2ph.need = need; HANDLE t = CreateThread(NULL, 0, v2_shot_write, NULL, 0, NULL); if (t) CloseHandle(t); }
