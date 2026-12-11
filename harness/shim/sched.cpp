#include "sched.h"

#include <algorithm>
#include <cstdio>
#include <vector>

namespace spode::sched {
namespace {

constexpr std::uint64_t kStep = 100;      // ns a clock read moves the reader's time
constexpr std::uint64_t kLockStep = 25;   // ns taking a lock moves the main thread's time

enum class Kind { None, Yield, Sleep, Handles, Lock };
struct Wait {
    Kind kind = Kind::None;
    DWORD count = 0;
    const HANDLE* handles = nullptr;
    BOOL all = FALSE, alertable = FALSE;
    CRITICAL_SECTION* section = nullptr;
    bool timed = false;
    std::uint64_t deadline = 0;
    DWORD result = 0, error = 0;
};
struct Thread {
    unsigned ordinal = 0;
    DWORD id = 0;
    bool scheduled = false, suspended = false;
    HANDLE wake = nullptr;         // set to hand this thread the token
    Wait wait;
    std::uint64_t seen = ~0ull;    // g_progress when its wait last failed
    std::uint64_t view = 0;        // the time it last read
};

// One game thread runs at a time: the one that holds the token. The others sit in `park`. The
// token holder alone touches the state below, except the clock. The clock and the list of
// threads change under g_lock; a Thread is never freed, so the watchdog can read one.
bool g_cooperative = false, g_trace = false;
void (*g_log)(const char*, ...) = nullptr;
DWORD g_tls = TLS_OUT_OF_INDEXES;
CRITICAL_SECTION g_lock;
std::uint64_t g_clock = 0;
Thread* g_main = nullptr;
std::vector<Thread*> g_threads;    // scheduled threads in creation order
std::vector<HANDLE> g_dying;       // threads that handed the token on and are about to end
Thread* g_yielder = nullptr;
std::uint64_t g_progress = 0;      // counts waits that ended
unsigned g_next_ordinal = 0, g_lock_waiters = 0;
std::uint64_t g_next_deadline = ~0ull;   // when the first sleep or time limit of another thread ends
LONG g_switches = 0, g_advances = 0, g_outside = 0, g_locks = 0, g_frames = 0;

Thread* self() {
    DWORD error = GetLastError();   // TlsGetValue clears it, and the calls this stands in for do not
    auto* me = static_cast<Thread*>(TlsGetValue(g_tls));
    if (!me) TlsSetValue(g_tls, me = new Thread);   // a thread the game did not start through the shim
    SetLastError(error);
    return me;
}
void list(Thread* thread, bool add) {
    EnterCriticalSection(&g_lock);
    if (add) g_threads.push_back(thread);
    else g_threads.erase(std::find(g_threads.begin(), g_threads.end(), thread));
    LeaveCriticalSection(&g_lock);
}
bool scheduled(Thread* me) { return g_cooperative && me->scheduled; }

Thread* after(Thread* t) {
    auto at = std::find(g_threads.begin(), g_threads.end(), t);
    return at == g_threads.end() || at + 1 == g_threads.end() ? g_threads.front() : at[1];
}

// Cannot go on whatever the others do, so there is no need to wake it to ask.
bool idle(const Thread* t) {
    return t->suspended || (t->wait.kind == Kind::Sleep && !t->wait.alertable && (!t->wait.timed || t->wait.deadline > clock()));
}

// Tries a thread's own wait without blocking. Only that thread can, because a mutex belongs to
// the thread that takes it.
bool poll(Thread* me) {
    Wait& w = me->wait;
    bool late = w.timed && clock() >= w.deadline;
    switch (w.kind) {
    case Kind::None: return true;
    case Kind::Yield: return false;   // decided in park
    case Kind::Lock: return TryEnterCriticalSection(w.section) != 0;
    case Kind::Sleep:
        w.result = w.alertable ? SleepEx(0, TRUE) : 0;
        return w.result == WAIT_IO_COMPLETION || late;
    case Kind::Handles:
        w.result = WaitForMultipleObjectsEx(w.count, w.handles, w.all, 0, w.alertable);
        w.error = GetLastError();
        return w.result != WAIT_TIMEOUT || late;
    }
    return true;
}

// Every thread has looked and none can go on. If one is sleeping, time moves to the end of the
// earliest sleep. Otherwise the game is waiting on something outside it, such as a thread of a
// library: real time passes, and waits with a time limit see it.
void stall() {
    const Thread* first = nullptr;
    bool timed = false;
    for (const Thread* t : g_threads) {
        timed |= t->wait.timed;
        if (t->wait.kind == Kind::Sleep && t->wait.timed && !t->suspended && (!first || t->wait.deadline < first->wait.deadline)) first = t;
    }
    if (first) {
        move_clock(first->wait.deadline);
        ++g_advances;
        return;
    }
    Sleep(1);
    ++g_outside;
    if (timed) move_clock(clock() + 1'000'000);
}

const char* name(Kind kind) {
    static const char* names[] = {"running", "yield", "sleep", "wait", "lock"};
    return names[static_cast<int>(kind)];
}

// Gives up the token until this thread's wait ends. Called with the token, unless `holding` is
// false: then it waits to be handed it first.
DWORD park(Thread* me, bool holding = true) {
    me->seen = ~0ull;
    if (!holding) WaitForSingleObject(me->wake, INFINITE);
    for (;;) {
        // A thread that handed the token on as it ended is gone before anyone else goes on.
        for (HANDLE dying : g_dying) WaitForSingleObject(dying, INFINITE), CloseHandle(dying);
        g_dying.clear();
        bool round = me->seen == g_progress;   // the token went all the way round and nothing ran
        if (me->wait.kind == Kind::Yield ? round : poll(me)) break;
        if (round && g_yielder && g_yielder != me) {
            SetEvent(g_yielder->wake);
            WaitForSingleObject(me->wake, INFINITE);
            continue;
        }
        if (round) {
            stall();
            ++g_progress;
            continue;
        }
        me->seen = g_progress;
        Thread* next = me;
        do next = after(next);
        while (next != me && idle(next));
        if (next == me) continue;
        InterlockedIncrement(&g_switches);
        SetEvent(next->wake);
        WaitForSingleObject(me->wake, INFINITE);
    }
    ++g_progress;
    if (g_trace) g_log("  %u %s %#lx at %llu\n", me->ordinal, name(me->wait.kind), me->wait.result, clock());
    if (me == g_main) {
        g_next_deadline = ~0ull;
        for (const Thread* t : g_threads)
            if (t != me && t->wait.timed && !t->suspended) g_next_deadline = std::min(g_next_deadline, t->wait.deadline);
    }
    DWORD result = me->wait.result;
    if (me->wait.kind == Kind::Handles) SetLastError(me->wait.error);
    me->wait = Wait{};
    return result;
}

void set_limit(Wait& w, DWORD ms) {
    w.timed = ms != INFINITE;
    w.deadline = clock() + (ms ? std::uint64_t{ms} * 1'000'000 : kStep);
}

// Logs where a thread is: its instruction pointer and the code addresses on its stack. Nothing
// is logged while the thread is stopped, because it may be the one holding the log.
void where(DWORD id) {
    HANDLE thread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, id);
    if (!thread) return;
    CONTEXT context{};
    context.ContextFlags = CONTEXT_CONTROL;
    std::uintptr_t found[24];
    int count = 0;
    bool stopped = SuspendThread(thread) != DWORD(-1), known = stopped && GetThreadContext(thread, &context);
    auto* stack = reinterpret_cast<const std::uintptr_t*>(context.Esp);
    MEMORY_BASIC_INFORMATION info;
    for (int i = 0; known && i < 2048 && count < 24; ++i) {
        if (IsBadReadPtr(stack + i, sizeof *stack)) break;
        if (stack[i] < 0x10000 || !VirtualQuery(reinterpret_cast<void*>(stack[i]), &info, sizeof info)) continue;
        if (info.Type == MEM_IMAGE && (info.Protect & (PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) found[count++] = stack[i];
    }
    if (stopped) ResumeThread(thread);
    CloseHandle(thread);
    if (!known) return;
    char line[400];
    int length = std::snprintf(line, sizeof line, "    at %#lx, stack:", context.Eip);
    for (int i = 0; i < count; ++i) length += std::snprintf(line + length, sizeof line - length, " %#zx", found[i]);
    g_log("%s\n", line);
}

// Says where every thread is when no frame has ended for a while: a hang is otherwise silent.
DWORD WINAPI watchdog(void*) {
    LONG last = -1;
    for (int quiet = 0;; Sleep(5000)) {
        LONG now = g_frames;
        quiet = now == last ? quiet + 1 : 0;
        last = now;
        if (quiet != 2 && (quiet == 0 || quiet % 12)) continue;
        EnterCriticalSection(&g_lock);
        std::vector<Thread*> threads = g_threads;
        LeaveCriticalSection(&g_lock);
        g_log("no frame for %d s; clock %llu, progress %llu, switches %ld\n", quiet * 5, clock(), g_progress, g_switches);
        for (const Thread* t : threads) {
            g_log("  thread %u id %lu %s%s handles %lu limit %lld ns\n", t->ordinal, t->id, t->suspended ? "suspended " : "",
                  name(t->wait.kind), t->wait.count, t->wait.timed ? static_cast<long long>(t->wait.deadline - clock()) : -1ll);
            where(t->id);
        }
    }
}

}  // namespace

void start(bool cooperative, void (*log)(const char*, ...)) {
    InitializeCriticalSection(&g_lock);
    g_tls = TlsAlloc();
    g_cooperative = cooperative;
    g_log = log;
    g_main = self();
    g_main->scheduled = true;
    g_main->id = GetCurrentThreadId();
    g_main->wake = CreateEventA(nullptr, FALSE, FALSE, nullptr);
    list(g_main, true);
    if (cooperative) CloseHandle(CreateThread(nullptr, 0, watchdog, nullptr, 0, nullptr));
}

std::uint64_t clock() {
    EnterCriticalSection(&g_lock);
    std::uint64_t now = g_clock;
    LeaveCriticalSection(&g_lock);
    return now;
}
void move_clock(std::uint64_t to) {
    EnterCriticalSection(&g_lock);
    g_clock = std::max(g_clock, to);
    LeaveCriticalSection(&g_lock);
}
std::uint64_t read_clock() {
    Thread* me = self();
    EnterCriticalSection(&g_lock);
    std::uint64_t now = me == g_main ? g_clock += kStep : me->view = std::max(g_clock, me->view + kStep);
    LeaveCriticalSection(&g_lock);
    if (g_trace) g_log("  %u reads %llu\n", me->ordinal, now);
    if (me == g_main && now >= g_next_deadline) yield();
    return now;
}

DWORD sleep(DWORD ms, BOOL alertable, bool skip_real_sleep) {
    Thread* me = self();
    if (me == g_main) {
        if (ms != INFINITE) move_clock(clock() + std::uint64_t{ms} * 1'000'000);
        yield();
        return skip_real_sleep && !alertable && ms != INFINITE ? 0 : SleepEx(ms, alertable);
    }
    if (!scheduled(me)) {
        if (ms != INFINITE) me->view += std::uint64_t{ms} * 1'000'000;
        return SleepEx(ms, alertable);
    }
    me->wait.kind = Kind::Sleep, me->wait.alertable = alertable;
    set_limit(me->wait, ms);
    return park(me);
}

DWORD wait(DWORD count, const HANDLE* handles, BOOL all, DWORD ms, BOOL alertable) {
    Thread* me = self();
    if (!scheduled(me) || ms == 0) return WaitForMultipleObjectsEx(count, handles, all, ms, alertable);
    me->wait.kind = Kind::Handles, me->wait.count = count, me->wait.handles = handles, me->wait.all = all, me->wait.alertable = alertable;
    set_limit(me->wait, ms);
    return park(me);
}

// The game has loops that take a lock, look at what another thread has done, and go round
// again without sleeping or reading the clock. Taking a lock moves the main thread's time a
// little so that such a loop reaches the moment a sleeping thread wakes.
void enter(CRITICAL_SECTION* section) {
    Thread* me = self();
    if (me == g_main && g_cooperative) {
        move_clock(clock() + kLockStep);
        ++g_locks;
        if (clock() >= g_next_deadline) yield();
    }
    if (TryEnterCriticalSection(section)) return;
    if (!scheduled(me)) return EnterCriticalSection(section);
    me->wait.kind = Kind::Lock, me->wait.section = section;
    ++g_lock_waiters;
    park(me);
    --g_lock_waiters;
}

// A thread waiting for a lock goes on as soon as the main thread lets go of it, as it would
// if the threads ran freely. Otherwise a loop that takes the lock again at once keeps it for good.
void left(CRITICAL_SECTION* section) {
    if (!g_lock_waiters || self() != g_main) return;
    for (const Thread* t : g_threads)
        if (t->wait.kind == Kind::Lock && t->wait.section == section) return yield();
}

void yield() {
    if (!g_cooperative || self() != g_main || g_threads.size() < 2) return;
    g_main->wait.kind = Kind::Yield;
    g_yielder = g_main;
    park(g_main);
    g_yielder = nullptr;
}

void* spawn(bool suspended) {
    Thread* me = self();
    if (!scheduled(me)) return nullptr;
    auto* thread = new Thread;
    thread->ordinal = ++g_next_ordinal;
    thread->scheduled = true, thread->suspended = suspended;
    thread->wake = CreateEventA(nullptr, FALSE, FALSE, nullptr);
    thread->view = me->view;
    list(thread, true);
    return thread;
}
void created(void* thread, DWORD id) {
    if (!thread) return;
    static_cast<Thread*>(thread)->id = id;
    if (!id) list(static_cast<Thread*>(thread), false);   // it was not made after all
}
void resumed(HANDLE handle) {
    DWORD id = GetThreadId(handle);
    if (!scheduled(self())) return;
    for (Thread* t : g_threads)
        if (t->id == id) t->suspended = false;
}
void born(void* thread) {
    if (!thread) return;
    TlsSetValue(g_tls, thread);
    park(static_cast<Thread*>(thread), false);
}
void died() {
    Thread* me = self();
    if (!scheduled(me)) return;
    Thread* next = after(me);
    while (next->suspended) next = after(next);   // not running yet, so it could not pass the token on
    list(me, false);
    HANDLE handle;
    if (DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &handle, SYNCHRONIZE, FALSE, 0)) g_dying.push_back(handle);
    ++g_progress;
    me->scheduled = false;
    SetEvent(next->wake);
}

void trace(bool on) { g_trace = on; }

Counts take_counts() {
    InterlockedIncrement(&g_frames);
    return {static_cast<unsigned>(InterlockedExchange(&g_switches, 0)), static_cast<unsigned>(InterlockedExchange(&g_advances, 0)),
            static_cast<unsigned>(InterlockedExchange(&g_outside, 0)), static_cast<unsigned>(InterlockedExchange(&g_locks, 0))};
}

}  // namespace spode::sched
