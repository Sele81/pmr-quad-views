/* Blitz-Melder: sucht im fertigen Bild Stellen, die nur 1 bis 3 Bilder lang viel heller sind als davor und danach.
 * Jede Ansicht (0,1 Fokus links/rechts, 2,3 Umgebung) wird viertelgross ausgelesen; ein eigener Faden wertet aus und speichert die staerksten Faelle. */
#include "v2bs.h"
#define V2_BR 8
#define V2_BH 8
typedef struct { LONG fn, phase; uint32_t moved; float at[2][2]; LONG64 t; } V2Bi;
static volatile LONG v2blink;
static struct { int st; ID3D12Device *dv; ID3D12RootSignature *rs; ID3D12PipelineState *ps; ID3D12DescriptorHeap *h; UINT inc; uint32_t w, h_, seq; ID3D12Resource *ub[V2_BR], *rb[V2_BR]; const uint32_t *map[V2_BR]; uint64_t need[V2_BR]; volatile LONG busy[V2_BR]; uint32_t sq[V2_BR]; V2Bi in[V2_BR]; int cur; } B4;
static struct { uint32_t *px[V2_BH]; uint8_t *tl[V2_BH], *mx[V2_BH]; uint32_t sq[V2_BH]; V2Bi in[V2_BH]; int n; LONG phase, count[4], ul[4], lines, quiet[4]; float best[12]; } H4;
static int v2_blink_find(const uint8_t *a, const uint8_t *const *mid, int L, const uint8_t *b, int tw, int th, int *cx, int *cy, int *cnt) { /* Summe der Helligkeitsspruenge */
    int x, y, k, s = 0, n = 0; double sx = 0, sy = 0;
    for (y = 0; y < th; y++) for (x = 0; x < tw; x++) { int i = y * tw + x, p = a[i], q = b[i], m = 255; for (k = 0; k < L; k++) if (mid[k][i] < m) m = mid[k][i]; if (abs(p - q) < 14 && m - (p > q ? p : q) > 40) { int d = m - (p > q ? p : q); s += d; n++; sx += x * d; sy += y * d; } }
    if (s) { *cx = (int)(sx / s * 100 / tw); *cy = (int)(sy / s * 100 / th); } *cnt = n; return s;
}
static int v2_blink_spark(const uint8_t *a, const uint8_t *const *mid, int L, const uint8_t *b, int tw, int th, int *cx, int *cy, int *cnt) { /* kleiner heller Punkt, der in der ganzen Nachbarschaft vorher und nachher fehlt; nur obere Haelfte */
    int x, y, k, i, j, s = 0, n = 0; double sx = 0, sy = 0;
    for (y = 0; y < th * 55 / 100; y++) for (x = 0; x < tw; x++) { int m = 255, o = 0; for (k = 0; k < L; k++) if (mid[k][y * tw + x] < m) m = mid[k][y * tw + x]; if (m < 150) continue;
        for (j = y ? y - 1 : 0; j <= y + 1 && j < th; j++) for (i = x ? x - 1 : 0; i <= x + 1 && i < tw; i++) { int q = j * tw + i; if (a[q] > o) o = a[q]; if (b[q] > o) o = b[q]; } if (m - o > 70) { int d = m - o; s += d; n++; sx += x * d; sy += y * d; } }
    if (s) { *cx = (int)(sx / s * 100 / tw); *cy = (int)(sy / s * 100 / th); } *cnt = n; return s;
}
static void v2_blink_save(int slot, int v, int L, uint32_t w, uint32_t h) { /* davor, Blitz, danach nebeneinander */
    wchar_t f[MAX_PATH + 40], *q; int k, c = L + 2; uint32_t y, x, W = w * c; wcscpy(f, v2ini); q = wcsrchr(f, L'\\'); q = q ? q + 1 : f; swprintf(q, 40, L"Bild-Blitz-%d-%d.bmp", (int)H4.phase + 1, slot + 1);
    FILE *o = _wfopen(f, L"wb"); uint8_t *l = malloc(W * 4); struct { uint32_t s, r, off, hs; int32_t w, h; uint16_t pl, bp; uint32_t c[6]; } hd = { W * h * 4 + 54, 0, 54, 40, (int32_t)W, -(int32_t)h, 1, 32 };
    if (o && l) { fwrite("BM", 1, 2, o); fwrite(&hd, 1, 52, o); for (y = 0; y < h; y++) { for (k = 0; k < c; k++) { const uint8_t *s = (uint8_t *)(H4.px[(H4.n - c + k) % V2_BH] + (size_t)v * w * h + y * w); for (x = 0; x < w; x++) { uint8_t *d = l + (k * w + x) * 4; d[0] = s[x * 4 + 2]; d[1] = s[x * 4 + 1]; d[2] = s[x * 4]; d[3] = 255; } } fwrite(l, 4, W, o); } }
    free(l); if (o) fclose(o);
}
static void v2_blink_report(void) { if (H4.phase >= 0 && H4.n) logf_("V2: flash watcher phase %ld: focus left %ld right %ld, outside left %ld right %ld | upper left: %ld %ld, %ld %ld", H4.phase, H4.count[0], H4.count[1], H4.count[2], H4.count[3], H4.ul[0], H4.ul[1], H4.ul[2], H4.ul[3]); memset(H4.count, 0, sizeof H4.count); memset(H4.ul, 0, sizeof H4.ul); }
static void v2_blink_push(const uint32_t *src, uint32_t seq, const V2Bi *in, uint32_t w, uint32_t h) { /* w, h viertelgross */
    int i = H4.n % V2_BH, v, L, k, tw = w / 8, th = h / 8; uint32_t x, y; if (in->phase != H4.phase) { v2_blink_report(); H4.phase = in->phase; H4.lines = 0; memset(H4.best, 0, sizeof H4.best); }
    memcpy(H4.px[i], src, (size_t)w * h * 16); H4.sq[i] = seq; H4.in[i] = *in;
    for (v = 0; v < 4; v++) for (y = 0; y < (uint32_t)th; y++) for (x = 0; x < (uint32_t)tw; x++) { uint32_t s = 0, a, b, hi = 0; for (a = 0; a < 8; a++) { const uint32_t *p = H4.px[i] + (size_t)v * w * h + (y * 8 + a) * w + x * 8; for (b = 0; b < 8; b++) s += (p[b] & 255) * 2 + (p[b] >> 8 & 255) * 5 + (p[b] >> 16 & 255), hi = p[b] >> 24 > hi ? p[b] >> 24 : hi; } H4.tl[i][(v * th + y) * tw + x] = (uint8_t)(s / 512); H4.mx[i][(v * th + y) * tw + x] = (uint8_t)hi; }
    H4.n++;
    for (v = 0; v < 4; v++) { if (H4.quiet[v] > 0) { H4.quiet[v]--; continue; }
        for (L = 1; L <= 3 && H4.n >= L + 2; L++) { int ia = (H4.n - L - 2) % V2_BH, cx = 0, cy = 0, n, s, r = 0; const uint8_t *mid[3], *mm[3]; uint32_t mv = 0; int sp = 0, ul; if (H4.sq[ia] + L + 1 != seq || H4.in[ia].phase != in->phase) break;
            for (k = 0; k < L; k++) mid[k] = H4.tl[(H4.n - 1 - L + k) % V2_BH] + v * tw * th, mm[k] = H4.mx[(H4.n - 1 - L + k) % V2_BH] + v * tw * th; for (k = 0; k <= L + 1; k++) { const V2Bi *q = &H4.in[(H4.n - 1 - k) % V2_BH]; mv |= q->moved; if (v < 2 && (fabsf(q->at[v][0] - in->at[v][0]) > .002f || fabsf(q->at[v][1] - in->at[v][1]) > .002f)) r = 1; } if (r) break;
            s = v2_blink_find(H4.tl[ia] + v * tw * th, mid, L, H4.tl[i] + v * tw * th, tw, th, &cx, &cy, &n); if (n < 2) { s = v2_blink_spark(H4.mx[ia] + v * tw * th, mm, L, H4.mx[i] + v * tw * th, tw, th, &cx, &cy, &n); sp = 1; if (!n) continue; } ul = cx < 50 && cy < 50;
            H4.count[v]++; H4.ul[v] += ul; H4.quiet[v] = 4; for (r = ul ? 6 : 0, k = r + 1; k < (ul ? 12 : 6); k++) if (H4.best[k] < H4.best[r]) r = k;
            if (H4.lines++ < (ul ? 120 : 25) || s > H4.best[r]) { int sv = s > H4.best[r] && v2pics; logf_("V2: %s %s %s, %d pictures long, at %d %% / %d %%, %d fields, strength %d, cloud shadow jump %s%s", sp ? "spark" : "flash", v < 2 ? "focus" : "outside", v & 1 ? "right" : "left", L, cx, cy, n, s, mv ? "yes" : "no", sv ? ", picture " : ""); if (sv) { H4.best[r] = (float)s; v2_blink_save(r, v, L, w, h); logf_("V2: flash picture %d-%d", (int)H4.phase + 1, r + 1); } }
            break; } }
}
static DWORD WINAPI v2_blink_thread(void *a) {
    for (;; Sleep(4)) { for (;;) { int i, k = -1; for (i = 0; i < V2_BR; i++) if (B4.busy[i] == 2 && (k < 0 || B4.sq[i] < B4.sq[k])) k = i; if (k < 0 || ID3D12Fence_GetCompletedValue(F2.fe) < B4.need[k]) break; v2_blink_push(B4.map[k], B4.sq[k], &B4.in[k], B4.w / 4, B4.h_ / 4); InterlockedExchange(&B4.busy[k], 0); } }
}
static int v2_blink_init(uint32_t w, uint32_t h) {
    int i; UINT64 n = (UINT64)(w / 4) * (h / 4) * 16; HMODULE d3 = GetModuleHandleW(L"d3d12.dll"); PFN_D3D12_SERIALIZE_ROOT_SIGNATURE ser = d3 ? (PFN_D3D12_SERIALIZE_ROOT_SIGNATURE)GetProcAddress(d3, "D3D12SerializeRootSignature") : NULL; if (!ser || !n) return -1; B4.dv = F2.dv; B4.w = w; B4.h_ = h;
    D3D12_DESCRIPTOR_RANGE rg = { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0 }; D3D12_ROOT_PARAMETER p[3] = { { .ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, .Constants = { 0, 0, 3 } }, { .ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, .DescriptorTable = { 1, &rg } }, { .ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV } };
    D3D12_ROOT_SIGNATURE_DESC rd = { 3, p }; ID3DBlob *b = NULL, *e = NULL; if (FAILED(ser(&rd, D3D_ROOT_SIGNATURE_VERSION_1, &b, &e))) return -1; HRESULT r = ID3D12Device_CreateRootSignature(B4.dv, 0, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), &IID_ID3D12RootSignature, (void **)&B4.rs); ID3D10Blob_Release(b); if (FAILED(r)) return -1;
    D3D12_COMPUTE_PIPELINE_STATE_DESC g = { B4.rs, { v2bs, sizeof v2bs } }; if (FAILED(ID3D12Device_CreateComputePipelineState(B4.dv, &g, &IID_ID3D12PipelineState, (void **)&B4.ps))) return -1;
    D3D12_DESCRIPTOR_HEAP_DESC hd = { D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, V2_BR * 4, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0 }; if (FAILED(ID3D12Device_CreateDescriptorHeap(B4.dv, &hd, &IID_ID3D12DescriptorHeap, (void **)&B4.h))) return -1; B4.inc = ID3D12Device_GetDescriptorHandleIncrementSize(B4.dv, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    for (i = 0; i < V2_BR; i++) if (!(B4.ub[i] = v2_buf(B4.dv, D3D12_HEAP_TYPE_DEFAULT, n, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COMMON)) || !(B4.rb[i] = v2_buf(B4.dv, D3D12_HEAP_TYPE_READBACK, n, 0, D3D12_RESOURCE_STATE_COPY_DEST)) || FAILED(ID3D12Resource_Map(B4.rb[i], 0, NULL, (void **)&B4.map[i]))) return -1;
    for (i = 0; i < V2_BH; i++) if (!(H4.px[i] = malloc(n)) || !(H4.tl[i] = malloc(n / 64)) || !(H4.mx[i] = malloc(n / 64))) return -1;
    H4.phase = -1; HANDLE t = CreateThread(NULL, 0, v2_blink_thread, NULL, 0, NULL); if (!t) return -1; SetThreadPriority(t, THREAD_PRIORITY_BELOW_NORMAL); CloseHandle(t); return 1;
}
static void v2_blink_copy(ID3D12GraphicsCommandList *c, ID3D12Resource **foc, ID3D12Resource **per, uint32_t w, uint32_t h, DXGI_FORMAT vf) { /* vor dem Ausblenden des Rands; Bilder im Zustand RENDER_TARGET */
    int i, k = -1; static LONG mvLast; B4.cur = -1; if (!v2blink || V.phase < 0) return; if (!B4.st) { B4.st = v2_blink_init(w, h); logf_("V2: flash watcher %s", B4.st > 0 ? "ready" : "NOT possible"); } if (B4.st < 0 || B4.w != w || B4.h_ != h) return; B4.seq++;
    for (i = 0; i < V2_BR; i++) if (!B4.busy[i]) { k = i; break; } if (k < 0) return;
    D3D12_CPU_DESCRIPTOR_HANDLE ch; D3D12_GPU_DESCRIPTOR_HANDLE gh; ((void (STDMETHODCALLTYPE *)(ID3D12DescriptorHeap *, D3D12_CPU_DESCRIPTOR_HANDLE *))B4.h->lpVtbl->GetCPUDescriptorHandleForHeapStart)(B4.h, &ch); ((void (STDMETHODCALLTYPE *)(ID3D12DescriptorHeap *, D3D12_GPU_DESCRIPTOR_HANDLE *))B4.h->lpVtbl->GetGPUDescriptorHandleForHeapStart)(B4.h, &gh); ch.ptr += (SIZE_T)k * 4 * B4.inc; gh.ptr += (UINT64)k * 4 * B4.inc;
    ID3D12GraphicsCommandList_SetDescriptorHeaps(c, 1, &B4.h); ID3D12GraphicsCommandList_SetComputeRootSignature(c, B4.rs); ID3D12GraphicsCommandList_SetPipelineState(c, B4.ps); ID3D12GraphicsCommandList_SetComputeRootUnorderedAccessView(c, 2, ID3D12Resource_GetGPUVirtualAddress(B4.ub[k]));
    for (i = 0; i < 4; i++) { ID3D12Resource *r = i < 2 ? foc[i] : per[i - 2]; uint32_t q[3] = { w, h, (w / 4) * (h / 4) * 4 * i }; D3D12_SHADER_RESOURCE_VIEW_DESC sd = { vf, D3D12_SRV_DIMENSION_TEXTURE2D, D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Texture2D = { 0, 1 } }; ID3D12Device_CreateShaderResourceView(B4.dv, r, &sd, ch);
        v2_bar(c, r, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE); ID3D12GraphicsCommandList_SetComputeRoot32BitConstants(c, 0, 3, q, 0); ID3D12GraphicsCommandList_SetComputeRootDescriptorTable(c, 1, gh); ID3D12GraphicsCommandList_Dispatch(c, (w / 4 + 7) / 8, (h / 4 + 7) / 8, 1); v2_bar(c, r, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET); ch.ptr += B4.inc; gh.ptr += B4.inc; }
    v2_bar(c, B4.ub[k], D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE); ID3D12GraphicsCommandList_CopyResource(c, B4.rb[k], B4.ub[k]);
    V2Bi *n = &B4.in[k]; n->fn = g_fn; n->phase = V.phase; n->t = now(); n->moved = v2lutMove != mvLast; mvLast = v2lutMove; for (i = 0; i < 2; i++) { float m[4] = { 0 }; if (V.eyeW[i]) v2_place(V.eyeFov[i], V.view[i].fov, m); n->at[i][0] = m[0]; n->at[i][1] = m[1]; } B4.sq[k] = B4.seq; B4.cur = k;
}
static void v2_blink_go(uint64_t need) { if (B4.cur >= 0) { B4.need[B4.cur] = need; InterlockedExchange(&B4.busy[B4.cur], 2); B4.cur = -1; } }
