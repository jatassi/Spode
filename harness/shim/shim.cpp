// spodeshim: records an input tape from the original game, or replays one into it.
// See README.md for what is virtualized and how the DLL is loaded.
#include <windows.h>
#include <windowsx.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

#include "../tape/tape.h"
#include "sched.h"

namespace tp = spode::tape;
namespace sched = spode::sched;

namespace {

enum class Mode { Off, Record, Replay };
Mode g_mode = Mode::Off;
CRITICAL_SECTION g_lock;
struct Guard {
    Guard() { EnterCriticalSection(&g_lock); }
    ~Guard() { LeaveCriticalSection(&g_lock); }
};

std::string g_tape_path;
FILE* g_log = nullptr;
tp::Tape g_tape;
tp::Tick g_current;                 // record: the tick being filled
std::deque<tp::Event> g_queue;      // replay: events of the current tick not yet delivered
std::size_t g_tick = 0;             // index of the tick in progress
bool g_replay_done = false;
std::uint64_t g_record_dt_ns = 16'000'000, g_record_ticks = 0;
bool g_fast = false, g_exit_at_end = false;
std::size_t g_trace_first = 1, g_trace_last = 0;   // ticks to trace, from SPODE_SHIM_TRACE=<first>-<last>

// The virtual clock is in sched.cpp. It moves by the tick's dt at each presented frame, by a
// main-thread Sleep, and by a step on every read by the main thread, so that code waiting for
// time to pass always gets there.
std::uint64_t g_tick_end_ns = 0;
unsigned g_time_calls = 0, g_tsc_calls = 0, g_threads_started = 0, g_delivered = 0, g_unreplayed = 0, g_thread_ordinal = 0;

// Input state as the tape describes it. The game's polling calls are answered from here.
HWND g_window = nullptr;
POINT g_cursor{};                   // client coordinates
bool g_keys[256]{};

std::vector<std::uintptr_t> g_tsc_sites;

std::string env(const char* name) {
    const char* v = std::getenv(name);
    return v ? v : "";
}

void logf(const char* format, ...) {
    if (!g_log) return;
    va_list args;
    va_start(args, format);
    std::vfprintf(g_log, format, args);
    va_end(args);
    std::fflush(g_log);
}

std::uint64_t now_ns() {
    InterlockedIncrement(reinterpret_cast<LONG*>(&g_time_calls));
    return sched::read_clock();
}

// ---- time ----------------------------------------------------------------------------------

std::uint64_t unix_100ns() { return g_tape.initial.start_unix_ms * 10'000 + now_ns() / 100; }

DWORD WINAPI my_timeGetTime() { return static_cast<DWORD>(now_ns() / 1'000'000); }
DWORD WINAPI my_GetTickCount() { return static_cast<DWORD>(now_ns() / 1'000'000); }
BOOL WINAPI my_QueryPerformanceCounter(LARGE_INTEGER* out) {
    out->QuadPart = static_cast<LONGLONG>(now_ns() / 100);
    return TRUE;
}
BOOL WINAPI my_QueryPerformanceFrequency(LARGE_INTEGER* out) {
    out->QuadPart = 10'000'000;
    return TRUE;
}
void WINAPI my_GetSystemTimeAsFileTime(FILETIME* out) {
    std::uint64_t t = unix_100ns() + 116444736000000000ULL;   // 1601 to 1970
    out->dwLowDateTime = static_cast<DWORD>(t);
    out->dwHighDateTime = static_cast<DWORD>(t >> 32);
}
void WINAPI my_GetSystemTime(SYSTEMTIME* out) {
    FILETIME ft;
    my_GetSystemTimeAsFileTime(&ft);
    FileTimeToSystemTime(&ft, out);
}
__int64 __cdecl my_time64(__int64* out) {
    __int64 t = static_cast<__int64>(unix_100ns() / 10'000'000);
    if (out) *out = t;
    return t;
}
long __cdecl my_time32(long* out) {
    long t = static_cast<long>(my_time64(nullptr));
    if (out) *out = t;
    return t;
}
void WINAPI my_Sleep(DWORD ms) { sched::sleep(ms, FALSE, g_fast); }
DWORD WINAPI my_SleepEx(DWORD ms, BOOL alertable) { return sched::sleep(ms, alertable, g_fast); }
DWORD WINAPI my_WaitForSingleObject(HANDLE handle, DWORD ms) { return sched::wait(1, &handle, FALSE, ms, FALSE); }
DWORD WINAPI my_WaitForMultipleObjects(DWORD count, const HANDLE* handles, BOOL all, DWORD ms) {
    return sched::wait(count, handles, all, ms, FALSE);
}
DWORD WINAPI my_WaitForMultipleObjectsEx(DWORD count, const HANDLE* handles, BOOL all, DWORD ms, BOOL alertable) {
    return sched::wait(count, handles, all, ms, alertable);
}
void WINAPI my_EnterCriticalSection(CRITICAL_SECTION* section) { sched::enter(section); }
void WINAPI my_LeaveCriticalSection(CRITICAL_SECTION* section) {
    LeaveCriticalSection(section);
    sched::left(section);
}
DWORD WINAPI my_ResumeThread(HANDLE thread) {
    sched::resumed(thread);
    return ResumeThread(thread);
}

LONG CALLBACK on_exception(EXCEPTION_POINTERS* info) {   // a patched rdtsc
    if (info->ExceptionRecord->ExceptionCode != EXCEPTION_ILLEGAL_INSTRUCTION) return EXCEPTION_CONTINUE_SEARCH;
    std::uintptr_t at = info->ContextRecord->Eip;
    for (std::uintptr_t site : g_tsc_sites) {
        if (site != at) continue;
        std::uint64_t tsc = g_tape.initial.rng_seed + now_ns() * 3;
        InterlockedIncrement(reinterpret_cast<LONG*>(&g_tsc_calls));
        info->ContextRecord->Eax = static_cast<DWORD>(tsc);
        info->ContextRecord->Edx = static_cast<DWORD>(tsc >> 32);
        info->ContextRecord->Eip += 2;
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

// ---- input ---------------------------------------------------------------------------------

int button_vk(tp::MouseButton b) {
    static const int vk[] = {VK_LBUTTON, VK_RBUTTON, VK_MBUTTON, VK_XBUTTON1, VK_XBUTTON2};
    return vk[static_cast<int>(b)];
}

void apply(const tp::Event& event) {   // keeps the polled state in step with the events
    if (auto* k = std::get_if<tp::Key>(&event)) g_keys[k->vk & 0xFF] = k->action != tp::KeyAction::Up;
    if (auto* m = std::get_if<tp::MouseMove>(&event)) g_cursor = {m->x, m->y};
    if (auto* b = std::get_if<tp::MouseButtonEvent>(&event)) {
        g_cursor = {b->x, b->y};
        g_keys[button_vk(b->button)] = b->down;
    }
    if (auto* w = std::get_if<tp::MouseWheel>(&event)) g_cursor = {w->x, w->y};
}

constexpr UINT WM_SYSTIMER = 0x118;

bool is_input(UINT message) {
    return (message >= WM_KEYFIRST && message <= WM_KEYLAST) || (message >= WM_MOUSEFIRST && message <= WM_MOUSELAST);
}

bool to_event(const MSG& m, tp::Event& out) {
    int x = GET_X_LPARAM(m.lParam), y = GET_Y_LPARAM(m.lParam);
    auto button = [&](tp::MouseButton b, bool down) { out = tp::MouseButtonEvent{b, down, x, y}; return true; };
    switch (m.message) {
    case WM_MOUSEMOVE: out = tp::MouseMove{x, y}; return true;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: return button(tp::MouseButton::Left, true);
    case WM_LBUTTONUP: return button(tp::MouseButton::Left, false);
    case WM_RBUTTONDOWN: case WM_RBUTTONDBLCLK: return button(tp::MouseButton::Right, true);
    case WM_RBUTTONUP: return button(tp::MouseButton::Right, false);
    case WM_MBUTTONDOWN: case WM_MBUTTONDBLCLK: return button(tp::MouseButton::Middle, true);
    case WM_MBUTTONUP: return button(tp::MouseButton::Middle, false);
    case WM_MOUSEWHEEL: {
        POINT p{x, y};
        ScreenToClient(m.hwnd, &p);
        out = tp::MouseWheel{GET_WHEEL_DELTA_WPARAM(m.wParam), p.x, p.y};
        return true;
    }
    case WM_KEYDOWN: case WM_SYSKEYDOWN: case WM_KEYUP: case WM_SYSKEYUP: {
        bool up = m.message == WM_KEYUP || m.message == WM_SYSKEYUP;
        auto scancode = static_cast<std::uint16_t>(((m.lParam >> 16) & 0xFF) | ((m.lParam >> 24) & 1 ? 0xE000 : 0));
        out = tp::Key{up ? tp::KeyAction::Up : (m.lParam >> 30) & 1 ? tp::KeyAction::Repeat : tp::KeyAction::Down,
                      static_cast<std::uint16_t>(m.wParam), scancode};
        return true;
    }
    case WM_CHAR:
        if (m.wParam >= 0xD800 && m.wParam <= 0xDFFF) return false;   // half of a pair; the tape cannot hold it
        out = tp::Char{static_cast<std::uint32_t>(m.wParam)};
        return true;
    default: return false;
    }
}

WPARAM mouse_keys() {
    return (g_keys[VK_LBUTTON] ? MK_LBUTTON : 0) | (g_keys[VK_RBUTTON] ? MK_RBUTTON : 0) |
           (g_keys[VK_MBUTTON] ? MK_MBUTTON : 0) | (g_keys[VK_SHIFT] ? MK_SHIFT : 0) |
           (g_keys[VK_CONTROL] ? MK_CONTROL : 0);
}

bool to_message(const tp::Event& event, MSG& m) {   // reads the input state; see build()
    m = MSG{};
    m.hwnd = g_window;
    m.time = static_cast<DWORD>(sched::clock() / 1'000'000);
    m.pt = g_cursor;
    ClientToScreen(g_window, &m.pt);
    LPARAM at = MAKELPARAM(g_cursor.x, g_cursor.y);
    if (std::get_if<tp::MouseMove>(&event)) {
        m.message = WM_MOUSEMOVE, m.wParam = mouse_keys(), m.lParam = at;
    } else if (auto* b = std::get_if<tp::MouseButtonEvent>(&event)) {
        static const UINT down[] = {WM_LBUTTONDOWN, WM_RBUTTONDOWN, WM_MBUTTONDOWN, WM_XBUTTONDOWN, WM_XBUTTONDOWN};
        int i = static_cast<int>(b->button);
        m.message = down[i] + (b->down ? 0 : 1), m.wParam = mouse_keys(), m.lParam = at;
    } else if (auto* w = std::get_if<tp::MouseWheel>(&event)) {
        m.message = WM_MOUSEWHEEL, m.wParam = MAKEWPARAM(mouse_keys(), w->delta), m.lParam = MAKELPARAM(m.pt.x, m.pt.y);
    } else if (auto* k = std::get_if<tp::Key>(&event)) {
        bool up = k->action == tp::KeyAction::Up;
        bool sys = k->vk == VK_MENU || g_keys[VK_MENU];
        m.message = sys ? (up ? WM_SYSKEYUP : WM_SYSKEYDOWN) : (up ? WM_KEYUP : WM_KEYDOWN);
        m.wParam = k->vk;
        m.lParam = 1 | (LPARAM{k->scancode & 0xFF} << 16) | ((k->scancode & 0xFF00) == 0xE000 ? 0x01000000 : 0) | (up ? 0xC0000000 : k->action == tp::KeyAction::Repeat ? 0x40000000 : 0);
    } else if (auto* c = std::get_if<tp::Char>(&event)) {
        m.message = WM_CHAR, m.wParam = c->codepoint, m.lParam = 1;
    } else {
        return false;   // focus, resize and close are not replayed
    }
    return true;
}

// Builds the message for a taped event as it will look once the event has happened. Without
// `commit` the input state is put back, for a caller that only looks.
bool build(const tp::Event& event, MSG& m, bool commit) {
    POINT cursor = g_cursor;
    bool keys[256];
    std::memcpy(keys, g_keys, sizeof keys);
    apply(event);
    bool usable = to_message(event, m);
    if (!commit) g_cursor = cursor, std::memcpy(g_keys, keys, sizeof keys);
    return usable;
}

// Timers run on the virtual clock: a real one fires after real time, in a different tick each
// run. The game never gets a real timer; a due one is handed over when its queue is otherwise
// empty, which is when Windows hands timers over too.
struct Timer {
    HWND window;
    UINT_PTR id;
    std::uint64_t period_ns, due_ns;
    TIMERPROC routine;
};
std::vector<Timer> g_timers;
UINT_PTR g_timer_id = 0x7000;   // for timers without a window

UINT_PTR WINAPI my_SetTimer(HWND window, UINT_PTR id, UINT ms, TIMERPROC routine) {
    Guard guard;
    std::uint64_t period = std::uint64_t{ms < 10 ? 10 : ms} * 1'000'000;   // 10 ms is the shortest Windows allows
    logf("timer set in tick %zu: window %p id %#zx every %u ms\n", g_tick, static_cast<void*>(window), static_cast<std::size_t>(id), ms);
    for (Timer& t : g_timers)
        if (t.window == window && t.id == id && (window || id)) return t = {window, id, period, sched::clock() + period, routine}, id ? id : 1;
    if (!window) id = ++g_timer_id;
    g_timers.push_back({window, id, period, sched::clock() + period, routine});
    return id ? id : 1;
}
BOOL WINAPI my_KillTimer(HWND window, UINT_PTR id) {
    Guard guard;
    for (auto t = g_timers.begin(); t != g_timers.end(); ++t)
        if (t->window == window && t->id == id) return g_timers.erase(t), TRUE;
    return FALSE;
}
bool due_timer(MSG* m, HWND window, UINT lo, UINT hi, UINT flags) {
    if ((lo || hi) && (lo > WM_TIMER || hi < WM_TIMER)) return false;
    Guard guard;
    std::uint64_t now = sched::clock();
    Timer* first = nullptr;
    for (Timer& t : g_timers)
        if (t.due_ns <= now && (!window || t.window == window) && (!first || t.due_ns < first->due_ns)) first = &t;
    if (!first) return false;
    *m = MSG{first->window, WM_TIMER, first->id, reinterpret_cast<LPARAM>(first->routine), static_cast<DWORD>(now / 1'000'000), g_cursor};
    if (flags & PM_REMOVE) first->due_ns = now + first->period_ns;
    return true;
}

BOOL peek(BOOL (WINAPI* real)(MSG*, HWND, UINT, UINT, UINT), MSG* m, HWND window, UINT lo, UINT hi, UINT flags) {
    if (g_mode == Mode::Replay && g_window) {
        Guard guard;
        while (!g_queue.empty()) {
            tp::Event event = g_queue.front();
            MSG made;
            if (!build(event, made, false)) {   // focus, resize or close: nothing to hand over
                g_queue.pop_front(), apply(event), ++g_unreplayed;
                continue;
            }
            // Not what this caller asked for: leave it queued for a later call.
            if ((window && window != g_window) || ((lo || hi) && (made.message < lo || made.message > hi))) break;
            if (flags & PM_REMOVE) g_queue.pop_front(), build(event, made, true), ++g_delivered;
            *m = made;
            return TRUE;
        }
    }
    for (;;) {
        BOOL got = real(m, window, lo, hi, flags);
        if (!got) return due_timer(m, window, lo, hi, flags);
        if (m->message == WM_SYSTIMER) {   // a timer of Windows' own, on real time: handled here, out of the game's sight
            if (!(flags & PM_REMOVE)) real(m, m->hwnd, WM_SYSTIMER, WM_SYSTIMER, PM_REMOVE);
            DispatchMessageW(m);
            continue;
        }
        if (g_trace_first <= g_tick && g_tick <= g_trace_last) logf("  message %#x %#zx %#zx\n", m->message, static_cast<std::size_t>(m->wParam), static_cast<std::size_t>(m->lParam));
        if (g_mode == Mode::Replay && is_input(m->message)) {   // live input is not part of the tape
            if (!(flags & PM_REMOVE)) real(m, m->hwnd, m->message, m->message, PM_REMOVE);
            continue;
        }
        tp::Event event;
        if (g_mode == Mode::Record && (flags & PM_REMOVE) && to_event(*m, event)) {
            Guard guard;
            if (!g_window) g_window = m->hwnd;
            apply(event);
            g_current.events.push_back(event);
        }
        return TRUE;
    }
}
BOOL WINAPI my_PeekMessageA(MSG* m, HWND w, UINT lo, UINT hi, UINT f) { return peek(PeekMessageA, m, w, lo, hi, f); }
BOOL WINAPI my_PeekMessageW(MSG* m, HWND w, UINT lo, UINT hi, UINT f) { return peek(PeekMessageW, m, w, lo, hi, f); }
BOOL WINAPI my_GetCursorPos(POINT* out) {
    *out = g_cursor;
    return g_window ? ClientToScreen(g_window, out) : TRUE;
}
SHORT WINAPI my_GetKeyState(int vk) { return g_keys[vk & 0xFF] ? static_cast<SHORT>(0x8000) : 0; }
BOOL WINAPI my_GetKeyboardState(BYTE* out) {
    for (int i = 0; i < 256; ++i) out[i] = g_keys[i] ? 0x80 : 0;
    return TRUE;
}

// ---- threads -------------------------------------------------------------------------------

struct Start {
    unsigned ordinal;
    void* routine;
    void* argument;
    void* thread;   // the scheduler's
};
template <typename Routine>
unsigned run(void* raw) {
    Start start = *static_cast<Start*>(raw);
    delete static_cast<Start*>(raw);
    sched::born(start.thread);
    logf("thread %u runs\n", start.ordinal);
    auto result = static_cast<unsigned>(reinterpret_cast<Routine>(start.routine)(start.argument));
    logf("thread %u ends\n", start.ordinal);
    sched::died();
    return result;
}
DWORD WINAPI run_win32(void* raw) { return run<LPTHREAD_START_ROUTINE>(raw); }
unsigned __stdcall run_crt(void* raw) { return run<unsigned (__stdcall*)(void*)>(raw); }

Start* note_thread(void* routine, void* argument, DWORD flags, const char* how) {
    Guard guard;
    ++g_threads_started;
    auto* start = new Start{++g_thread_ordinal, routine, argument, sched::spawn(flags & CREATE_SUSPENDED)};
    auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleA(nullptr));
    logf("thread %u created in tick %zu by %s, routine at image offset %#zx\n", start->ordinal, g_tick, how,
         static_cast<std::size_t>(reinterpret_cast<std::uintptr_t>(routine) - base));
    return start;
}
HANDLE WINAPI my_CreateThread(SECURITY_ATTRIBUTES* sa, SIZE_T stack, LPTHREAD_START_ROUTINE routine, void* argument,
                              DWORD flags, DWORD* id) {
    Start* start = note_thread(reinterpret_cast<void*>(routine), argument, flags, "CreateThread");
    void* thread = start->thread;   // the new thread frees `start` as soon as it runs
    DWORD made = 0;
    HANDLE handle = CreateThread(sa, stack, run_win32, start, flags, &made);
    sched::created(thread, handle ? made : 0);
    if (!handle) delete start;
    if (id && handle) *id = made;
    return handle;
}
using BeginThreadEx = std::uintptr_t (__cdecl*)(void*, unsigned, unsigned (__stdcall*)(void*), void*, unsigned, unsigned*);
BeginThreadEx real_beginthreadex = nullptr;
std::uintptr_t __cdecl my_beginthreadex(void* sa, unsigned stack, unsigned (__stdcall* routine)(void*), void* argument,
                                        unsigned flags, unsigned* id) {
    Start* start = note_thread(reinterpret_cast<void*>(routine), argument, flags, "_beginthreadex");
    void* thread = start->thread;
    unsigned made = 0;
    std::uintptr_t handle = real_beginthreadex(sa, stack, run_crt, start, flags, &made);
    sched::created(thread, handle ? made : 0);
    if (!handle) delete start;
    if (id && handle) *id = made;
    return handle;
}

// ---- frames --------------------------------------------------------------------------------

void finish(const char* why) {
    logf("%s after %zu ticks\n", why, g_tick);
    if (g_mode == Mode::Record) {
        std::vector<std::uint8_t> bytes;
        std::string error;
        if (!tp::encode(g_tape, bytes, error)) {
            logf("cannot encode the tape: %s\n", error.c_str());
        } else if (FILE* f = std::fopen(g_tape_path.c_str(), "wb")) {
            std::fwrite(bytes.data(), 1, bytes.size(), f);
            std::fclose(f);
            logf("wrote %zu bytes to the tape\n", bytes.size());
        }
        TerminateProcess(GetCurrentProcess(), 0);
    }
    g_replay_done = true;
    if (g_exit_at_end) TerminateProcess(GetCurrentProcess(), 0);
}

void on_frame() {   // after each presented frame: close the tick and open the next
    Guard guard;
    std::uint64_t dt = g_record_dt_ns, now = sched::clock();
    sched::Counts counts = sched::take_counts();
    if (g_mode == Mode::Record) {
        g_tape.ticks.push_back(g_current);
    } else if (!g_replay_done) {
        if (!g_queue.empty()) logf("tick %zu: %zu events were not taken\n", g_tick, g_queue.size());
        if (g_unreplayed) logf("tick %zu: %u events have no message and were skipped\n", g_tick, g_unreplayed);
        for (const tp::Event& event : g_queue) apply(event);
        g_queue.clear();
    }
    logf("tick %zu events %zu time-calls %u tsc %u threads %u late %d switches %u advances %u outside %u locks %u\n", g_tick,
         g_mode == Mode::Record ? g_current.events.size() : static_cast<std::size_t>(g_delivered), g_time_calls,
         g_tsc_calls, g_threads_started, now > g_tick_end_ns ? 1 : 0, counts.switches, counts.advances, counts.outside, counts.locks);
    g_time_calls = g_tsc_calls = g_threads_started = g_delivered = g_unreplayed = 0;
    ++g_tick;
    sched::trace(g_tick >= g_trace_first && g_tick <= g_trace_last);
    if (g_mode == Mode::Record) {
        bool stop = g_record_ticks && g_tick >= g_record_ticks;
        if (!stop && g_tick % 16 == 0) stop = GetFileAttributesA((g_tape_path + ".stop").c_str()) != INVALID_FILE_ATTRIBUTES;
        if (stop) finish("recording stopped");
        g_current = tp::Tick{dt, {}};
    } else if (!g_replay_done) {
        if (g_tick >= g_tape.ticks.size()) {
            finish("replay finished");
        } else {
            dt = g_tape.ticks[g_tick].dt_ns;
            g_queue.assign(g_tape.ticks[g_tick].events.begin(), g_tape.ticks[g_tick].events.end());
        }
    }
    now = g_tick_end_ns > now ? g_tick_end_ns : now;   // a tick lasts at least its dt
    sched::move_clock(now);
    g_tick_end_ns = now + dt;
}

void patch(void** slot, void* value) {
    DWORD old;
    VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old);
    *slot = value;
    VirtualProtect(slot, sizeof(void*), old, &old);
}

using PresentFn = HRESULT (WINAPI*)(void*, const RECT*, const RECT*, HWND, const void*);
using CreateDeviceFn = HRESULT (WINAPI*)(void*, UINT, int, HWND, DWORD, void*, void**);
PresentFn real_Present = nullptr;
CreateDeviceFn real_CreateDevice = nullptr;

HRESULT WINAPI my_Present(void* self, const RECT* a, const RECT* b, HWND w, const void* r) {
    HRESULT result = real_Present(self, a, b, w, r);
    on_frame();
    sched::yield();
    return result;
}
HRESULT WINAPI my_CreateDevice(void* self, UINT adapter, int type, HWND window, DWORD flags, void* pp, void** out) {
    HRESULT result = real_CreateDevice(self, adapter, type, window, flags, pp, out);
    if (SUCCEEDED(result) && !real_Present) {
        void** vtable = *reinterpret_cast<void***>(*out);
        real_Present = reinterpret_cast<PresentFn>(vtable[17]);
        patch(&vtable[17], reinterpret_cast<void*>(my_Present));
        if (g_mode == Mode::Replay || !g_window) g_window = window;
        const UINT* size = static_cast<const UINT*>(pp);   // BackBufferWidth, BackBufferHeight
        if (g_mode == Mode::Record) g_tape.initial.width = size[0], g_tape.initial.height = size[1];
        logf("device created %ux%u, behavior flags %#lx\n", size[0], size[1], flags);
    }
    return result;
}
void* (WINAPI* real_Direct3DCreate9)(UINT) = nullptr;
void* WINAPI my_Direct3DCreate9(UINT version) {
    void* d3d = real_Direct3DCreate9(version);
    if (d3d && !real_CreateDevice) {
        void** vtable = *reinterpret_cast<void***>(d3d);
        real_CreateDevice = reinterpret_cast<CreateDeviceFn>(vtable[16]);
        patch(&vtable[16], reinterpret_cast<void*>(my_CreateDevice));
    }
    return d3d;
}

// ---- setup ---------------------------------------------------------------------------------

// Points every import of `function` from `dll` in the game executable at `replacement`.
void* hook(const char* dll, const char* function, void* replacement) {
    HMODULE module = GetModuleHandleA(dll);
    void* target = module ? reinterpret_cast<void*>(GetProcAddress(module, function)) : nullptr;
    if (!target) return nullptr;
    if (("," + env("SPODE_SHIM_SKIP") + ",").find(std::string(",") + function + ",") != std::string::npos) {
        logf("hook %s!%s: skipped\n", dll, function);   // for finding which hook upsets the game
        return target;
    }
    auto* base = reinterpret_cast<std::uint8_t*>(GetModuleHandleA(nullptr));
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    int patched = 0;
    for (auto* d = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress); d->Name; ++d)
        for (auto** slot = reinterpret_cast<void**>(base + d->FirstThunk); *slot; ++slot)
            if (*slot == target) patch(slot, replacement), ++patched;
    logf("hook %s!%s: %d import slots\n", dll, function, patched);
    return target;
}

void load_tsc_sites(const std::string& path) {
    FILE* f = path.empty() ? nullptr : std::fopen(path.c_str(), "r");
    if (!f && !path.empty()) logf("cannot open the rdtsc list %s; seeds are not virtualized\n", path.c_str());
    if (!f) return;
    unsigned long at;
    int patched = 0;
    while (std::fscanf(f, "%lx", &at) == 1) {
        auto* code = reinterpret_cast<std::uint8_t*>(at);
        DWORD old;
        if (!VirtualProtect(code, 2, PAGE_EXECUTE_READWRITE, &old)) continue;
        if (code[0] == 0x0F && code[1] == 0x31) code[1] = 0x0B, g_tsc_sites.push_back(at), ++patched;   // rdtsc to ud2
        VirtualProtect(code, 2, old, &old);
    }
    std::fclose(f);
    if (patched) AddVectoredExceptionHandler(1, on_exception);
    logf("patched %d rdtsc sites\n", patched);
}

void start() {
    InitializeCriticalSection(&g_lock);
    std::string mode = env("SPODE_SHIM");
    g_mode = mode == "record" ? Mode::Record : mode == "replay" ? Mode::Replay : Mode::Off;
    if (g_mode == Mode::Off) return;
    g_tape_path = env("SPODE_TAPE");
    std::string log = env("SPODE_SHIM_LOG");
    if (!log.empty()) g_log = std::fopen(log.c_str(), "w");
    g_fast = env("SPODE_SHIM_FAST") == "1";
    g_exit_at_end = env("SPODE_SHIM_EXIT") == "1";
    std::sscanf(env("SPODE_SHIM_TRACE").c_str(), "%zu-%zu", &g_trace_first, &g_trace_last);
    if (g_mode == Mode::Record) {
        if (!env("SPODE_SHIM_DT_MS").empty()) g_record_dt_ns = std::strtoull(env("SPODE_SHIM_DT_MS").c_str(), nullptr, 10) * 1'000'000;
        g_record_ticks = std::strtoull(env("SPODE_SHIM_TICKS").c_str(), nullptr, 10);
        g_tape.initial.rng_seed = env("SPODE_SHIM_SEED").empty() ? 1 : std::strtoull(env("SPODE_SHIM_SEED").c_str(), nullptr, 10);
        g_tape.initial.start_unix_ms = 1'228'953'600'000;   // 2008-12-11, a fixed date for every recording
        g_current.dt_ns = g_record_dt_ns;
    } else {
        std::vector<std::uint8_t> bytes;
        std::string error = "cannot open the tape";
        if (FILE* f = std::fopen(g_tape_path.c_str(), "rb")) {
            std::uint8_t buffer[65536];
            for (std::size_t n; (n = std::fread(buffer, 1, sizeof buffer, f)) > 0;) bytes.insert(bytes.end(), buffer, buffer + n);
            std::fclose(f);
            error.clear();
        }
        if (!error.empty() || !tp::decode(bytes.data(), bytes.size(), g_tape, error) || g_tape.ticks.empty()) {
            logf("replay is off: %s\n", error.empty() ? "the tape has no ticks" : error.c_str());
            g_mode = Mode::Off;
            return;
        }
        g_queue.assign(g_tape.ticks[0].events.begin(), g_tape.ticks[0].events.end());
        g_record_dt_ns = g_tape.ticks.back().dt_ns;   // the step to keep using after the tape ends
    }
    g_tick_end_ns = g_mode == Mode::Record ? g_record_dt_ns : g_tape.ticks[0].dt_ns;   // tick 0 has a length too
    bool cooperative = env("SPODE_SHIM_THREADS") != "free";
    logf("mode %s, seed %llu, threads %s\n", mode.c_str(), static_cast<unsigned long long>(g_tape.initial.rng_seed),
         cooperative ? "scheduled" : "free");
    sched::start(cooperative, logf);   // the loader runs this on the game's first thread
    hook("winmm.dll", "timeGetTime", reinterpret_cast<void*>(my_timeGetTime));
    hook("kernel32.dll", "GetTickCount", reinterpret_cast<void*>(my_GetTickCount));
    hook("kernel32.dll", "QueryPerformanceCounter", reinterpret_cast<void*>(my_QueryPerformanceCounter));
    hook("kernel32.dll", "QueryPerformanceFrequency", reinterpret_cast<void*>(my_QueryPerformanceFrequency));
    hook("kernel32.dll", "GetSystemTimeAsFileTime", reinterpret_cast<void*>(my_GetSystemTimeAsFileTime));
    hook("kernel32.dll", "GetSystemTime", reinterpret_cast<void*>(my_GetSystemTime));
    hook("kernel32.dll", "Sleep", reinterpret_cast<void*>(my_Sleep));
    hook("kernel32.dll", "SleepEx", reinterpret_cast<void*>(my_SleepEx));
    hook("kernel32.dll", "CreateThread", reinterpret_cast<void*>(my_CreateThread));
    hook("kernel32.dll", "ResumeThread", reinterpret_cast<void*>(my_ResumeThread));
    if (cooperative) {
        hook("kernel32.dll", "WaitForSingleObject", reinterpret_cast<void*>(my_WaitForSingleObject));
        hook("kernel32.dll", "WaitForMultipleObjects", reinterpret_cast<void*>(my_WaitForMultipleObjects));
        hook("kernel32.dll", "WaitForMultipleObjectsEx", reinterpret_cast<void*>(my_WaitForMultipleObjectsEx));
        hook("kernel32.dll", "EnterCriticalSection", reinterpret_cast<void*>(my_EnterCriticalSection));
        hook("kernel32.dll", "LeaveCriticalSection", reinterpret_cast<void*>(my_LeaveCriticalSection));
    }
    hook("msvcr90.dll", "_time64", reinterpret_cast<void*>(my_time64));
    hook("msvcr90.dll", "_time32", reinterpret_cast<void*>(my_time32));
    real_beginthreadex = reinterpret_cast<BeginThreadEx>(hook("msvcr90.dll", "_beginthreadex", reinterpret_cast<void*>(my_beginthreadex)));
    hook("user32.dll", "PeekMessageA", reinterpret_cast<void*>(my_PeekMessageA));
    hook("user32.dll", "PeekMessageW", reinterpret_cast<void*>(my_PeekMessageW));
    hook("user32.dll", "SetTimer", reinterpret_cast<void*>(my_SetTimer));
    hook("user32.dll", "KillTimer", reinterpret_cast<void*>(my_KillTimer));
    hook("user32.dll", "GetCursorPos", reinterpret_cast<void*>(my_GetCursorPos));
    hook("user32.dll", "GetKeyState", reinterpret_cast<void*>(my_GetKeyState));
    hook("user32.dll", "GetAsyncKeyState", reinterpret_cast<void*>(my_GetKeyState));
    hook("user32.dll", "GetKeyboardState", reinterpret_cast<void*>(my_GetKeyboardState));
    real_Direct3DCreate9 = reinterpret_cast<void* (WINAPI*)(UINT)>(hook("d3d9.dll", "Direct3DCreate9", reinterpret_cast<void*>(my_Direct3DCreate9)));
    load_tsc_sites(env("SPODE_SHIM_TSC_SITES"));
}

}  // namespace

// The DLL stands in for dinput8.dll, which the game imports, and passes its one call through.
extern "C" __declspec(dllexport) HRESULT WINAPI DirectInput8Create(HINSTANCE instance, DWORD version, REFIID iid,
                                                                   void** out, void* outer) {
    char path[MAX_PATH];
    GetSystemDirectoryA(path, MAX_PATH);
    std::strcat(path, "\\dinput8.dll");
    HMODULE real = LoadLibraryA(path);
    auto create = real ? reinterpret_cast<HRESULT (WINAPI*)(HINSTANCE, DWORD, REFIID, void**, void*)>(
                             reinterpret_cast<void*>(GetProcAddress(real, "DirectInput8Create")))
                       : nullptr;
    return create ? create(instance, version, iid, out, outer) : E_FAIL;
}

BOOL WINAPI DllMain(HINSTANCE, DWORD reason, void*) {
    if (reason == DLL_PROCESS_ATTACH) start();
    return TRUE;
}
