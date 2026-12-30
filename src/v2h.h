/* Runde Ecken am Fokus und verdeckte Ecken der Linse.
 * Ein Ratenbild (ein Punkt je 16x16 Bildpunkte) sagt der Grafikkarte, wo sie grob rechnen darf:
 *  Fokus: wo die Deckkraft 0 ist (runde Ecken, Rand) 4x4, wo sie klein ist 2x2, sonst voll.
 *  Umgebung: was die Linse laut Brillensoftware nie zeigt 4x4.
 * Das Bild bleibt ueberall gefuellt, daher aendern sich Helligkeit, DLSS und Verdeckungspruefung nicht.
 * Die Bilder aendern sich waehrend der Fahrt nicht: einmal am Bildanfang anlegen, ueber einen eigenen Auftrag fuellen, danach nur noch lesen. */
#define V2_LOW .35f
static volatile LONG v2round, v2hidden, v2imgN;
static struct { int st, w, h, pw, ph, edge, rnd, tw, th; float fov[2][4]; ID3D12Resource *t[3], *up; ID3D12CommandAllocator *al; ID3D12GraphicsCommandList *cl; uint32_t n[3][3]; } I5; /* 0, 1 Umgebung, 2 Fokus */
static int v2_caps(ID3D12Device *dv) {
    D3D12_FEATURE_DATA_D3D12_OPTIONS6 o = { 0 }; if (g_cap.tier >= 0 || !dv) return g_cap.tier; int t = 0;
    if (SUCCEEDED(ID3D12Device_CheckFeatureSupport(dv, D3D12_FEATURE_D3D12_OPTIONS6, &o, sizeof o))) { t = o.VariableShadingRateTier; g_cap.tile = o.ShadingRateImageTileSize; g_cap.extra = o.AdditionalShadingRatesSupported; }
    logf_("V2: shading rate tier %d, tile %d, 4x4 %s", t, g_cap.tile, g_cap.extra ? "yes" : "no"); return g_cap.tier = t;
}
static float v2_smooth(float x) { x = x < 0 ? 0 : x > 1 ? 1 : x; return x * x * (3 - 2 * x); }
static float v2_alpha(float x, float y, float w, float h, float edge, float rnd) { /* gleiche Formel wie in fade.hlsl; rnd 0 eckig bis 1 ganz rund */
    float a = v2_smooth((fminf(x, w - x) - 4) / (edge * w)) * v2_smooth((fminf(y, h - y) - 4) / (edge * h)); if (rnd <= 0) return a;
    float hx = w / 2 - 4, hy = h / 2 - 4, r = (hx < hy ? hx : hy) * rnd, qx = fabsf(x - w / 2) - hx + r, qy = fabsf(y - h / 2) - hy + r, ax = qx > 0 ? qx : 0, ay = qy > 0 ? qy : 0, m = qx > qy ? qx : qy;
    return fminf(a, v2_smooth((r - sqrtf(ax * ax + ay * ay) - (m < 0 ? m : 0)) / (edge * (w < h ? w : h))));
}
typedef struct { int32_t type; void *next; uint32_t vc, vn; float *v; uint32_t ic, in; uint32_t *i; } V2Mask;
static V2Mask v2_mask_get(int e) { /* Dreiecke, die die Linse nicht zeigt; Punkte als Tangens */
    typedef XrResult (*Fg)(XrHandle, int32_t, uint32_t, int32_t, V2Mask *); static Fg f; V2Mask m = { 1000031000 }; XF((XrHandle, const char *, void **), xrGetInstanceProcAddr); if (!v2maskExt || !p_xrGetInstanceProcAddr || !V.sess) return m;
    if (!f && (p_xrGetInstanceProcAddr(g_inst, "xrGetVisibilityMaskKHR", (void **)&f) < 0 || !f)) { f = NULL; return m; }
    if (f(V.sess, 2, e, 1, &m) < 0 || !m.vn || !m.in || m.vn > 100000 || m.in > 300000) { m.vn = m.in = 0; return m; }
    m.vc = m.vn; m.ic = m.in; m.v = malloc(m.vc * 8); m.i = malloc(m.ic * 4);
    if (!m.v || !m.i || f(V.sess, 2, e, 1, &m) < 0 || m.vn > m.vc || m.in > m.ic) { free(m.v); free(m.i); memset(&m, 0, sizeof m); } return m;
}
static int v2_mask_hit(const V2Mask *m, float x, float y) {
    uint32_t k; for (k = 0; k + 2 < m->in; k += 3) { const uint32_t *i = m->i + k; if (i[0] >= m->vn || i[1] >= m->vn || i[2] >= m->vn) continue; const float *a = m->v + 2 * i[0], *b = m->v + 2 * i[1], *c = m->v + 2 * i[2];
        float p = (b[0] - a[0]) * (y - a[1]) - (b[1] - a[1]) * (x - a[0]), q = (c[0] - b[0]) * (y - b[1]) - (c[1] - b[1]) * (x - b[0]), r = (a[0] - c[0]) * (y - c[1]) - (a[1] - c[1]) * (x - c[0]);
        if ((p >= -1e-7f && q >= -1e-7f && r >= -1e-7f) || (p <= 1e-7f && q <= 1e-7f && r <= 1e-7f)) return 1; }
    return 0;
}
static void v2_img_focus(uint8_t *o, int pitch, int tw, int th, int tile, int w, int h, float edge, float rnd, uint32_t *n) {
    int x, y, i; for (y = 0; y < th; y++) for (x = 0; x < tw; x++) { float a = 0; for (i = 0; i < 25; i++) { float b = v2_alpha((x + (i % 5) / 4.f) * tile, (y + (i / 5) / 4.f) * tile, (float)w, (float)h, edge, rnd); if (b > a) a = b; }
        i = a <= 0 ? 2 : a < V2_LOW ? 1 : 0; o[y * pitch + x] = (uint8_t)(i * 5); n[i]++; }
}
static void v2_img_outer(uint8_t *o, int pitch, int tw, int th, int tile, int w, int h, const float *fov, const V2Mask *m, uint32_t *n) { /* nur Kacheln, die samt einer Kachel Abstand verdeckt sind */
    float l = tanf(fov[0]), r = tanf(fov[1]), u = tanf(fov[2]), d = tanf(fov[3]); int x, y, i;
    for (y = 0; y < th; y++) for (x = 0; x < tw; x++) { int hid = m->in > 0; for (i = 0; hid && i < 9; i++) { float px = (x + .5f + (i % 3 - 1) * 1.5f) * tile, py = (y + .5f + (i / 3 - 1) * 1.5f) * tile; px = px < .5f ? .5f : px > w - .5f ? w - .5f : px; py = py < .5f ? .5f : py > h - .5f ? h - .5f : py; hid = v2_mask_hit(m, l + px / w * (r - l), u - py / h * (u - d)); }
        o[y * pitch + x] = hid ? 10 : 0; n[hid ? 2 : 0]++; }
}
static void v2_images(void) { /* Hauptfaden, Bildanfang, vier Ansichten aktiv */
    int i, e, tile; uint8_t *p = NULL; LONG rn = v2round; if (I5.st < 0 || !g_queue || !V.w || !V.h) return;
    uint32_t ow = V.pw ? V.pw : V.w, oh = V.ph ? V.ph : V.h; if (I5.st > 0 && I5.w == (int)V.w && I5.h == (int)V.h && I5.pw == (int)ow && I5.ph == (int)oh && I5.edge == V.edge && I5.rnd == (int)rn && !memcmp(I5.fov, V.eyeFov, sizeof I5.fov)) return;
    static int redo; if (I5.st > 0 && ++redo > 12) return; /* hoechstens ein paar Aenderungen (Groesse, Rand, Augenabstand); alte Bilder bleiben, die Karte koennte sie noch lesen */
    ID3D12Device *dv = NULL; if (FAILED(ID3D12CommandQueue_GetDevice(g_queue, &IID_ID3D12Device, (void **)&dv))) return; I5.st = -1;
    if (v2_caps(dv) < 2 || !g_cap.extra || (tile = g_cap.tile) < 1) { logf_("V2: round corners save nothing on this graphics card"); ID3D12Device_Release(dv); return; }
    int mw = ow > V.w ? ow : V.w, mh = oh > V.h ? oh : V.h, tw, th, pitch = ((mw + tile - 1) / tile + 255) & ~255, mt = (mh + tile - 1) / tile; ID3D12Resource *t[3] = { 0 }; memset(I5.n, 0, sizeof I5.n); int ok = 1;
    ID3D12Resource *up = v2_buf(dv, D3D12_HEAP_TYPE_UPLOAD, (UINT64)pitch * mt * 3, 0, D3D12_RESOURCE_STATE_GENERIC_READ); ok = up && SUCCEEDED(ID3D12Resource_Map(up, 0, NULL, (void **)&p));
    ok = ok && SUCCEEDED(ID3D12Device_CreateCommandAllocator(dv, D3D12_COMMAND_LIST_TYPE_DIRECT, &IID_ID3D12CommandAllocator, (void **)&I5.al)) && SUCCEEDED(ID3D12Device_CreateCommandList(dv, 0, D3D12_COMMAND_LIST_TYPE_DIRECT, I5.al, NULL, &IID_ID3D12GraphicsCommandList, (void **)&I5.cl));
    for (e = 0; ok && e < 3; e++) {
        tw = ((e == 2 ? V.w : ow) + tile - 1) / tile; th = ((e == 2 ? V.h : oh) + tile - 1) / tile;
        D3D12_HEAP_PROPERTIES hp = { D3D12_HEAP_TYPE_DEFAULT }; D3D12_RESOURCE_DESC d = { D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, tw, th, 1, 1, DXGI_FORMAT_R8_UINT, { 1, 0 } }; uint8_t *o = p + (size_t)pitch * mt * e;
        if (FAILED(ID3D12Device_CreateCommittedResource(dv, &hp, 0, &d, D3D12_RESOURCE_STATE_COPY_DEST, NULL, &IID_ID3D12Resource, (void **)&t[e]))) { ok = 0; break; }
        if (e == 2) v2_img_focus(o, pitch, tw, th, tile, V.w, V.h, (V.edge < 3 ? 3 : V.edge) / 100.f, rn / 100.f, I5.n[2]);
        else { V2Mask m = v2_mask_get(e); v2_img_outer(o, pitch, tw, th, tile, ow, oh, V.eyeFov[e], &m, I5.n[e]); free(m.v); free(m.i); }
        D3D12_TEXTURE_COPY_LOCATION a = { t[e], D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX }, b = { up, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT }; b.PlacedFootprint.Offset = (UINT64)pitch * mt * e; b.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8_UINT; b.PlacedFootprint.Footprint.Width = tw; b.PlacedFootprint.Footprint.Height = th; b.PlacedFootprint.Footprint.Depth = 1; b.PlacedFootprint.Footprint.RowPitch = pitch;
        ID3D12GraphicsCommandList_CopyTextureRegion(I5.cl, &a, 0, 0, 0, &b, NULL); v2_bar(I5.cl, t[e], D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_SHADING_RATE_SOURCE);
    }
    if (ok && SUCCEEDED(ID3D12GraphicsCommandList_Close(I5.cl))) {
        ID3D12CommandList *l = (ID3D12CommandList *)I5.cl; ID3D12CommandQueue_ExecuteCommandLists(g_queue, 1, &l); I5.w = V.w; I5.h = V.h; I5.pw = ow; I5.ph = oh; tw = (V.w + tile - 1) / tile; th = (V.h + tile - 1) / tile; I5.edge = V.edge; I5.rnd = rn; memcpy(I5.fov, V.eyeFov, sizeof I5.fov); I5.tw = tw; I5.th = th; for (i = 0; i < 3; i++) I5.t[i] = t[i]; MemoryBarrier(); I5.st = 1; i = tw * th; int io = ((ow + tile - 1) / tile) * ((oh + tile - 1) / tile);
        logf_("V2: coarser edge ready, focus: %u %% at 4x4, %u %% at 2x2; hidden by the lens: left %u %%, right %u %% (mask %s)", 100 * I5.n[2][2] / i, 100 * I5.n[2][1] / i, 100 * I5.n[0][2] / io, 100 * I5.n[1][2] / io, v2maskExt ? "supported" : "NOT supported");
    } else logf_("V2: round corners NOT possible");
    ID3D12Device_Release(dv);
}
static ID3D12Resource *v2_img(int view) { /* Ratenbild fuer diese Ansicht oder nichts */
    if (I5.st <= 0 || !V.four || (LONG)t_pass.w != (view > 2 ? I5.w : I5.pw) || (LONG)t_pass.h != (view > 2 ? I5.h : I5.ph)) return NULL;
    return view >= 3 ? ((v2round || (v2rim && v2rimOn && v2s.in != 6 /* F blitzt zusammen mit groberer Einfaerbung */)) && I5.rnd == (int)v2round && I5.edge == V.edge && V.fade ? I5.t[2] : NULL) : view >= 0 && view < 2 && v2hidden && I5.n[view][2] ? I5.t[view] : NULL;
}
