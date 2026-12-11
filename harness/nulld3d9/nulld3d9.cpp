// A Direct3D 9 that renders nothing. It accepts every call, hands out lockable memory for
// buffers, textures and surfaces, remembers the state a caller can read back, and discards
// all drawing. Built as d3d9.dll for 32-bit Windows programs under Wine; see README.md.
#include <windows.h>
#include <d3d9.h>
#include <cstdio>
#include <cstring>
#include <vector>

#define OK { return D3D_OK; }
static const UINT kWidthDefault = 1280, kHeightDefault = 720;

template <class I, const IID* Own>
struct Obj : I {
    LONG rc = 1;
    virtual ~Obj() {}
    STDMETHOD(QueryInterface)(REFIID riid, void** out) override {
        if (!out) return E_POINTER;
        if (riid == IID_IUnknown || riid == *Own || Extra(riid)) { *out = this; this->AddRef(); return S_OK; }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    virtual bool Extra(REFIID) { return false; }
    STDMETHOD_(ULONG, AddRef)() override { return InterlockedIncrement(&rc); }
    STDMETHOD_(ULONG, Release)() override {
        LONG n = InterlockedDecrement(&rc);
        if (n == 0) delete this;
        return n;
    }
};

struct Device;
static void DeviceRef(Device* d, IDirect3DDevice9** out);
static void Forget(Device* d, void* object);

// Methods every resource has. The private-data store is not implemented.
#define RESOURCE(kind)                                                                              \
    Device* dev = nullptr;                                                                          \
    STDMETHOD(GetDevice)(IDirect3DDevice9** out) override { DeviceRef(dev, out); return D3D_OK; }   \
    STDMETHOD(SetPrivateData)(REFGUID, const void*, DWORD, DWORD) override OK                       \
    STDMETHOD(GetPrivateData)(REFGUID, void*, DWORD*) override { return D3DERR_NOTFOUND; }          \
    STDMETHOD(FreePrivateData)(REFGUID) override OK                                                 \
    STDMETHOD_(DWORD, SetPriority)(DWORD) override { return 0; }                                    \
    STDMETHOD_(DWORD, GetPriority)() override { return 0; }                                         \
    STDMETHOD_(void, PreLoad)() override {}                                                         \
    STDMETHOD_(D3DRESOURCETYPE, GetType)() override { return kind; }

static UINT BlockBytes(D3DFORMAT f, UINT w, UINT h, UINT* pitch) {
    UINT bpp = 4;
    switch ((DWORD)f) {
    case D3DFMT_DXT1: *pitch = ((w + 3) / 4) * 8; return *pitch * ((h + 3) / 4);
    case D3DFMT_DXT2: case D3DFMT_DXT3: case D3DFMT_DXT4: case D3DFMT_DXT5:
        *pitch = ((w + 3) / 4) * 16; return *pitch * ((h + 3) / 4);
    case D3DFMT_A8: case D3DFMT_L8: case D3DFMT_P8: case D3DFMT_A4L4: case D3DFMT_R3G3B2: bpp = 1; break;
    case D3DFMT_R5G6B5: case D3DFMT_X1R5G5B5: case D3DFMT_A1R5G5B5: case D3DFMT_A4R4G4B4:
    case D3DFMT_X4R4G4B4: case D3DFMT_A8L8: case D3DFMT_V8U8: case D3DFMT_L16: case D3DFMT_D16:
    case D3DFMT_D16_LOCKABLE: case D3DFMT_D15S1: case D3DFMT_R16F: case D3DFMT_INDEX16: bpp = 2; break;
    case D3DFMT_R8G8B8: bpp = 3; break;
    case D3DFMT_A16B16G16R16: case D3DFMT_A16B16G16R16F: case D3DFMT_Q16W16V16U16: case D3DFMT_G32R32F: bpp = 8; break;
    case D3DFMT_A32B32G32R32F: bpp = 16; break;
    default: break;
    }
    *pitch = w * bpp;
    return *pitch * h;
}
static UINT BlockSize(D3DFORMAT f) {   // bytes in one 4x4 block, or 0 for a format that is not block-compressed
    switch ((DWORD)f) {
    case D3DFMT_DXT1: return 8;
    case D3DFMT_DXT2: case D3DFMT_DXT3: case D3DFMT_DXT4: case D3DFMT_DXT5: return 16;
    default: return 0;
    }
}
static UINT LevelCount(UINT w, UINT h, UINT d, UINT asked) {
    UINT full = 1;
    for (UINT m = w > h ? (w > d ? w : d) : (h > d ? h : d); m > 1; m >>= 1) ++full;
    return asked == 0 || asked > full ? full : asked;
}
static UINT Mip(UINT v, UINT level) { v >>= level; return v ? v : 1; }

struct Surface : Obj<IDirect3DSurface9, &IID_IDirect3DSurface9> {
    RESOURCE(D3DRTYPE_SURFACE)
    IUnknown* parent = nullptr;   // a texture's surface shares the texture's lifetime
    D3DSURFACE_DESC desc{};
    std::vector<BYTE> bits;
    UINT pitch = 0;
    Surface(Device* d, UINT w, UINT h, D3DFORMAT f, DWORD usage, D3DPOOL pool, IUnknown* owner = nullptr) {
        dev = d; parent = owner;
        desc.Format = f; desc.Type = D3DRTYPE_SURFACE; desc.Usage = usage; desc.Pool = pool;
        desc.MultiSampleType = D3DMULTISAMPLE_NONE; desc.Width = w; desc.Height = h;
    }
    ~Surface() override { Forget(dev, this); }
    STDMETHOD_(ULONG, AddRef)() override { return parent ? parent->AddRef() : Obj::AddRef(); }
    STDMETHOD_(ULONG, Release)() override { return parent ? parent->Release() : Obj::Release(); }
    STDMETHOD(GetContainer)(REFIID riid, void** out) override {
        if (parent) return parent->QueryInterface(riid, out);
        if (out) *out = nullptr;
        return E_NOINTERFACE;
    }
    STDMETHOD(GetDesc)(D3DSURFACE_DESC* d) override { *d = desc; return D3D_OK; }
    STDMETHOD(LockRect)(D3DLOCKED_RECT* lr, const RECT* r, DWORD) override {
        if (bits.empty()) bits.resize(BlockBytes(desc.Format, desc.Width, desc.Height, &pitch) + 16);
        lr->Pitch = (INT)pitch;
        // The rectangle is honored in whole blocks for block-compressed formats and in pixels otherwise.
        UINT block = BlockSize(desc.Format), offset = 0;
        if (r && block) offset = (r->top / 4) * pitch + (r->left / 4) * block;
        else if (r && desc.Width) offset = r->top * pitch + r->left * (pitch / desc.Width);
        lr->pBits = bits.data() + (offset < bits.size() ? offset : 0);
        return D3D_OK;
    }
    STDMETHOD(UnlockRect)() override OK
    STDMETHOD(GetDC)(HDC*) override { return D3DERR_INVALIDCALL; }
    STDMETHOD(ReleaseDC)(HDC) override { return D3DERR_INVALIDCALL; }
};

struct Volume : Obj<IDirect3DVolume9, &IID_IDirect3DVolume9> {
    Device* dev; IUnknown* parent; D3DVOLUME_DESC desc{}; std::vector<BYTE> bits; UINT pitch = 0, slice = 0;
    Volume(Device* d, UINT w, UINT h, UINT depth, D3DFORMAT f, DWORD usage, D3DPOOL pool, IUnknown* owner)
        : dev(d), parent(owner) {
        desc.Format = f; desc.Type = D3DRTYPE_VOLUME; desc.Usage = usage; desc.Pool = pool;
        desc.Width = w; desc.Height = h; desc.Depth = depth;
    }
    STDMETHOD_(ULONG, AddRef)() override { return parent->AddRef(); }
    STDMETHOD_(ULONG, Release)() override { return parent->Release(); }
    STDMETHOD(GetDevice)(IDirect3DDevice9** out) override { DeviceRef(dev, out); return D3D_OK; }
    STDMETHOD(SetPrivateData)(REFGUID, const void*, DWORD, DWORD) override OK
    STDMETHOD(GetPrivateData)(REFGUID, void*, DWORD*) override { return D3DERR_NOTFOUND; }
    STDMETHOD(FreePrivateData)(REFGUID) override OK
    STDMETHOD(GetContainer)(REFIID riid, void** out) override { return parent->QueryInterface(riid, out); }
    STDMETHOD(GetDesc)(D3DVOLUME_DESC* d) override { *d = desc; return D3D_OK; }
    STDMETHOD(LockBox)(D3DLOCKED_BOX* lb, const D3DBOX*, DWORD) override {
        if (bits.empty()) {
            slice = BlockBytes(desc.Format, desc.Width, desc.Height, &pitch);   // block rows for compressed formats
            bits.resize(slice * desc.Depth + 16);
        }
        lb->RowPitch = (INT)pitch; lb->SlicePitch = (INT)slice; lb->pBits = bits.data();
        return D3D_OK;
    }
    STDMETHOD(UnlockBox)() override OK
};

// Methods every texture has on top of the resource ones.
#define BASETEXTURE                                                                                  \
    UINT levels = 1;                                                                                 \
    bool Extra(REFIID riid) override { return riid == IID_IDirect3DBaseTexture9 || riid == IID_IDirect3DResource9; } \
    STDMETHOD_(DWORD, SetLOD)(DWORD) override { return 0; }                                          \
    STDMETHOD_(DWORD, GetLOD)() override { return 0; }                                               \
    STDMETHOD_(DWORD, GetLevelCount)() override { return levels; }                                   \
    STDMETHOD(SetAutoGenFilterType)(D3DTEXTUREFILTERTYPE) override OK                                \
    STDMETHOD_(D3DTEXTUREFILTERTYPE, GetAutoGenFilterType)() override { return D3DTEXF_LINEAR; }     \
    STDMETHOD_(void, GenerateMipSubLevels)() override {}

struct Texture : Obj<IDirect3DTexture9, &IID_IDirect3DTexture9> {
    RESOURCE(D3DRTYPE_TEXTURE)
    BASETEXTURE
    std::vector<Surface*> surf;
    Texture(Device* d, UINT w, UINT h, UINT n, DWORD usage, D3DFORMAT f, D3DPOOL pool) {
        dev = d; levels = LevelCount(w, h, 1, n);
        for (UINT i = 0; i < levels; ++i) surf.push_back(new Surface(d, Mip(w, i), Mip(h, i), f, usage, pool, this));
    }
    ~Texture() override { Forget(dev, this); for (Surface* s : surf) delete s; }
    STDMETHOD(GetLevelDesc)(UINT i, D3DSURFACE_DESC* d) override { return i < levels ? surf[i]->GetDesc(d) : D3DERR_INVALIDCALL; }
    STDMETHOD(GetSurfaceLevel)(UINT i, IDirect3DSurface9** out) override {
        if (i >= levels) return D3DERR_INVALIDCALL;
        AddRef(); *out = surf[i]; return D3D_OK;
    }
    STDMETHOD(LockRect)(UINT i, D3DLOCKED_RECT* lr, const RECT* r, DWORD f) override { return i < levels ? surf[i]->LockRect(lr, r, f) : D3DERR_INVALIDCALL; }
    STDMETHOD(UnlockRect)(UINT) override OK
    STDMETHOD(AddDirtyRect)(const RECT*) override OK
};

struct CubeTexture : Obj<IDirect3DCubeTexture9, &IID_IDirect3DCubeTexture9> {
    RESOURCE(D3DRTYPE_CUBETEXTURE)
    BASETEXTURE
    std::vector<Surface*> surf;   // six faces for each level
    CubeTexture(Device* d, UINT edge, UINT n, DWORD usage, D3DFORMAT f, D3DPOOL pool) {
        dev = d; levels = LevelCount(edge, edge, 1, n);
        for (UINT i = 0; i < levels * 6; ++i) surf.push_back(new Surface(d, Mip(edge, i / 6), Mip(edge, i / 6), f, usage, pool, this));
    }
    ~CubeTexture() override { Forget(dev, this); for (Surface* s : surf) delete s; }
    Surface* At(D3DCUBEMAP_FACES face, UINT i) { return i < levels && (UINT)face < 6 ? surf[i * 6 + face] : nullptr; }
    STDMETHOD(GetLevelDesc)(UINT i, D3DSURFACE_DESC* d) override { return i < levels ? surf[i * 6]->GetDesc(d) : D3DERR_INVALIDCALL; }
    STDMETHOD(GetCubeMapSurface)(D3DCUBEMAP_FACES face, UINT i, IDirect3DSurface9** out) override {
        Surface* s = At(face, i);
        if (!s) return D3DERR_INVALIDCALL;
        AddRef(); *out = s; return D3D_OK;
    }
    STDMETHOD(LockRect)(D3DCUBEMAP_FACES face, UINT i, D3DLOCKED_RECT* lr, const RECT* r, DWORD f) override {
        Surface* s = At(face, i);
        return s ? s->LockRect(lr, r, f) : D3DERR_INVALIDCALL;
    }
    STDMETHOD(UnlockRect)(D3DCUBEMAP_FACES, UINT) override OK
    STDMETHOD(AddDirtyRect)(D3DCUBEMAP_FACES, const RECT*) override OK
};

struct VolumeTexture : Obj<IDirect3DVolumeTexture9, &IID_IDirect3DVolumeTexture9> {
    RESOURCE(D3DRTYPE_VOLUMETEXTURE)
    BASETEXTURE
    std::vector<Volume*> vol;
    VolumeTexture(Device* d, UINT w, UINT h, UINT depth, UINT n, DWORD usage, D3DFORMAT f, D3DPOOL pool) {
        dev = d; levels = LevelCount(w, h, depth, n);
        for (UINT i = 0; i < levels; ++i) vol.push_back(new Volume(d, Mip(w, i), Mip(h, i), Mip(depth, i), f, usage, pool, this));
    }
    ~VolumeTexture() override { Forget(dev, this); for (Volume* v : vol) delete v; }
    STDMETHOD(GetLevelDesc)(UINT i, D3DVOLUME_DESC* d) override { return i < levels ? vol[i]->GetDesc(d) : D3DERR_INVALIDCALL; }
    STDMETHOD(GetVolumeLevel)(UINT i, IDirect3DVolume9** out) override {
        if (i >= levels) return D3DERR_INVALIDCALL;
        AddRef(); *out = vol[i]; return D3D_OK;
    }
    STDMETHOD(LockBox)(UINT i, D3DLOCKED_BOX* lb, const D3DBOX* b, DWORD f) override { return i < levels ? vol[i]->LockBox(lb, b, f) : D3DERR_INVALIDCALL; }
    STDMETHOD(UnlockBox)(UINT) override OK
    STDMETHOD(AddDirtyBox)(const D3DBOX*) override OK
};

struct VertexBuffer : Obj<IDirect3DVertexBuffer9, &IID_IDirect3DVertexBuffer9> {
    RESOURCE(D3DRTYPE_VERTEXBUFFER)
    D3DVERTEXBUFFER_DESC desc{}; std::vector<BYTE> bits;
    VertexBuffer(Device* d, UINT size, DWORD usage, DWORD fvf, D3DPOOL pool) : bits(size + 16) {
        dev = d; desc.Format = D3DFMT_VERTEXDATA; desc.Type = D3DRTYPE_VERTEXBUFFER;
        desc.Usage = usage; desc.Pool = pool; desc.Size = size; desc.FVF = fvf;
    }
    ~VertexBuffer() override { Forget(dev, this); }
    STDMETHOD(Lock)(UINT offset, UINT, void** out, DWORD) override { *out = bits.data() + (offset < desc.Size ? offset : 0); return D3D_OK; }
    STDMETHOD(Unlock)() override OK
    STDMETHOD(GetDesc)(D3DVERTEXBUFFER_DESC* d) override { *d = desc; return D3D_OK; }
};

struct IndexBuffer : Obj<IDirect3DIndexBuffer9, &IID_IDirect3DIndexBuffer9> {
    RESOURCE(D3DRTYPE_INDEXBUFFER)
    D3DINDEXBUFFER_DESC desc{}; std::vector<BYTE> bits;
    IndexBuffer(Device* d, UINT size, DWORD usage, D3DFORMAT f, D3DPOOL pool) : bits(size + 16) {
        dev = d; desc.Format = f; desc.Type = D3DRTYPE_INDEXBUFFER; desc.Usage = usage; desc.Pool = pool; desc.Size = size;
    }
    ~IndexBuffer() override { Forget(dev, this); }
    STDMETHOD(Lock)(UINT offset, UINT, void** out, DWORD) override { *out = bits.data() + (offset < desc.Size ? offset : 0); return D3D_OK; }
    STDMETHOD(Unlock)() override OK
    STDMETHOD(GetDesc)(D3DINDEXBUFFER_DESC* d) override { *d = desc; return D3D_OK; }
};

struct VertexDecl : Obj<IDirect3DVertexDeclaration9, &IID_IDirect3DVertexDeclaration9> {
    Device* dev; std::vector<D3DVERTEXELEMENT9> el;
    VertexDecl(Device* d, const D3DVERTEXELEMENT9* e) : dev(d) {
        for (;; ++e) { el.push_back(*e); if (e->Stream == 0xFF) break; }
    }
    ~VertexDecl() override { Forget(dev, this); }
    STDMETHOD(GetDevice)(IDirect3DDevice9** out) override { DeviceRef(dev, out); return D3D_OK; }
    STDMETHOD(GetDeclaration)(D3DVERTEXELEMENT9* out, UINT* n) override {
        *n = (UINT)el.size();
        if (out) memcpy(out, el.data(), el.size() * sizeof(D3DVERTEXELEMENT9));
        return D3D_OK;
    }
};

// Shader byte code ends at the END token. Comment tokens carry their own length, and from
// shader model 2 on so does every instruction, which keeps operands from being read as END.
static std::vector<DWORD> CopyShader(const DWORD* p) {
    bool sized = ((p[0] >> 8) & 0xFF) >= 2;
    const DWORD* q = p + 1;
    while (*q != 0x0000FFFF) {
        if ((*q & 0xFFFF) == 0xFFFE) q += 1 + ((*q >> 16) & 0x7FFF);
        else q += 1 + (sized ? (*q >> 24) & 0xF : 0);
    }
    return std::vector<DWORD>(p, q + 1);
}
template <class I, const IID* Own>
struct Shader : Obj<I, Own> {
    Device* dev; std::vector<DWORD> code;
    Shader(Device* d, const DWORD* p) : dev(d), code(CopyShader(p)) {}
    ~Shader() override { Forget(dev, this); }
    STDMETHOD(GetDevice)(IDirect3DDevice9** out) override { DeviceRef(dev, out); return D3D_OK; }
    STDMETHOD(GetFunction)(void* out, UINT* size) override {
        *size = (UINT)(code.size() * 4);
        if (out) memcpy(out, code.data(), *size);
        return D3D_OK;
    }
};
typedef Shader<IDirect3DVertexShader9, &IID_IDirect3DVertexShader9> VertexShader;
typedef Shader<IDirect3DPixelShader9, &IID_IDirect3DPixelShader9> PixelShader;

struct StateBlock : Obj<IDirect3DStateBlock9, &IID_IDirect3DStateBlock9> {
    Device* dev;
    explicit StateBlock(Device* d) : dev(d) {}
    STDMETHOD(GetDevice)(IDirect3DDevice9** out) override { DeviceRef(dev, out); return D3D_OK; }
    STDMETHOD(Capture)() override OK
    STDMETHOD(Apply)() override OK
};

// Queries finish at once. An occlusion query reports one visible pixel, a fixed answer.
struct Query : Obj<IDirect3DQuery9, &IID_IDirect3DQuery9> {
    Device* dev; D3DQUERYTYPE type;
    Query(Device* d, D3DQUERYTYPE t) : dev(d), type(t) {}
    STDMETHOD(GetDevice)(IDirect3DDevice9** out) override { DeviceRef(dev, out); return D3D_OK; }
    STDMETHOD_(D3DQUERYTYPE, GetType)() override { return type; }
    STDMETHOD_(DWORD, GetDataSize)() override { return 4; }
    STDMETHOD(Issue)(DWORD) override OK
    STDMETHOD(GetData)(void* out, DWORD size, DWORD) override {
        if (out && size >= 4) { memset(out, 0, size); *(DWORD*)out = 1; }
        return S_OK;
    }
};

struct SwapChain : Obj<IDirect3DSwapChain9, &IID_IDirect3DSwapChain9> {
    Device* dev; D3DPRESENT_PARAMETERS pp; Surface* back;
    SwapChain(Device* d, const D3DPRESENT_PARAMETERS& p);
    ~SwapChain() override { back->Release(); }
    STDMETHOD(Present)(const RECT*, const RECT*, HWND, const RGNDATA*, DWORD) override;
    STDMETHOD(GetFrontBufferData)(IDirect3DSurface9*) override OK
    STDMETHOD(GetBackBuffer)(UINT, D3DBACKBUFFER_TYPE, IDirect3DSurface9** out) override { back->AddRef(); *out = back; return D3D_OK; }
    STDMETHOD(GetRasterStatus)(D3DRASTER_STATUS* s) override { s->InVBlank = FALSE; s->ScanLine = 0; return D3D_OK; }
    STDMETHOD(GetDisplayMode)(D3DDISPLAYMODE* m) override {
        m->Width = pp.BackBufferWidth; m->Height = pp.BackBufferHeight; m->RefreshRate = 60; m->Format = D3DFMT_X8R8G8B8;
        return D3D_OK;
    }
    STDMETHOD(GetDevice)(IDirect3DDevice9** out) override { DeviceRef(dev, out); return D3D_OK; }
    STDMETHOD(GetPresentParameters)(D3DPRESENT_PARAMETERS* p) override { *p = pp; return D3D_OK; }
};

static void FillCaps(D3DCAPS9* c);
#include "device.inl"

static void DeviceRef(Device* d, IDirect3DDevice9** out) { d->AddRef(); *out = d; }
static void Forget(Device* d, void* o) { if (d) d->Forget(o); }

SwapChain::SwapChain(Device* d, const D3DPRESENT_PARAMETERS& p) : dev(d), pp(p) {
    if (!pp.BackBufferWidth) pp.BackBufferWidth = kWidthDefault;
    if (!pp.BackBufferHeight) pp.BackBufferHeight = kHeightDefault;
    if (pp.BackBufferFormat == D3DFMT_UNKNOWN) pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    back = new Surface(d, pp.BackBufferWidth, pp.BackBufferHeight, pp.BackBufferFormat, D3DUSAGE_RENDERTARGET, D3DPOOL_DEFAULT);
}
STDMETHODIMP SwapChain::Present(const RECT*, const RECT*, HWND, const RGNDATA*, DWORD) { dev->CountFrame(); return D3D_OK; }

static void FillCaps(D3DCAPS9* c) {   // a shader model 3 card with common limits
    memset(c, 0, sizeof *c);
    c->DeviceType = D3DDEVTYPE_HAL;
    c->Caps2 = D3DCAPS2_CANAUTOGENMIPMAP | D3DCAPS2_DYNAMICTEXTURES | D3DCAPS2_FULLSCREENGAMMA;
    c->Caps3 = D3DCAPS3_ALPHA_FULLSCREEN_FLIP_OR_DISCARD | D3DCAPS3_COPY_TO_VIDMEM | D3DCAPS3_COPY_TO_SYSTEMMEM;
    c->PresentationIntervals = D3DPRESENT_INTERVAL_IMMEDIATE | D3DPRESENT_INTERVAL_ONE;
    c->CursorCaps = D3DCURSORCAPS_COLOR;
    c->DevCaps = 0x001BBEF0; c->PrimitiveMiscCaps = 0x002FCEF2; c->RasterCaps = 0x07732191;
    c->ZCmpCaps = c->AlphaCmpCaps = 0xFF; c->SrcBlendCaps = c->DestBlendCaps = 0x3FFF;
    c->ShadeCaps = 0x00084208; c->TextureCaps = 0x0001ECC5;
    c->TextureFilterCaps = c->CubeTextureFilterCaps = c->VolumeTextureFilterCaps = c->VertexTextureFilterCaps = 0x03030700;
    c->TextureAddressCaps = c->VolumeTextureAddressCaps = 0x3F; c->LineCaps = 0x1F;
    c->MaxTextureWidth = c->MaxTextureHeight = c->MaxTextureRepeat = c->MaxTextureAspectRatio = 8192;
    c->MaxVolumeExtent = 2048; c->MaxAnisotropy = 16; c->MaxVertexW = 1e10f;
    c->GuardBandLeft = c->GuardBandTop = -1e8f; c->GuardBandRight = c->GuardBandBottom = 1e8f;
    c->StencilCaps = 0x1FF; c->FVFCaps = 0x00180008; c->TextureOpCaps = 0x03FEFFFF;
    c->MaxTextureBlendStages = c->MaxSimultaneousTextures = 8; c->VertexProcessingCaps = 0x17B;
    c->MaxActiveLights = 8; c->MaxUserClipPlanes = 6; c->MaxVertexBlendMatrices = 4;
    c->MaxPointSize = 8192.0f; c->MaxPrimitiveCount = 0x555555; c->MaxVertexIndex = 0xFFFFFF;
    c->MaxStreams = 16; c->MaxStreamStride = 255;
    c->VertexShaderVersion = D3DVS_VERSION(3, 0); c->MaxVertexShaderConst = 256;
    c->PixelShaderVersion = D3DPS_VERSION(3, 0); c->PixelShader1xMaxValue = 65504.0f;
    c->DevCaps2 = 0x51; c->NumberOfAdaptersInGroup = 1; c->DeclTypes = 0x30F; c->NumSimultaneousRTs = 4;
    c->StretchRectFilterCaps = 0x03000300;
    c->VS20Caps.Caps = 1; c->VS20Caps.DynamicFlowControlDepth = 24; c->VS20Caps.NumTemps = 32; c->VS20Caps.StaticFlowControlDepth = 4;
    c->PS20Caps.Caps = 0x1F; c->PS20Caps.DynamicFlowControlDepth = 24; c->PS20Caps.NumTemps = 32;
    c->PS20Caps.StaticFlowControlDepth = 4; c->PS20Caps.NumInstructionSlots = 512;
    c->MaxVShaderInstructionsExecuted = c->MaxPShaderInstructionsExecuted = 65535;
    c->MaxVertexShader30InstructionSlots = c->MaxPixelShader30InstructionSlots = 32768;
}

static const D3DDISPLAYMODE kModes[] = {
    {800, 600, 60, D3DFMT_X8R8G8B8},   {1024, 768, 60, D3DFMT_X8R8G8B8}, {1280, 720, 60, D3DFMT_X8R8G8B8},
    {1280, 1024, 60, D3DFMT_X8R8G8B8}, {1600, 900, 60, D3DFMT_X8R8G8B8}, {1920, 1080, 60, D3DFMT_X8R8G8B8},
};
static bool KnownFormat(D3DFORMAT f) {
    switch ((DWORD)f) {
    case D3DFMT_X8R8G8B8: case D3DFMT_A8R8G8B8: case D3DFMT_R5G6B5: case D3DFMT_A1R5G5B5: case D3DFMT_X1R5G5B5:
    case D3DFMT_A4R4G4B4: case D3DFMT_A8: case D3DFMT_L8: case D3DFMT_A8L8: case D3DFMT_DXT1: case D3DFMT_DXT2:
    case D3DFMT_DXT3: case D3DFMT_DXT4: case D3DFMT_DXT5: case D3DFMT_D24S8: case D3DFMT_D24X8: case D3DFMT_D16:
    case D3DFMT_A16B16G16R16F: case D3DFMT_A32B32G32R32F: case D3DFMT_R32F: case D3DFMT_R16F: case D3DFMT_G16R16F:
    case D3DFMT_G16R16: case D3DFMT_A2B10G10R10: case D3DFMT_A2R10G10B10: case D3DFMT_L16: case D3DFMT_V8U8:
    case D3DFMT_Q8W8V8U8: case D3DFMT_INDEX16: case D3DFMT_INDEX32: case D3DFMT_VERTEXDATA: case D3DFMT_A16B16G16R16:
        return true;
    default: return false;
    }
}

struct Direct3D : Obj<IDirect3D9, &IID_IDirect3D9> {
    STDMETHOD(RegisterSoftwareDevice)(void*) override OK
    STDMETHOD_(UINT, GetAdapterCount)() override { return 1; }
    STDMETHOD(GetAdapterIdentifier)(UINT, DWORD, D3DADAPTER_IDENTIFIER9* id) override {
        memset(id, 0, sizeof *id);
        strcpy(id->Driver, "nulld3d9.dll"); strcpy(id->Description, "Spode null renderer"); strcpy(id->DeviceName, "\\\\.\\DISPLAY1");
        id->DriverVersion.QuadPart = 0x0009000E000C0000LL;
        id->VendorId = 0x10DE; id->DeviceId = 0x0402;   // reported as a GeForce 8600 GT, a card of the game's era
        return D3D_OK;
    }
    STDMETHOD_(UINT, GetAdapterModeCount)(UINT, D3DFORMAT f) override { return f == D3DFMT_X8R8G8B8 ? ARRAYSIZE(kModes) : 0; }
    STDMETHOD(EnumAdapterModes)(UINT, D3DFORMAT f, UINT i, D3DDISPLAYMODE* m) override {
        if (f != D3DFMT_X8R8G8B8 || i >= ARRAYSIZE(kModes)) return D3DERR_INVALIDCALL;
        *m = kModes[i]; return D3D_OK;
    }
    STDMETHOD(GetAdapterDisplayMode)(UINT, D3DDISPLAYMODE* m) override {   // the real desktop size
        *m = {(UINT)GetSystemMetrics(SM_CXSCREEN), (UINT)GetSystemMetrics(SM_CYSCREEN), 60, D3DFMT_X8R8G8B8};
        return D3D_OK;
    }
    STDMETHOD(CheckDeviceType)(UINT, D3DDEVTYPE, D3DFORMAT, D3DFORMAT, BOOL) override OK
    STDMETHOD(CheckDeviceFormat)(UINT, D3DDEVTYPE, D3DFORMAT, DWORD, D3DRESOURCETYPE, D3DFORMAT f) override { return KnownFormat(f) ? D3D_OK : D3DERR_NOTAVAILABLE; }
    STDMETHOD(CheckDeviceMultiSampleType)(UINT, D3DDEVTYPE, D3DFORMAT, BOOL, D3DMULTISAMPLE_TYPE t, DWORD* q) override {
        if (q) *q = 1;
        return t == D3DMULTISAMPLE_NONE ? D3D_OK : D3DERR_NOTAVAILABLE;
    }
    STDMETHOD(CheckDepthStencilMatch)(UINT, D3DDEVTYPE, D3DFORMAT, D3DFORMAT, D3DFORMAT) override OK
    STDMETHOD(CheckDeviceFormatConversion)(UINT, D3DDEVTYPE, D3DFORMAT, D3DFORMAT) override OK
    STDMETHOD(GetDeviceCaps)(UINT, D3DDEVTYPE, D3DCAPS9* c) override { FillCaps(c); return D3D_OK; }
    STDMETHOD_(HMONITOR, GetAdapterMonitor)(UINT) override { return MonitorFromWindow(GetDesktopWindow(), MONITOR_DEFAULTTOPRIMARY); }
    STDMETHOD(CreateDevice)(UINT, D3DDEVTYPE, HWND w, DWORD flags, D3DPRESENT_PARAMETERS* pp, IDirect3DDevice9** out) override {
        fprintf(stderr, "nulld3d9: CreateDevice %ux%u behavior flags %#lx\n", pp->BackBufferWidth, pp->BackBufferHeight, flags);
        *out = new Device(this, w, flags, pp);
        return D3D_OK;
    }
};

extern "C" {
#define EXPORT __declspec(dllexport)
EXPORT IDirect3D9* WINAPI Direct3DCreate9(UINT) { return new Direct3D; }
EXPORT int WINAPI D3DPERF_BeginEvent(D3DCOLOR, LPCWSTR) { return 0; }
EXPORT int WINAPI D3DPERF_EndEvent(void) { return 0; }
EXPORT void WINAPI D3DPERF_SetMarker(D3DCOLOR, LPCWSTR) {}
EXPORT void WINAPI D3DPERF_SetRegion(D3DCOLOR, LPCWSTR) {}
EXPORT BOOL WINAPI D3DPERF_QueryRepeatFrame(void) { return FALSE; }
EXPORT void WINAPI D3DPERF_SetOptions(DWORD) {}
EXPORT DWORD WINAPI D3DPERF_GetStatus(void) { return 0; }
}
