// d3d9hash: a d3d9.dll that passes Direct3D 9 through and hashes each frame's call stream.
// See README.md for what goes into the hashes and how the DLL is loaded.
#include <d3d9.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <type_traits>
#include <utility>

namespace {

using Dev = IDirect3DDevice9;

// The per-call log shows the start of what each call hashed: while g_detail is on, values
// and the first bytes of each block are kept here as text.
bool g_detail = false;
char g_text[2400];
std::size_t g_text_size = 0;
void note(const void* data, std::size_t size, char separator) {
    auto* at = static_cast<const std::uint8_t*>(data);
    if (g_text_size + 2 * size + 2 > sizeof g_text) return;
    g_text[g_text_size++] = separator;
    for (std::size_t i = size; i-- > 0;) g_text_size += std::sprintf(g_text + g_text_size, "%02x", at[i]);   // as a number
}

struct Hash {
    std::uint64_t h = 0xcbf29ce484222325ull;
    void step(std::uint64_t word) {
        h = (h ^ word) * 0x9e3779b97f4a7c15ull;
        h ^= h >> 29;
    }
    void mix(std::uint32_t value) {
        if (g_detail) note(&value, sizeof value, ' ');
        step(value);
    }
    void bytes(const void* data, std::size_t size) {
        auto* at = static_cast<const std::uint8_t*>(data);
        for (std::size_t i = 0; g_detail && i + 4 <= size && i < 1024; i += 4) note(at + i, 4, i ? ',' : ' ');
        std::uint64_t word = 0;
        for (std::size_t left = size; left >= 8; at += 8, left -= 8) std::memcpy(&word, at, 8), step(word);
        word = 0;
        std::memcpy(&word, at, size % 8);
        step(word), step(size);
    }
};

CRITICAL_SECTION g_lock;
struct Guard {
    Guard() { EnterCriticalSection(&g_lock); }
    ~Guard() { LeaveCriticalSection(&g_lock); }
};

FILE* g_log = nullptr;     // one line per frame
FILE* g_trace = nullptr;   // one line per call, for the frames in [g_trace_first, g_trace_last]
unsigned g_trace_first = 1, g_trace_last = 0;
DWORD g_device_thread = 0;
unsigned g_frame = 0;
struct Frame {
    Hash calls;               // device calls, in order
    Hash shape;               // only which methods were called on which objects, in order
    std::uint64_t data = 0;   // sum of the hashes of the frame's buffer and texture writes
    unsigned n_calls = 0, n_draws = 0, n_other_thread = 0, n_writes = 0;
    std::uint64_t bytes = 0;
} g_now;

void begin_detail() {   // at the start of hashing one call or one write
    g_detail = g_trace && g_frame >= g_trace_first && g_frame <= g_trace_last;
    g_text_size = 0;
}
void trace(const char* name, std::uint64_t hash) {
    if (!g_detail) return;
    std::fprintf(g_trace, "%u %u %s %016llx%.*s\n", g_frame, g_now.n_calls + g_now.n_writes, name,
                 static_cast<unsigned long long>(hash), static_cast<int>(g_text_size), g_text);
    g_detail = false;
}
void fold_call(const Hash& call, const Hash& shape, const char* name, bool draw) {
    trace(name, call.h);
    g_now.calls.step(call.h);
    g_now.shape.step(shape.h);
    ++g_now.n_calls;
    g_now.n_draws += draw;
    g_now.n_other_thread += GetCurrentThreadId() != g_device_thread;
}
void fold_write(const Hash& write, const char* name, std::size_t bytes) {
    trace(name, write.h);
    g_now.data += write.h;
    ++g_now.n_writes;
    g_now.bytes += bytes;
}
void end_frame() {
    std::fprintf(g_log, "%u %u %u %u %u %llu %016llx %016llx %016llx\n", g_frame, g_now.n_calls, g_now.n_draws,
                 g_now.n_other_thread, g_now.n_writes, static_cast<unsigned long long>(g_now.bytes),
                 static_cast<unsigned long long>(g_now.shape.h), static_cast<unsigned long long>(g_now.calls.h),
                 static_cast<unsigned long long>(g_now.data));
    std::fflush(g_log);
    if (g_trace) std::fflush(g_trace);
    g_now = Frame{};
    ++g_frame;
}

// ---- object numbers ------------------------------------------------------------------------
// Addresses change from run to run, and the game does not always make its objects in the same
// order, so an object is hashed as a number that says how it was made and what was written into
// it: the hash of the call that first showed it, replaced by the hash of the last write into it.
// A resource carries its number as private data. Other objects are looked up by address.

const GUID kNumber = {0x5b0de1d5, 0x9d39, 0x4c1f, {0x8a, 0x13, 0x53, 0x70, 0x6f, 0x64, 0x65, 0x21}};
std::map<void*, std::uint32_t> g_numbers;

template <class T> std::uint32_t read_number(T* object) {
    if constexpr (std::is_base_of_v<IDirect3DResource9, T>) {
        std::uint32_t number = 0;
        DWORD size = sizeof number;
        if (SUCCEEDED(object->GetPrivateData(kNumber, &number, &size))) return number;
    }
    auto found = g_numbers.find(object);
    return found == g_numbers.end() ? 0 : found->second;
}
template <class T> std::uint32_t set_number(T* object, std::uint64_t hash) {
    std::uint32_t number = static_cast<std::uint32_t>(hash ^ hash >> 32) | 1;   // never 0, which means no object
    if constexpr (std::is_base_of_v<IDirect3DResource9, T>) {
        std::uint32_t kept = 0;
        DWORD size = sizeof kept;
        object->SetPrivateData(kNumber, &number, sizeof number, 0);
        if (SUCCEEDED(object->GetPrivateData(kNumber, &kept, &size))) return number;
        // This Direct3D keeps no private data (nulld3d9): fall back to the address.
    }
    return g_numbers[object] = number;
}

// What an object's first number is made from: the hash of the call so far, or for a surface
// inside a texture, the texture's number and the surface's size.
template <class T> std::uint64_t origin(T* object, std::uint64_t call);
template <class T> std::uint32_t number_of(T* object, std::uint64_t call, bool made) {
    if (!object) return 0;
    std::uint32_t number = made ? 0 : read_number(object);   // an address can be used again by a new object
    return number ? number : set_number(object, made ? call : origin(object, call));
}
template <class T> std::uint64_t origin(T* object, std::uint64_t call) {
    if constexpr (std::is_same_v<T, IDirect3DSurface9>) {
        IDirect3DBaseTexture9* texture = nullptr;
        D3DSURFACE_DESC desc{};
        if (SUCCEEDED(object->GetContainer(IID_IDirect3DBaseTexture9, reinterpret_cast<void**>(&texture))) && texture) {
            Hash inside;
            inside.step(number_of(texture, call, false));
            object->GetDesc(&desc);
            inside.step(std::uint64_t{desc.Width} << 32 | desc.Height);
            texture->Release();
            return inside.h;
        }
    }
    return call;
}

// ---- vtable patching -----------------------------------------------------------------------

bool g_noted = false;   // the note below is written once

// Points `method`'s slot in the object's vtable at `thunk` and keeps the old entry in `real`.
template <class C, class R, class... A>
void install(C* object, R (WINAPI C::*method)(A...), R (WINAPI* thunk)(C*, A...), R (WINAPI*& real)(C*, A...)) {
    std::uintptr_t raw[2];   // GCC keeps 1 + the vtable offset of a virtual method in the first word
    static_assert(sizeof raw == sizeof method);
    std::memcpy(raw, &method, sizeof raw);
    void** slot = *reinterpret_cast<void***>(object) + (raw[0] - 1) / sizeof(void*);
    if (*slot == reinterpret_cast<void*>(thunk)) return;
    if (real) {   // a second class implements this interface, or something else patched the slot since
        if (!std::exchange(g_noted, true)) std::fprintf(g_log, "# a vtable slot that is taken or of another class is left alone\n");
        return;
    }
    real = reinterpret_cast<R (WINAPI*)(C*, A...)>(*slot);
    DWORD old;
    VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old);
    *slot = reinterpret_cast<void*>(thunk);
    VirtualProtect(slot, sizeof(void*), old, &old);
}

// ---- buffer and texture writes -------------------------------------------------------------
// A write is hashed when the caller unlocks: what was locked, and the bytes in it.

struct Region {
    const std::uint8_t* at;
    std::uint32_t row_bytes, rows;
    int pitch;
    std::uint32_t offset, flags;
};
std::map<std::pair<void*, unsigned>, Region> g_open;
thread_local int g_inside = 0;   // above 0 while a texture's own lock or unlock runs, which may go through its surface

void open(IDirect3DResource9* object, unsigned part, const void* at, std::size_t row_bytes, unsigned rows, int pitch,
          DWORD offset, DWORD flags) {
    if (flags & D3DLOCK_READONLY) return;
    Guard guard;
    g_open[{object, part}] = {static_cast<const std::uint8_t*>(at), static_cast<std::uint32_t>(row_bytes), rows, pitch, offset, flags};
}
void close(IDirect3DResource9* object, unsigned part, const char* name) {
    Guard guard;
    auto found = g_open.find({object, part});
    if (found == g_open.end()) return;
    const Region& region = found->second;
    begin_detail();
    Hash write;
    for (std::uint32_t value : {part, region.offset, region.flags, region.row_bytes, region.rows}) write.mix(value);
    for (unsigned row = 0; row < region.rows; ++row) write.bytes(region.at + row * region.pitch, region.row_bytes);
    fold_write(write, name, std::size_t{region.row_bytes} * region.rows);
    set_number(object, write.h);   // from now on the object is known by what it holds
    g_open.erase(found);
}

// Bits in a pixel, or in a 4x4 block for the DXT formats. 0 for a format whose bytes are not hashed.
unsigned bits_of(D3DFORMAT format) {
    switch (static_cast<DWORD>(format)) {
        case D3DFMT_A8: case D3DFMT_L8: case D3DFMT_P8: return 8;
        case D3DFMT_R5G6B5: case D3DFMT_X1R5G5B5: case D3DFMT_A1R5G5B5: case D3DFMT_A4R4G4B4: case D3DFMT_A8L8:
        case D3DFMT_V8U8: case D3DFMT_L16: case D3DFMT_R16F: return 16;
        case D3DFMT_R8G8B8: return 24;
        case D3DFMT_A8R8G8B8: case D3DFMT_X8R8G8B8: case D3DFMT_A8B8G8R8: case D3DFMT_X8B8G8R8: case D3DFMT_Q8W8V8U8:
        case D3DFMT_G16R16: case D3DFMT_G16R16F: case D3DFMT_R32F: case D3DFMT_A2B10G10R10: case D3DFMT_A2R10G10B10: return 32;
        case D3DFMT_A16B16G16R16: case D3DFMT_A16B16G16R16F: case D3DFMT_G32R32F: case D3DFMT_DXT1: return 64;
        case D3DFMT_A32B32G32R32F: case D3DFMT_DXT2: case D3DFMT_DXT3: case D3DFMT_DXT4: case D3DFMT_DXT5: return 128;
        default: return 0;
    }
}
void open_rect(IDirect3DResource9* object, unsigned part, const D3DSURFACE_DESC& desc, const D3DLOCKED_RECT* locked,
               const RECT* rect, DWORD flags) {
    unsigned width = rect ? rect->right - rect->left : desc.Width, height = rect ? rect->bottom - rect->top : desc.Height;
    DWORD format = desc.Format;
    if (format >= D3DFMT_DXT1 && bits_of(desc.Format)) width = (width + 3) / 4, height = (height + 3) / 4;   // FourCC codes
    DWORD corner = rect ? static_cast<DWORD>(rect->left) << 16 | static_cast<DWORD>(rect->top) : 0;
    open(object, part, locked->pBits, width * bits_of(desc.Format) / 8, height, locked->Pitch, corner, flags);
}

template <class B, class Desc> struct BufferHooks {   // vertex and index buffers
    static inline HRESULT (WINAPI* real_lock)(B*, UINT, UINT, void**, DWORD) = nullptr;
    static inline HRESULT (WINAPI* real_unlock)(B*) = nullptr;
    static HRESULT WINAPI lock(B* self, UINT offset, UINT size, void** data, DWORD flags) {
        HRESULT result = real_lock(self, offset, size, data, flags);
        Desc desc;
        if (SUCCEEDED(result) && !size && SUCCEEDED(self->GetDesc(&desc))) size = desc.Size - offset;   // 0 is "to the end"
        if (SUCCEEDED(result)) open(self, 0, *data, size, 1, 0, offset, flags);
        return result;
    }
    static HRESULT WINAPI unlock(B* self) {
        close(self, 0, "Buffer.Unlock");
        return real_unlock(self);
    }
    static void watch(B* object) {
        install(object, &B::Lock, lock, real_lock);
        install(object, &B::Unlock, unlock, real_unlock);
    }
};

HRESULT (WINAPI* real_texture_lock)(IDirect3DTexture9*, UINT, D3DLOCKED_RECT*, const RECT*, DWORD) = nullptr;
HRESULT (WINAPI* real_texture_unlock)(IDirect3DTexture9*, UINT) = nullptr;
HRESULT WINAPI texture_lock(IDirect3DTexture9* self, UINT level, D3DLOCKED_RECT* locked, const RECT* rect, DWORD flags) {
    ++g_inside;
    HRESULT result = real_texture_lock(self, level, locked, rect, flags);
    --g_inside;
    D3DSURFACE_DESC desc;
    if (SUCCEEDED(result) && SUCCEEDED(self->GetLevelDesc(level, &desc))) open_rect(self, level, desc, locked, rect, flags);
    return result;
}
HRESULT WINAPI texture_unlock(IDirect3DTexture9* self, UINT level) {
    close(self, level, "Texture.UnlockRect");
    ++g_inside;
    HRESULT result = real_texture_unlock(self, level);
    --g_inside;
    return result;
}

HRESULT (WINAPI* real_cube_lock)(IDirect3DCubeTexture9*, D3DCUBEMAP_FACES, UINT, D3DLOCKED_RECT*, const RECT*, DWORD) = nullptr;
HRESULT (WINAPI* real_cube_unlock)(IDirect3DCubeTexture9*, D3DCUBEMAP_FACES, UINT) = nullptr;
HRESULT WINAPI cube_lock(IDirect3DCubeTexture9* self, D3DCUBEMAP_FACES face, UINT level, D3DLOCKED_RECT* locked,
                         const RECT* rect, DWORD flags) {
    ++g_inside;
    HRESULT result = real_cube_lock(self, face, level, locked, rect, flags);
    --g_inside;
    D3DSURFACE_DESC desc;
    if (SUCCEEDED(result) && SUCCEEDED(self->GetLevelDesc(level, &desc)))
        open_rect(self, face << 8 | level, desc, locked, rect, flags);
    return result;
}
HRESULT WINAPI cube_unlock(IDirect3DCubeTexture9* self, D3DCUBEMAP_FACES face, UINT level) {
    close(self, face << 8 | level, "CubeTexture.UnlockRect");
    ++g_inside;
    HRESULT result = real_cube_unlock(self, face, level);
    --g_inside;
    return result;
}

HRESULT (WINAPI* real_surface_lock)(IDirect3DSurface9*, D3DLOCKED_RECT*, const RECT*, DWORD) = nullptr;
HRESULT (WINAPI* real_surface_unlock)(IDirect3DSurface9*) = nullptr;
HRESULT WINAPI surface_lock(IDirect3DSurface9* self, D3DLOCKED_RECT* locked, const RECT* rect, DWORD flags) {
    HRESULT result = real_surface_lock(self, locked, rect, flags);
    D3DSURFACE_DESC desc;
    if (SUCCEEDED(result) && !g_inside && SUCCEEDED(self->GetDesc(&desc))) open_rect(self, 0, desc, locked, rect, flags);
    return result;
}
HRESULT WINAPI surface_unlock(IDirect3DSurface9* self) {
    if (!g_inside) close(self, 0, "Surface.UnlockRect");
    return real_surface_unlock(self);
}

void watch(IDirect3DVertexBuffer9* object) { BufferHooks<IDirect3DVertexBuffer9, D3DVERTEXBUFFER_DESC>::watch(object); }
void watch(IDirect3DIndexBuffer9* object) { BufferHooks<IDirect3DIndexBuffer9, D3DINDEXBUFFER_DESC>::watch(object); }
void watch(IDirect3DTexture9* object) {
    install(object, &IDirect3DTexture9::LockRect, texture_lock, real_texture_lock);
    install(object, &IDirect3DTexture9::UnlockRect, texture_unlock, real_texture_unlock);
}
void watch(IDirect3DCubeTexture9* object) {
    install(object, &IDirect3DCubeTexture9::LockRect, cube_lock, real_cube_lock);
    install(object, &IDirect3DCubeTexture9::UnlockRect, cube_unlock, real_cube_unlock);
}
void watch(IDirect3DSurface9* object) {
    install(object, &IDirect3DSurface9::LockRect, surface_lock, real_surface_lock);
    install(object, &IDirect3DSurface9::UnlockRect, surface_unlock, real_surface_unlock);
}
void watch(void*) {}   // other objects have nothing to lock, or are not hashed (volume textures)

// ---- device calls --------------------------------------------------------------------------

// Hashes one argument by its type. Objects the call hands back are hashed in a second pass,
// `back`, after everything else, so that a new object's number is made from the whole call.
// `made` says the call makes a new object; otherwise it hands back one that exists.
template <class T> void feed(Hash& call, Hash& shape, bool back, bool made, T value) {
    using P = std::remove_pointer_t<T>;
    if constexpr (std::is_pointer_v<T> && std::is_pointer_v<P> && std::is_base_of_v<IUnknown, std::remove_pointer_t<P>>) {
        if (!back) return;
        bool got = value && *value;
        std::uint32_t number = got ? number_of(*value, call.h, made) : 0;
        call.mix(number), shape.step(number);
        if (got) watch(*value);
    } else if (back) {
        return;
    } else if constexpr (std::is_pointer_v<T> && std::is_base_of_v<IUnknown, P>) {   // an object passed in
        std::uint32_t number = number_of(value, call.h, false);
        call.mix(number), shape.step(number);
        if (value) watch(value);
    } else if constexpr (std::is_pointer_v<T>) {
        if constexpr (std::is_const_v<P> && !std::is_void_v<P>) {   // one structure passed in
            if (value) call.bytes(value, sizeof(P));
            else call.mix(0);
        }   // anything else is an output, a window or untyped data
    } else {
        call.bytes(&value, sizeof value);
    }
}

UINT vertices(D3DPRIMITIVETYPE type, UINT primitives) {
    switch (type) {
        case D3DPT_POINTLIST: return primitives;
        case D3DPT_LINELIST: return 2 * primitives;
        case D3DPT_LINESTRIP: return primitives + 1;
        case D3DPT_TRIANGLELIST: return 3 * primitives;
        default: return primitives + 2;   // strips and fans
    }
}
std::size_t shader_tokens(const DWORD* code) {
    bool lengths = (code[0] >> 8 & 0xff) >= 2;   // from shader model 2 an instruction gives its length
    std::size_t n = 1;
    while (code[n] != 0x0000ffff) {
        bool instruction = !(code[n] & 0x80000000);   // a parameter has the top bit set, and a register in the low bits
        if (instruction && (code[n] & 0xffff) == 0xfffe) n += 1 + (code[n] >> 16 & 0x7fff);   // a comment
        else if (instruction && !lengths && (code[n] & 0xffff) == 0x51) n += 6;               // def: a register and four floats
        else n += 1 + (lengths ? code[n] >> 24 & 0xf : 0);
    }
    return n + 1;
}
void fold_up(const void* data, std::size_t size) {   // vertex or index data passed with a draw call
    bool detail = std::exchange(g_detail, false);   // the draw call's own line shows this hash
    Hash write;
    write.bytes(data, size);
    fold_write(write, "", size);
    if ((g_detail = detail)) note(&write.h, sizeof write.h, ' ');
}

// What a method hashes beyond its arguments one by one: arrays, whose length another argument gives.
template <auto M> struct Extra {
    template <class... X> static void run(X&&...) {}
};
#define EXTRA(method, ...) template <> struct Extra<&Dev::method> { static void run(Hash& call, __VA_ARGS__); }; \
    void Extra<&Dev::method>::run([[maybe_unused]] Hash& call, __VA_ARGS__)
EXTRA(Clear, DWORD count, const D3DRECT* rects, DWORD, D3DCOLOR, float, DWORD) { if (rects) call.bytes(rects, count * sizeof *rects); }
EXTRA(SetClipPlane, DWORD, const float* plane) { if (plane) call.bytes(plane, 4 * sizeof(float)); }
EXTRA(SetVertexShaderConstantF, UINT, const float* v, UINT n) { if (v) call.bytes(v, n * 4 * sizeof(float)); }
EXTRA(SetPixelShaderConstantF, UINT, const float* v, UINT n) { if (v) call.bytes(v, n * 4 * sizeof(float)); }
EXTRA(SetVertexShaderConstantI, UINT, const int* v, UINT n) { if (v) call.bytes(v, n * 4 * sizeof(int)); }
EXTRA(SetPixelShaderConstantI, UINT, const int* v, UINT n) { if (v) call.bytes(v, n * 4 * sizeof(int)); }
EXTRA(SetVertexShaderConstantB, UINT, const BOOL* v, UINT n) { if (v) call.bytes(v, n * sizeof(BOOL)); }
EXTRA(SetPixelShaderConstantB, UINT, const BOOL* v, UINT n) { if (v) call.bytes(v, n * sizeof(BOOL)); }
EXTRA(CreateVertexShader, const DWORD* code, IDirect3DVertexShader9**) { if (code) call.bytes(code, shader_tokens(code) * sizeof(DWORD)); }
EXTRA(CreatePixelShader, const DWORD* code, IDirect3DPixelShader9**) { if (code) call.bytes(code, shader_tokens(code) * sizeof(DWORD)); }
EXTRA(CreateVertexDeclaration, const D3DVERTEXELEMENT9* elements, IDirect3DVertexDeclaration9**) {
    for (; elements && elements->Stream != 0xff; ++elements) call.bytes(elements, sizeof *elements);
}
EXTRA(DrawPrimitiveUP, D3DPRIMITIVETYPE type, UINT primitives, const void* data, UINT stride) {
    if (data) fold_up(data, vertices(type, primitives) * stride);
}
EXTRA(DrawIndexedPrimitiveUP, D3DPRIMITIVETYPE type, UINT first, UINT count, UINT primitives, const void* indices,
      D3DFORMAT format, const void* data, UINT stride) {
    if (indices) fold_up(indices, vertices(type, primitives) * (format == D3DFMT_INDEX32 ? 4 : 2));
    if (data) fold_up(static_cast<const std::uint8_t*>(data) + first * stride, count * stride);
}

template <auto M> struct Hook;
template <class R, class... A, R (WINAPI Dev::*M)(A...)> struct Hook<M> {
    static inline R (WINAPI* real)(Dev*, A...) = nullptr;
    static inline const char* name = "";
    static void record(HRESULT result, A... a) {
        Guard guard;
        begin_detail();
        Hash call;
        for (const char* c = name; *c; ++c) call.step(*c);
        Hash shape = call;
        (feed(call, shape, false, false, a), ...);
        call.mix(static_cast<std::uint32_t>(result));
        if (SUCCEEDED(result)) Extra<M>::run(call, a...);
        [[maybe_unused]] bool made = !std::strncmp(name, "Create", 6) || !std::strcmp(name, "EndStateBlock");
        if (SUCCEEDED(result)) (feed(call, shape, true, made, a), ...);
        fold_call(call, shape, name, !std::strncmp(name, "Draw", 4));
        if (!std::strcmp(name, "Present")) end_frame();
    }
    static R WINAPI thunk(Dev* self, A... a) {
        if constexpr (std::is_same_v<R, HRESULT>) {
            HRESULT result = real(self, a...);
            record(result, a...);
            return result;
        } else if constexpr (std::is_void_v<R>) {
            real(self, a...);
            record(S_OK, a...);
        } else {   // a count, a flag or a size, which is not hashed: it can depend on the machine
            R result = real(self, a...);
            record(S_OK, a...);
            return result;
        }
    }
};

#define DEVICE_METHODS(X) \
    X(TestCooperativeLevel) X(GetAvailableTextureMem) X(EvictManagedResources) X(GetDirect3D) X(GetDeviceCaps) \
    X(GetDisplayMode) X(GetCreationParameters) X(SetCursorProperties) X(SetCursorPosition) X(ShowCursor) \
    X(CreateAdditionalSwapChain) X(GetSwapChain) X(GetNumberOfSwapChains) X(Reset) X(Present) X(GetBackBuffer) \
    X(GetRasterStatus) X(SetDialogBoxMode) X(SetGammaRamp) X(GetGammaRamp) X(CreateTexture) X(CreateVolumeTexture) \
    X(CreateCubeTexture) X(CreateVertexBuffer) X(CreateIndexBuffer) X(CreateRenderTarget) X(CreateDepthStencilSurface) \
    X(UpdateSurface) X(UpdateTexture) X(GetRenderTargetData) X(GetFrontBufferData) X(StretchRect) X(ColorFill) \
    X(CreateOffscreenPlainSurface) X(SetRenderTarget) X(GetRenderTarget) X(SetDepthStencilSurface) \
    X(GetDepthStencilSurface) X(BeginScene) X(EndScene) X(Clear) X(SetTransform) X(GetTransform) X(MultiplyTransform) \
    X(SetViewport) X(GetViewport) X(SetMaterial) X(GetMaterial) X(SetLight) X(GetLight) X(LightEnable) X(GetLightEnable) \
    X(SetClipPlane) X(GetClipPlane) X(SetRenderState) X(GetRenderState) X(CreateStateBlock) X(BeginStateBlock) \
    X(EndStateBlock) X(SetClipStatus) X(GetClipStatus) X(GetTexture) X(SetTexture) X(GetTextureStageState) \
    X(SetTextureStageState) X(GetSamplerState) X(SetSamplerState) X(ValidateDevice) X(SetPaletteEntries) \
    X(GetPaletteEntries) X(SetCurrentTexturePalette) X(GetCurrentTexturePalette) X(SetScissorRect) X(GetScissorRect) \
    X(SetSoftwareVertexProcessing) X(GetSoftwareVertexProcessing) X(SetNPatchMode) X(GetNPatchMode) X(DrawPrimitive) \
    X(DrawIndexedPrimitive) X(DrawPrimitiveUP) X(DrawIndexedPrimitiveUP) X(ProcessVertices) X(CreateVertexDeclaration) \
    X(SetVertexDeclaration) X(GetVertexDeclaration) X(SetFVF) X(GetFVF) X(CreateVertexShader) X(SetVertexShader) \
    X(GetVertexShader) X(SetVertexShaderConstantF) X(GetVertexShaderConstantF) X(SetVertexShaderConstantI) \
    X(GetVertexShaderConstantI) X(SetVertexShaderConstantB) X(GetVertexShaderConstantB) X(SetStreamSource) \
    X(GetStreamSource) X(SetStreamSourceFreq) X(GetStreamSourceFreq) X(SetIndices) X(GetIndices) X(CreatePixelShader) \
    X(SetPixelShader) X(GetPixelShader) X(SetPixelShaderConstantF) X(GetPixelShaderConstantF) X(SetPixelShaderConstantI) \
    X(GetPixelShaderConstantI) X(SetPixelShaderConstantB) X(GetPixelShaderConstantB) X(DrawRectPatch) X(DrawTriPatch) \
    X(DeletePatch) X(CreateQuery)

// ---- the device's address ------------------------------------------------------------------
// The game gets a stand-in for the device, at an address that is the same in every run: an
// object whose every method calls the real device's. The real device's address is not the same
// in every run, and the game hands it back to Direct3D: every call it makes leaves the address
// on its stack, and at times it passes such leftover words on as part of a shader constant
// (docs/oracle/creator-tapes.md). A stand-in's method makes a call of its own, so the words
// the game pushed stay as they are. NO_TAIL_CALL keeps the compiler from turning that call into
// a jump, which would put the real address over the stand-in's in the game's arguments.
#define NO_TAIL_CALL [[gnu::optimize("no-optimize-sibling-calls")]]

constexpr std::uintptr_t kStandInAt = 0x5d390000;   // free in every run measured
constexpr unsigned kStandIns = 256, kMethods = 119;
struct StandIn {
    void** vtable;
    Dev* real;
};
Dev* real_of(void* self) { return static_cast<StandIn*>(self)->real; }

template <auto M> struct Forward;
template <class R, class... A, R (WINAPI Dev::*M)(A...)> struct Forward<M> {
    NO_TAIL_CALL static R WINAPI thunk(Dev* self, A... a) { return (real_of(self)->*M)(a...); }
};
NO_TAIL_CALL HRESULT WINAPI forward_QueryInterface(Dev* self, REFIID iid, void** out) { return real_of(self)->QueryInterface(iid, out); }
NO_TAIL_CALL ULONG WINAPI forward_AddRef(Dev* self) { return real_of(self)->AddRef(); }
NO_TAIL_CALL ULONG WINAPI forward_Release(Dev* self) { return real_of(self)->Release(); }   // the stand-in itself is never freed

template <class C, class R, class... A> unsigned slot_of(R (WINAPI C::*method)(A...)) {
    std::uintptr_t raw[2];   // as in install()
    std::memcpy(raw, &method, sizeof raw);
    return (raw[0] - 1) / sizeof(void*);
}

Dev* stand_in(Dev* real) {
    static void* vtable[kMethods];
    static StandIn* page = nullptr;
    static unsigned made = 0;
    if (!page) {
        vtable[0] = reinterpret_cast<void*>(forward_QueryInterface);
        vtable[1] = reinterpret_cast<void*>(forward_AddRef);
        vtable[2] = reinterpret_cast<void*>(forward_Release);
#define X(method) vtable[slot_of(&Dev::method)] = reinterpret_cast<void*>(Forward<&Dev::method>::thunk);
        DEVICE_METHODS(X)
#undef X
        for (void* entry : vtable)
            if (!entry) return real;   // DEVICE_METHODS lacks a method
        void* at = VirtualAlloc(reinterpret_cast<void*>(kStandInAt), 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        if (!at) {
            std::fprintf(g_log, "# the device's stand-in is not at its fixed address\n");
            at = VirtualAlloc(nullptr, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        }
        if (!at) return real;
        page = static_cast<StandIn*>(at);
    }
    static_assert(kStandIns * sizeof(StandIn) <= 4096);
    if (made == kStandIns) return real;
    StandIn* object = page + made++;
    *object = {vtable, real};
    return reinterpret_cast<Dev*>(object);
}

HRESULT (WINAPI* real_CreateDevice)(IDirect3D9*, UINT, D3DDEVTYPE, HWND, DWORD, D3DPRESENT_PARAMETERS*, Dev**) = nullptr;
HRESULT WINAPI my_CreateDevice(IDirect3D9* self, UINT adapter, D3DDEVTYPE type, HWND window, DWORD flags,
                               D3DPRESENT_PARAMETERS* pp, Dev** out) {
    HRESULT result = real_CreateDevice(self, adapter, type, window, flags, pp, out);
    if (FAILED(result)) return result;
    Guard guard;
    g_device_thread = GetCurrentThreadId();
    std::fprintf(g_log, "# device %ux%u, behavior flags %#lx\n", pp->BackBufferWidth, pp->BackBufferHeight, flags);
#define X(method) Hook<&Dev::method>::name = #method; install(*out, &Dev::method, Hook<&Dev::method>::thunk, Hook<&Dev::method>::real);
    DEVICE_METHODS(X)
#undef X
    *out = stand_in(*out);
    return result;
}

void start() {
    InitializeCriticalSection(&g_lock);
    const char* log = std::getenv("SPODE_D3D9_LOG");
    if (!log || !*log || !(g_log = std::fopen(log, "w"))) return;   // without a log the DLL only passes calls through
    std::fprintf(g_log, "# frame calls draws other-thread-calls writes bytes shape-hash call-hash data-hash\n");
    const char* range = std::getenv("SPODE_D3D9_CALLS");
    if (range && std::sscanf(range, "%u-%u", &g_trace_first, &g_trace_last) == 2)
        g_trace = std::fopen((std::string(log) + ".calls").c_str(), "w");
}

}  // namespace

// The one function the game imports. The real Direct3D 9 is SPODE_D3D9_REAL, or the system's.
extern "C" __declspec(dllexport) IDirect3D9* WINAPI Direct3DCreate9(UINT version) {
    char path[MAX_PATH];
    GetSystemDirectoryA(path, MAX_PATH);
    std::strcat(path, "\\d3d9.dll");
    const char* other = std::getenv("SPODE_D3D9_REAL");
    HMODULE real = LoadLibraryA(other && *other ? other : path);
    auto create = real ? reinterpret_cast<IDirect3D9* (WINAPI*)(UINT)>(reinterpret_cast<void*>(GetProcAddress(real, "Direct3DCreate9")))
                       : nullptr;
    IDirect3D9* d3d = create ? create(version) : nullptr;
    if (d3d && g_log) install(d3d, &IDirect3D9::CreateDevice, my_CreateDevice, real_CreateDevice);
    return d3d;
}

BOOL WINAPI DllMain(HINSTANCE, DWORD reason, void*) {
    if (reason == DLL_PROCESS_ATTACH) start();
    return TRUE;
}
