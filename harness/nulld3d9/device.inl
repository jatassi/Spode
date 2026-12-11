// The device. Included by nulld3d9.cpp after the resource types.
// It keeps the state a caller can read back and counts presented frames. Drawing does nothing.

template <class T> static void Ref(T* p) { if (p) p->AddRef(); }

struct Device : Obj<IDirect3DDevice9, &IID_IDirect3DDevice9> {
    IDirect3D9* d3d; HWND window; DWORD flags; SwapChain* chain; Surface* autoDepth = nullptr;
    IDirect3DSurface9* rt[4] = {}; IDirect3DSurface9* depth = nullptr;
    IDirect3DBaseTexture9* tex[32] = {};
    struct Stream { IDirect3DVertexBuffer9* vb; UINT offset, stride, freq; } stream[16] = {};
    IDirect3DIndexBuffer9* ib = nullptr; IDirect3DVertexDeclaration9* decl = nullptr;
    IDirect3DVertexShader9* vs = nullptr; IDirect3DPixelShader9* ps = nullptr;
    D3DVIEWPORT9 vp{}; RECT scissor{}; D3DMATERIAL9 material{}; DWORD fvf = 0;
    DWORD rs[256] = {}, tss[8][33] = {}, ss[32][14] = {};
    D3DMATRIX xf[512] = {};
    float vsF[256][4] = {}, psF[224][4] = {}, clip[6][4] = {}, npatch = 0;
    int vsI[16][4] = {}, psI[16][4] = {}; BOOL vsB[16] = {}, psB[16] = {}, softwareVP = FALSE;
    unsigned long long frames = 0; DWORD lastTick = 0; unsigned long long lastFrames = 0;

    Device(IDirect3D9* parent, HWND w, DWORD f, D3DPRESENT_PARAMETERS* pp) : d3d(parent), window(w), flags(f) {
        d3d->AddRef();
        chain = nullptr;
        Build(pp);
    }
    // The device is never freed. A program may release it before its last resource, and each
    // resource tells the device when it dies.
    STDMETHOD_(ULONG, Release)() override { LONG n = InterlockedDecrement(&rc); if (n < 0) rc = n = 0; return n; }
    void Build(D3DPRESENT_PARAMETERS* pp) {
        chain = new SwapChain(this, *pp);
        pp->BackBufferWidth = chain->pp.BackBufferWidth; pp->BackBufferHeight = chain->pp.BackBufferHeight;
        pp->BackBufferFormat = chain->pp.BackBufferFormat;
        if (!pp->BackBufferCount) pp->BackBufferCount = chain->pp.BackBufferCount = 1;
        rt[0] = chain->back;
        if (pp->EnableAutoDepthStencil)
            depth = autoDepth = new Surface(this, pp->BackBufferWidth, pp->BackBufferHeight, pp->AutoDepthStencilFormat, D3DUSAGE_DEPTHSTENCIL, D3DPOOL_DEFAULT);
        vp = {0, 0, pp->BackBufferWidth, pp->BackBufferHeight, 0.0f, 1.0f};
        scissor = {0, 0, (LONG)pp->BackBufferWidth, (LONG)pp->BackBufferHeight};
    }
    void Drop() {
        // The device's own surfaces hold no reference on the device, so they are deleted directly.
        Surface* d = autoDepth; SwapChain* c = chain;
        autoDepth = nullptr; chain = nullptr; depth = nullptr;
        for (auto& r : rt) r = nullptr;
        if (d) d->Obj::Release();
        if (c) c->Obj::Release();
    }
    // Called when an object dies, so no binding is left pointing at freed memory.
    void Forget(void* o) {
        for (auto& r : rt) if ((void*)r == o) r = nullptr;
        if ((void*)depth == o) depth = nullptr;
        for (auto& t : tex) if ((void*)t == o) t = nullptr;
        for (auto& s : stream) if ((void*)s.vb == o) s.vb = nullptr;
        if ((void*)ib == o) ib = nullptr;
        if ((void*)decl == o) decl = nullptr;
        if ((void*)vs == o) vs = nullptr;
        if ((void*)ps == o) ps = nullptr;
    }
    void CountFrame() {
        ++frames;
        DWORD now = GetTickCount();
        if (!lastTick) lastTick = now;
        if (now - lastTick >= 2000) {
            fprintf(stderr, "nulld3d9: frame %llu, %.1f fps\n", frames, (frames - lastFrames) * 1000.0 / (now - lastTick));
            lastTick = now; lastFrames = frames;
        }
    }
    static int Slot(DWORD sampler) {   // samplers 0..15 and the vertex samplers D3DVERTEXTEXTURESAMPLER0..3
        if (sampler < 16) return (int)sampler;
        if (sampler >= D3DVERTEXTEXTURESAMPLER0 && sampler <= D3DVERTEXTEXTURESAMPLER3) return 16 + (int)(sampler - D3DVERTEXTEXTURESAMPLER0);
        return -1;
    }
    static int Xf(D3DTRANSFORMSTATETYPE t) { return (UINT)t < 512 ? (int)t : 0; }

    STDMETHOD(TestCooperativeLevel)() override OK
    STDMETHOD_(UINT, GetAvailableTextureMem)() override { return 512u << 20; }
    STDMETHOD(EvictManagedResources)() override OK
    STDMETHOD(GetDirect3D)(IDirect3D9** out) override { d3d->AddRef(); *out = d3d; return D3D_OK; }
    STDMETHOD(GetDeviceCaps)(D3DCAPS9* c) override { FillCaps(c); return D3D_OK; }
    STDMETHOD(GetDisplayMode)(UINT, D3DDISPLAYMODE* m) override { return chain->GetDisplayMode(m); }
    STDMETHOD(GetCreationParameters)(D3DDEVICE_CREATION_PARAMETERS* p) override {
        p->AdapterOrdinal = 0; p->DeviceType = D3DDEVTYPE_HAL; p->hFocusWindow = window; p->BehaviorFlags = flags;
        return D3D_OK;
    }
    STDMETHOD(SetCursorProperties)(UINT, UINT, IDirect3DSurface9*) override OK
    STDMETHOD_(void, SetCursorPosition)(int, int, DWORD) override {}
    STDMETHOD_(BOOL, ShowCursor)(BOOL) override { return FALSE; }
    STDMETHOD(CreateAdditionalSwapChain)(D3DPRESENT_PARAMETERS* pp, IDirect3DSwapChain9** out) override { *out = new SwapChain(this, *pp); return D3D_OK; }
    STDMETHOD(GetSwapChain)(UINT, IDirect3DSwapChain9** out) override { chain->AddRef(); *out = chain; return D3D_OK; }
    STDMETHOD_(UINT, GetNumberOfSwapChains)() override { return 1; }
    STDMETHOD(Reset)(D3DPRESENT_PARAMETERS* pp) override {
        fprintf(stderr, "nulld3d9: Reset %ux%u\n", pp->BackBufferWidth, pp->BackBufferHeight);
        Drop(); Build(pp); return D3D_OK;
    }
    STDMETHOD(Present)(const RECT*, const RECT*, HWND, const RGNDATA*) override { CountFrame(); return D3D_OK; }
    STDMETHOD(GetBackBuffer)(UINT, UINT i, D3DBACKBUFFER_TYPE t, IDirect3DSurface9** out) override { return chain->GetBackBuffer(i, t, out); }
    STDMETHOD(GetRasterStatus)(UINT, D3DRASTER_STATUS* s) override { return chain->GetRasterStatus(s); }
    STDMETHOD(SetDialogBoxMode)(BOOL) override OK
    STDMETHOD_(void, SetGammaRamp)(UINT, DWORD, const D3DGAMMARAMP*) override {}
    STDMETHOD_(void, GetGammaRamp)(UINT, D3DGAMMARAMP* g) override {
        for (int i = 0; i < 256; ++i) g->red[i] = g->green[i] = g->blue[i] = (WORD)(i * 257);
    }
    STDMETHOD(CreateTexture)(UINT w, UINT h, UINT n, DWORD usage, D3DFORMAT f, D3DPOOL pool, IDirect3DTexture9** out, HANDLE*) override { *out = new Texture(this, w, h, n, usage, f, pool); return D3D_OK; }
    STDMETHOD(CreateVolumeTexture)(UINT w, UINT h, UINT d, UINT n, DWORD usage, D3DFORMAT f, D3DPOOL pool, IDirect3DVolumeTexture9** out, HANDLE*) override { *out = new VolumeTexture(this, w, h, d, n, usage, f, pool); return D3D_OK; }
    STDMETHOD(CreateCubeTexture)(UINT e, UINT n, DWORD usage, D3DFORMAT f, D3DPOOL pool, IDirect3DCubeTexture9** out, HANDLE*) override { *out = new CubeTexture(this, e, n, usage, f, pool); return D3D_OK; }
    STDMETHOD(CreateVertexBuffer)(UINT size, DWORD usage, DWORD fvfCode, D3DPOOL pool, IDirect3DVertexBuffer9** out, HANDLE*) override { *out = new VertexBuffer(this, size, usage, fvfCode, pool); return D3D_OK; }
    STDMETHOD(CreateIndexBuffer)(UINT size, DWORD usage, D3DFORMAT f, D3DPOOL pool, IDirect3DIndexBuffer9** out, HANDLE*) override { *out = new IndexBuffer(this, size, usage, f, pool); return D3D_OK; }
    STDMETHOD(CreateRenderTarget)(UINT w, UINT h, D3DFORMAT f, D3DMULTISAMPLE_TYPE, DWORD, BOOL, IDirect3DSurface9** out, HANDLE*) override { *out = new Surface(this, w, h, f, D3DUSAGE_RENDERTARGET, D3DPOOL_DEFAULT); return D3D_OK; }
    STDMETHOD(CreateDepthStencilSurface)(UINT w, UINT h, D3DFORMAT f, D3DMULTISAMPLE_TYPE, DWORD, BOOL, IDirect3DSurface9** out, HANDLE*) override { *out = new Surface(this, w, h, f, D3DUSAGE_DEPTHSTENCIL, D3DPOOL_DEFAULT); return D3D_OK; }
    STDMETHOD(UpdateSurface)(IDirect3DSurface9*, const RECT*, IDirect3DSurface9*, const POINT*) override OK
    STDMETHOD(UpdateTexture)(IDirect3DBaseTexture9*, IDirect3DBaseTexture9*) override OK
    STDMETHOD(GetRenderTargetData)(IDirect3DSurface9*, IDirect3DSurface9*) override OK   // the target keeps its zeros
    STDMETHOD(GetFrontBufferData)(UINT, IDirect3DSurface9*) override OK
    STDMETHOD(StretchRect)(IDirect3DSurface9*, const RECT*, IDirect3DSurface9*, const RECT*, D3DTEXTUREFILTERTYPE) override OK
    STDMETHOD(ColorFill)(IDirect3DSurface9*, const RECT*, D3DCOLOR) override OK
    STDMETHOD(CreateOffscreenPlainSurface)(UINT w, UINT h, D3DFORMAT f, D3DPOOL pool, IDirect3DSurface9** out, HANDLE*) override { *out = new Surface(this, w, h, f, 0, pool); return D3D_OK; }
    STDMETHOD(SetRenderTarget)(DWORD i, IDirect3DSurface9* s) override {
        if (i >= 4 || (i == 0 && !s)) return D3DERR_INVALIDCALL;
        rt[i] = s;
        if (i == 0) {
            D3DSURFACE_DESC d; s->GetDesc(&d);
            vp = {0, 0, d.Width, d.Height, 0.0f, 1.0f};
            scissor = {0, 0, (LONG)d.Width, (LONG)d.Height};
        }
        return D3D_OK;
    }
    STDMETHOD(GetRenderTarget)(DWORD i, IDirect3DSurface9** out) override {
        if (i >= 4 || !rt[i]) { *out = nullptr; return D3DERR_NOTFOUND; }
        Ref(*out = rt[i]); return D3D_OK;
    }
    STDMETHOD(SetDepthStencilSurface)(IDirect3DSurface9* s) override { depth = s; return D3D_OK; }
    STDMETHOD(GetDepthStencilSurface)(IDirect3DSurface9** out) override {
        if (!depth) { *out = nullptr; return D3DERR_NOTFOUND; }
        Ref(*out = depth); return D3D_OK;
    }
    STDMETHOD(BeginScene)() override OK
    STDMETHOD(EndScene)() override OK
    STDMETHOD(Clear)(DWORD, const D3DRECT*, DWORD, D3DCOLOR, float, DWORD) override OK
    STDMETHOD(SetTransform)(D3DTRANSFORMSTATETYPE t, const D3DMATRIX* m) override { xf[Xf(t)] = *m; return D3D_OK; }
    STDMETHOD(GetTransform)(D3DTRANSFORMSTATETYPE t, D3DMATRIX* m) override { *m = xf[Xf(t)]; return D3D_OK; }
    STDMETHOD(MultiplyTransform)(D3DTRANSFORMSTATETYPE, const D3DMATRIX*) override OK
    STDMETHOD(SetViewport)(const D3DVIEWPORT9* v) override { vp = *v; return D3D_OK; }
    STDMETHOD(GetViewport)(D3DVIEWPORT9* v) override { *v = vp; return D3D_OK; }
    STDMETHOD(SetMaterial)(const D3DMATERIAL9* m) override { material = *m; return D3D_OK; }
    STDMETHOD(GetMaterial)(D3DMATERIAL9* m) override { *m = material; return D3D_OK; }
    STDMETHOD(SetLight)(DWORD, const D3DLIGHT9*) override OK
    STDMETHOD(GetLight)(DWORD, D3DLIGHT9*) override { return D3DERR_INVALIDCALL; }
    STDMETHOD(LightEnable)(DWORD, BOOL) override OK
    STDMETHOD(GetLightEnable)(DWORD, BOOL*) override { return D3DERR_INVALIDCALL; }
    STDMETHOD(SetClipPlane)(DWORD i, const float* p) override { if (i < 6) memcpy(clip[i], p, 16); return D3D_OK; }
    STDMETHOD(GetClipPlane)(DWORD i, float* p) override { if (i >= 6) return D3DERR_INVALIDCALL; memcpy(p, clip[i], 16); return D3D_OK; }
    STDMETHOD(SetRenderState)(D3DRENDERSTATETYPE s, DWORD v) override { if ((UINT)s < 256) rs[s] = v; return D3D_OK; }
    STDMETHOD(GetRenderState)(D3DRENDERSTATETYPE s, DWORD* v) override { *v = (UINT)s < 256 ? rs[s] : 0; return D3D_OK; }
    STDMETHOD(CreateStateBlock)(D3DSTATEBLOCKTYPE, IDirect3DStateBlock9** out) override { *out = new StateBlock(this); return D3D_OK; }
    STDMETHOD(BeginStateBlock)() override OK
    STDMETHOD(EndStateBlock)(IDirect3DStateBlock9** out) override { *out = new StateBlock(this); return D3D_OK; }
    STDMETHOD(SetClipStatus)(const D3DCLIPSTATUS9*) override OK
    STDMETHOD(GetClipStatus)(D3DCLIPSTATUS9* c) override { memset(c, 0, sizeof *c); return D3D_OK; }
    STDMETHOD(GetTexture)(DWORD s, IDirect3DBaseTexture9** out) override {
        int i = Slot(s);
        if (i < 0) return D3DERR_INVALIDCALL;
        Ref(*out = tex[i]); return D3D_OK;
    }
    STDMETHOD(SetTexture)(DWORD s, IDirect3DBaseTexture9* t) override { int i = Slot(s); if (i >= 0) tex[i] = t; return D3D_OK; }
    STDMETHOD(GetTextureStageState)(DWORD st, D3DTEXTURESTAGESTATETYPE t, DWORD* v) override { *v = st < 8 && (UINT)t < 33 ? tss[st][t] : 0; return D3D_OK; }
    STDMETHOD(SetTextureStageState)(DWORD st, D3DTEXTURESTAGESTATETYPE t, DWORD v) override { if (st < 8 && (UINT)t < 33) tss[st][t] = v; return D3D_OK; }
    STDMETHOD(GetSamplerState)(DWORD s, D3DSAMPLERSTATETYPE t, DWORD* v) override { int i = Slot(s); *v = i >= 0 && (UINT)t < 14 ? ss[i][t] : 0; return D3D_OK; }
    STDMETHOD(SetSamplerState)(DWORD s, D3DSAMPLERSTATETYPE t, DWORD v) override { int i = Slot(s); if (i >= 0 && (UINT)t < 14) ss[i][t] = v; return D3D_OK; }
    STDMETHOD(ValidateDevice)(DWORD* passes) override { if (passes) *passes = 1; return D3D_OK; }
    STDMETHOD(SetPaletteEntries)(UINT, const PALETTEENTRY*) override OK
    STDMETHOD(GetPaletteEntries)(UINT, PALETTEENTRY*) override { return D3DERR_INVALIDCALL; }
    STDMETHOD(SetCurrentTexturePalette)(UINT) override OK
    STDMETHOD(GetCurrentTexturePalette)(UINT* p) override { *p = 0; return D3D_OK; }
    STDMETHOD(SetScissorRect)(const RECT* r) override { scissor = *r; return D3D_OK; }
    STDMETHOD(GetScissorRect)(RECT* r) override { *r = scissor; return D3D_OK; }
    STDMETHOD(SetSoftwareVertexProcessing)(BOOL b) override { softwareVP = b; return D3D_OK; }
    STDMETHOD_(BOOL, GetSoftwareVertexProcessing)() override { return softwareVP; }
    STDMETHOD(SetNPatchMode)(float n) override { npatch = n; return D3D_OK; }
    STDMETHOD_(float, GetNPatchMode)() override { return npatch; }
    STDMETHOD(DrawPrimitive)(D3DPRIMITIVETYPE, UINT, UINT) override OK
    STDMETHOD(DrawIndexedPrimitive)(D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT) override OK
    STDMETHOD(DrawPrimitiveUP)(D3DPRIMITIVETYPE, UINT, const void*, UINT) override OK
    STDMETHOD(DrawIndexedPrimitiveUP)(D3DPRIMITIVETYPE, UINT, UINT, UINT, const void*, D3DFORMAT, const void*, UINT) override OK
    STDMETHOD(ProcessVertices)(UINT, UINT, UINT, IDirect3DVertexBuffer9*, IDirect3DVertexDeclaration9*, DWORD) override OK
    STDMETHOD(CreateVertexDeclaration)(const D3DVERTEXELEMENT9* e, IDirect3DVertexDeclaration9** out) override { *out = new VertexDecl(this, e); return D3D_OK; }
    STDMETHOD(SetVertexDeclaration)(IDirect3DVertexDeclaration9* d) override { decl = d; return D3D_OK; }
    STDMETHOD(GetVertexDeclaration)(IDirect3DVertexDeclaration9** out) override { Ref(*out = decl); return D3D_OK; }
    STDMETHOD(SetFVF)(DWORD f) override { fvf = f; return D3D_OK; }
    STDMETHOD(GetFVF)(DWORD* f) override { *f = fvf; return D3D_OK; }
    STDMETHOD(CreateVertexShader)(const DWORD* code, IDirect3DVertexShader9** out) override { *out = new VertexShader(this, code); return D3D_OK; }
    STDMETHOD(SetVertexShader)(IDirect3DVertexShader9* s) override { vs = s; return D3D_OK; }
    STDMETHOD(GetVertexShader)(IDirect3DVertexShader9** out) override { Ref(*out = vs); return D3D_OK; }
    STDMETHOD(SetVertexShaderConstantF)(UINT r, const float* d, UINT n) override { if (r <= 256 && n <= 256 - r) memcpy(vsF[r], d, n * 16); return D3D_OK; }
    STDMETHOD(GetVertexShaderConstantF)(UINT r, float* d, UINT n) override { if (r > 256 || n > 256 - r) return D3DERR_INVALIDCALL; memcpy(d, vsF[r], n * 16); return D3D_OK; }
    STDMETHOD(SetVertexShaderConstantI)(UINT r, const int* d, UINT n) override { if (r <= 16 && n <= 16 - r) memcpy(vsI[r], d, n * 16); return D3D_OK; }
    STDMETHOD(GetVertexShaderConstantI)(UINT r, int* d, UINT n) override { if (r > 16 || n > 16 - r) return D3DERR_INVALIDCALL; memcpy(d, vsI[r], n * 16); return D3D_OK; }
    STDMETHOD(SetVertexShaderConstantB)(UINT r, const BOOL* d, UINT n) override { if (r <= 16 && n <= 16 - r) memcpy(vsB + r, d, n * 4); return D3D_OK; }
    STDMETHOD(GetVertexShaderConstantB)(UINT r, BOOL* d, UINT n) override { if (r > 16 || n > 16 - r) return D3DERR_INVALIDCALL; memcpy(d, vsB + r, n * 4); return D3D_OK; }
    STDMETHOD(SetStreamSource)(UINT i, IDirect3DVertexBuffer9* vb, UINT offset, UINT stride) override {
        if (i >= 16) return D3DERR_INVALIDCALL;
        stream[i].vb = vb; stream[i].offset = offset; stream[i].stride = stride; return D3D_OK;
    }
    STDMETHOD(GetStreamSource)(UINT i, IDirect3DVertexBuffer9** vb, UINT* offset, UINT* stride) override {
        if (i >= 16) return D3DERR_INVALIDCALL;
        Ref(*vb = stream[i].vb); *offset = stream[i].offset; *stride = stream[i].stride; return D3D_OK;
    }
    STDMETHOD(SetStreamSourceFreq)(UINT i, UINT f) override { if (i < 16) stream[i].freq = f; return D3D_OK; }
    STDMETHOD(GetStreamSourceFreq)(UINT i, UINT* f) override { *f = i < 16 && stream[i].freq ? stream[i].freq : 1; return D3D_OK; }
    STDMETHOD(SetIndices)(IDirect3DIndexBuffer9* b) override { ib = b; return D3D_OK; }
    STDMETHOD(GetIndices)(IDirect3DIndexBuffer9** out) override { Ref(*out = ib); return D3D_OK; }
    STDMETHOD(CreatePixelShader)(const DWORD* code, IDirect3DPixelShader9** out) override { *out = new PixelShader(this, code); return D3D_OK; }
    STDMETHOD(SetPixelShader)(IDirect3DPixelShader9* s) override { ps = s; return D3D_OK; }
    STDMETHOD(GetPixelShader)(IDirect3DPixelShader9** out) override { Ref(*out = ps); return D3D_OK; }
    STDMETHOD(SetPixelShaderConstantF)(UINT r, const float* d, UINT n) override { if (r <= 224 && n <= 224 - r) memcpy(psF[r], d, n * 16); return D3D_OK; }
    STDMETHOD(GetPixelShaderConstantF)(UINT r, float* d, UINT n) override { if (r > 224 || n > 224 - r) return D3DERR_INVALIDCALL; memcpy(d, psF[r], n * 16); return D3D_OK; }
    STDMETHOD(SetPixelShaderConstantI)(UINT r, const int* d, UINT n) override { if (r <= 16 && n <= 16 - r) memcpy(psI[r], d, n * 16); return D3D_OK; }
    STDMETHOD(GetPixelShaderConstantI)(UINT r, int* d, UINT n) override { if (r > 16 || n > 16 - r) return D3DERR_INVALIDCALL; memcpy(d, psI[r], n * 16); return D3D_OK; }
    STDMETHOD(SetPixelShaderConstantB)(UINT r, const BOOL* d, UINT n) override { if (r <= 16 && n <= 16 - r) memcpy(psB + r, d, n * 4); return D3D_OK; }
    STDMETHOD(GetPixelShaderConstantB)(UINT r, BOOL* d, UINT n) override { if (r > 16 || n > 16 - r) return D3DERR_INVALIDCALL; memcpy(d, psB + r, n * 4); return D3D_OK; }
    STDMETHOD(DrawRectPatch)(UINT, const float*, const D3DRECTPATCH_INFO*) override OK
    STDMETHOD(DrawTriPatch)(UINT, const float*, const D3DTRIPATCH_INFO*) override OK
    STDMETHOD(DeletePatch)(UINT) override OK
    STDMETHOD(CreateQuery)(D3DQUERYTYPE t, IDirect3DQuery9** out) override {
        if (t != D3DQUERYTYPE_OCCLUSION && t != D3DQUERYTYPE_EVENT) return D3DERR_NOTAVAILABLE;
        if (out) *out = new Query(this, t);   // a null pointer only asks whether the type is supported
        return D3D_OK;
    }
};
