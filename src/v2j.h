/* Einstellungen der fertigen Mod und Farbkorrektur */
static struct { int dlss, in, out, eye, snd, meas, col[5], conv, test, mir, s3; } v2s = { DL_DLAA, 11, 6, 1, 1, 0, { 0 }, 1, 0, 1 }; static volatile LONG v2sNew; /* col: Belichtung, Helligkeit, Kontrast, Saettigung, Schaerfe */
static volatile LONG v2s3t; /* Testlauf: 0 Launcher, 1 aus, 2 voll */
static int v2_s3(void) { return 0; }
static void v2_settings(void) {
    static const int md[7] = { DL_DLAA, DL_DLAA, DL_PERF, DL_BAL, DL_QUAL, DL_DLAA, DL_UQ }; int a = v2s.dlss, b = v2s.in, c = v2s.out, d = v2s.meas, m, mi = v2s.mir;
    v2s.dlss = md[v2_get(L"Dlss", 5, 0, 6)]; m = v2_get(L"ModelFocus", 11, 0, 15); v2s.in = m == 6 || m == 10 ? m : 11; m = v2_get(L"ModelOutside", 6, 0, 15); v2s.out = m == 10 || m == 11 ? m : 6;
    v2s.eye = v2_get(L"EyeTracking", 1, 0, 1); v2s.conv = v2_get(L"DepthFocus", 1, 0, 1); v2s.snd = v2_get(L"FrozenSound", 1, 0, 1); v2s.meas = v2_get(L"Measure", 0, 0, 1); m = v2_get(L"Mirrors", 2, 0, 3); v2s.mir = m == 3 ? 4 : m == 2 ? 1 : m ? 3 : 2; /* 3 nach Blick, 2 voll, 1 weniger, 0 aus */
    v2s.col[0] = v2_get(L"Exposure", 0, -100, 100); v2s.col[1] = v2_get(L"Brightness", 0, -50, 50); v2s.col[2] = v2_get(L"Contrast", 0, -50, 50); v2s.col[3] = v2_get(L"Saturation", 0, -100, 100); v2s.col[4] = v2_get(L"Sharpness", 0, 0, 100);
    if (a != v2s.dlss || b != v2s.in || c != v2s.out || d != v2s.meas || mi != v2s.mir) InterlockedExchange(&v2sNew, 1); /* uebernimmt der Bildfaden */
    logf_("V2 settings: DLSS %d, models focus %d outside %d, eye tracking %d, depth %d, colour %d %d %d %d, sharpness %d", v2s.dlss, v2s.in, v2s.out, v2s.eye, v2s.conv, v2s.col[0], v2s.col[1], v2s.col[2], v2s.col[3], v2s.col[4]);
}
#include "v2gps.h"
static struct { int st; ID3D12Device *dv; ID3D12RootSignature *rs; ID3D12PipelineState *ps[2]; ID3D12DescriptorHeap *rtv, *srv; UINT ir, is; ID3D12Resource *t[4]; uint32_t z[4][2]; ID3D12CommandAllocator *al[V2_F]; ID3D12GraphicsCommandList *cl[V2_F]; ID3D12Fence *fe; uint64_t v, need[V2_F]; } C6;
static int v2_grade_init(void) {
    int i; if (!g_queue || FAILED(ID3D12CommandQueue_GetDevice(g_queue, &IID_ID3D12Device, (void **)&C6.dv))) return -1;
    HMODULE d3 = GetModuleHandleW(L"d3d12.dll"); PFN_D3D12_SERIALIZE_ROOT_SIGNATURE ser = d3 ? (PFN_D3D12_SERIALIZE_ROOT_SIGNATURE)GetProcAddress(d3, "D3D12SerializeRootSignature") : NULL; if (!ser) return -1;
    D3D12_DESCRIPTOR_RANGE rg = { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0 }; D3D12_ROOT_PARAMETER p[2] = { { .ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, .Constants = { 0, 0, 9 }, .ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL }, { .ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, .DescriptorTable = { 1, &rg }, .ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL } };
    D3D12_ROOT_SIGNATURE_DESC rd = { 2, p }; ID3DBlob *b = NULL, *e = NULL; if (FAILED(ser(&rd, D3D_ROOT_SIGNATURE_VERSION_1, &b, &e))) return -1;
    HRESULT r = ID3D12Device_CreateRootSignature(C6.dv, 0, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), &IID_ID3D12RootSignature, (void **)&C6.rs); ID3D10Blob_Release(b); if (FAILED(r)) return -1;
    D3D12_GRAPHICS_PIPELINE_STATE_DESC g = { 0 }; g.pRootSignature = C6.rs; g.VS.pShaderBytecode = v2vs; g.VS.BytecodeLength = sizeof v2vs; g.PS.pShaderBytecode = v2gps; g.PS.BytecodeLength = sizeof v2gps; g.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL; g.SampleMask = ~0u;
    g.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID; g.RasterizerState.CullMode = D3D12_CULL_MODE_NONE; g.RasterizerState.DepthClipEnable = TRUE; g.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE; g.NumRenderTargets = 1; g.SampleDesc.Count = 1;
    for (i = 0; i < 2; i++) { g.RTVFormats[0] = i ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM; if (FAILED(ID3D12Device_CreateGraphicsPipelineState(C6.dv, &g, &IID_ID3D12PipelineState, (void **)&C6.ps[i]))) return -1; }
    D3D12_DESCRIPTOR_HEAP_DESC h = { D3D12_DESCRIPTOR_HEAP_TYPE_RTV, V2_F * 4, 0, 0 }, k = { D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 4, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0 };
    if (FAILED(ID3D12Device_CreateDescriptorHeap(C6.dv, &h, &IID_ID3D12DescriptorHeap, (void **)&C6.rtv)) || FAILED(ID3D12Device_CreateDescriptorHeap(C6.dv, &k, &IID_ID3D12DescriptorHeap, (void **)&C6.srv)) || FAILED(ID3D12Device_CreateFence(C6.dv, 0, 0, &IID_ID3D12Fence, (void **)&C6.fe))) return -1;
    C6.ir = ID3D12Device_GetDescriptorHandleIncrementSize(C6.dv, D3D12_DESCRIPTOR_HEAP_TYPE_RTV); C6.is = ID3D12Device_GetDescriptorHandleIncrementSize(C6.dv, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    for (i = 0; i < V2_F; i++) if (FAILED(ID3D12Device_CreateCommandAllocator(C6.dv, D3D12_COMMAND_LIST_TYPE_DIRECT, &IID_ID3D12CommandAllocator, (void **)&C6.al[i])) || FAILED(ID3D12Device_CreateCommandList(C6.dv, 0, D3D12_COMMAND_LIST_TYPE_DIRECT, C6.al[i], NULL, &IID_ID3D12GraphicsCommandList, (void **)&C6.cl[i])) || FAILED(ID3D12GraphicsCommandList_Close(C6.cl[i]))) return -1;
    return 1;
}
static int v2_grade_size(const uint32_t (*z)[2]) { /* Zwischenbilder; bei neuer Groesse erst, wenn die Karte mit den alten fertig ist */
    int i; if (!memcmp(C6.z, z, sizeof C6.z)) return 1; if (ID3D12Fence_GetCompletedValue(C6.fe) < C6.v) return 0; memset(C6.z, 0, sizeof C6.z);
    for (i = 0; i < 4; i++) {
        if (C6.t[i]) { ID3D12Resource_Release(C6.t[i]); C6.t[i] = NULL; } D3D12_HEAP_PROPERTIES hp = { D3D12_HEAP_TYPE_DEFAULT }; D3D12_RESOURCE_DESC d = { D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, z[i][0], z[i][1], 1, 1, DXGI_FORMAT_R8G8B8A8_TYPELESS, { 1, 0 } };
        if (FAILED(ID3D12Device_CreateCommittedResource(C6.dv, &hp, 0, &d, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, NULL, &IID_ID3D12Resource, (void **)&C6.t[i]))) { C6.st = -1; return 0; }
        D3D12_SHADER_RESOURCE_VIEW_DESC v = { DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_SRV_DIMENSION_TEXTURE2D, D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING }; v.Texture2D.MipLevels = 1; ID3D12Device_CreateShaderResourceView(C6.dv, C6.t[i], &v, v2_cpu(C6.srv, i, C6.is));
    }
    memcpy(C6.z, z, sizeof C6.z); return 1;
}
static void v2_barrier(D3D12_RESOURCE_BARRIER *b, ID3D12Resource *r, D3D12_RESOURCE_STATES a, D3D12_RESOURCE_STATES z) { memset(b, 0, sizeof *b); b->Transition.pResource = r; b->Transition.Subresource = 0; b->Transition.StateBefore = a; b->Transition.StateAfter = z; }
static int v2_grade(ID3D12Resource **foc, ID3D12Resource **per) { /* alle im Zustand RENDER_TARGET und danach wieder; neutral = kostet nichts */
    int i, k, *s = v2s.col, s3 = v2_s3(); if (!s[0] && !s[1] && !s[2] && !s[3] && !s[4] && !s3) return 0; if (!C6.st) { C6.st = v2_grade_init(); logf_("V2: colour correction %s", C6.st > 0 ? "ready" : "NOT possible"); } if (C6.st < 0) return 0;
    ID3D12Resource *r[4] = { foc[0], foc[1], per[0], per[1] }; D3D12_RESOURCE_DESC d; uint32_t z[4][2]; for (i = 3; i >= 0; i--) { ((D3D12_RESOURCE_DESC *(STDMETHODCALLTYPE *)(ID3D12Resource *, D3D12_RESOURCE_DESC *))r[i]->lpVtbl->GetDesc)(r[i], &d); z[i][0] = (uint32_t)d.Width; z[i][1] = d.Height; }
    if ((d.Format < 27 || d.Format > 29) || !v2_grade_size(z)) return 0; uint64_t done = ID3D12Fence_GetCompletedValue(C6.fe); for (k = 0; k < V2_F; k++) if (C6.need[k] <= done) break; if (k == V2_F) return 0;
    int enc = d.Format == 29; ID3D12GraphicsCommandList *c = C6.cl[k]; if (FAILED(ID3D12CommandAllocator_Reset(C6.al[k])) || FAILED(ID3D12GraphicsCommandList_Reset(c, C6.al[k], C6.ps[enc]))) return 0;
    D3D12_RESOURCE_BARRIER b[8]; for (i = 0; i < 4; i++) { v2_barrier(b + 2 * i, r[i], D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE); v2_barrier(b + 2 * i + 1, C6.t[i], D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST); } ID3D12GraphicsCommandList_ResourceBarrier(c, 8, b);
    for (i = 0; i < 4; i++) { D3D12_TEXTURE_COPY_LOCATION z = { C6.t[i], D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX }, q = { r[i], D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX }; ID3D12GraphicsCommandList_CopyTextureRegion(c, &z, 0, 0, 0, &q, NULL); }
    for (i = 0; i < 4; i++) { v2_barrier(b + 2 * i, r[i], D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET); v2_barrier(b + 2 * i + 1, C6.t[i], D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE); } ID3D12GraphicsCommandList_ResourceBarrier(c, 8, b);
    D3D12_VIEWPORT vp_ = { 0, 0, (float)d.Width, (float)d.Height, 0, 1 }; D3D12_RECT sr = { 0, 0, (LONG)d.Width, (LONG)d.Height }; float q[9] = { (float)d.Width, (float)d.Height, powf(2, s[0] / 100.f), powf(2, -s[1] / 50.f), 1 + s[2] / 100.f, 1 + s[3] / 100.f, 0, (float)enc, s3 / 100.f };
    ID3D12GraphicsCommandList_SetDescriptorHeaps(c, 1, &C6.srv); ID3D12GraphicsCommandList_SetGraphicsRootSignature(c, C6.rs); ID3D12GraphicsCommandList_IASetPrimitiveTopology(c, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    D3D12_GPU_DESCRIPTOR_HANDLE g0; ((void (STDMETHODCALLTYPE *)(ID3D12DescriptorHeap *, D3D12_GPU_DESCRIPTOR_HANDLE *))C6.srv->lpVtbl->GetGPUDescriptorHandleForHeapStart)(C6.srv, &g0);
    for (i = 0; i < 4; i++) { /* Schaerfe nur im Fokus, aussen wuerde sie nur Flimmern verstaerken */
        D3D12_CPU_DESCRIPTOR_HANDLE t = v2_cpu(C6.rtv, k * 4 + i, C6.ir); D3D12_RENDER_TARGET_VIEW_DESC vd = { enc ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RTV_DIMENSION_TEXTURE2D }; D3D12_GPU_DESCRIPTOR_HANDLE g = g0; g.ptr += (UINT64)i * C6.is; q[6] = i < 2 ? s[4] / 100.f : 0; q[0] = vp_.Width = (float)z[i][0]; q[1] = vp_.Height = (float)z[i][1]; sr.right = (LONG)z[i][0]; sr.bottom = (LONG)z[i][1]; ID3D12GraphicsCommandList_RSSetViewports(c, 1, &vp_); ID3D12GraphicsCommandList_RSSetScissorRects(c, 1, &sr);
        ID3D12Device_CreateRenderTargetView(C6.dv, r[i], &vd, t); ID3D12GraphicsCommandList_OMSetRenderTargets(c, 1, &t, FALSE, NULL); ID3D12GraphicsCommandList_SetGraphicsRoot32BitConstants(c, 0, 9, q, 0); ID3D12GraphicsCommandList_SetGraphicsRootDescriptorTable(c, 1, g); ID3D12GraphicsCommandList_DrawInstanced(c, 3, 1, 0, 0);
    }
    if (FAILED(ID3D12GraphicsCommandList_Close(c))) { C6.st = -1; return 0; } ID3D12CommandList *l = (ID3D12CommandList *)c; ID3D12CommandQueue_ExecuteCommandLists(g_queue, 1, &l); C6.need[k] = ++C6.v; ID3D12CommandQueue_Signal(g_queue, C6.fe, C6.v); return 1;
}
