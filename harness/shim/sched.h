// The shim's virtual clock and its thread scheduler. See README.md, "Threads".
#pragma once
#include <windows.h>
#include <cstdint>

namespace spode::sched {

// Call on the game's first thread. With `cooperative` off, threads run freely and only the
// clock is kept.
void start(bool cooperative, void (*log)(const char* format, ...));

// The clock belongs to the main thread: only its reads, its sleeps and the frame boundary move
// it. Any other thread reads a view of its own that never falls behind the clock and moves one
// step per read.
std::uint64_t clock();
std::uint64_t read_clock();
void move_clock(std::uint64_t to);

// What the game's blocking calls turn into.
DWORD sleep(DWORD ms, BOOL alertable, bool skip_real_sleep);
DWORD wait(DWORD count, const HANDLE* handles, BOOL all, DWORD ms, BOOL alertable);
void enter(CRITICAL_SECTION* section);
void left(CRITICAL_SECTION* section);   // after the section was left
void yield();   // main thread: lets every other thread run until none can go on

// A new thread: `spawn` on the creating thread before it exists, `created` after with its id,
// or 0 if it could not be made, then `born` first thing on the new thread and `died` last.
void* spawn(bool suspended);
void created(void* thread, DWORD id);
void born(void* thread);
void died();
void resumed(HANDLE thread);

void trace(bool on);   // logs every clock read and every wait that ends

struct Counts {
    unsigned switches, advances, outside, locks;
};
Counts take_counts();   // since the last call; call once a frame

}  // namespace spode::sched
