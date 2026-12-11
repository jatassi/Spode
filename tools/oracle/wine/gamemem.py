#!/usr/bin/env python3
"""Reads and writes the running game's memory under Wine through /proc/<pid>/mem.

A Wine process is a Linux process, so nothing is injected into the game. The game's addresses,
structure offsets and mode ids come from a private file named by the ADDRS environment variable;
none is kept in this repository. Static addresses in that file are for the preferred image base
and are rebased to where the executable is mapped. Needs root or kernel.yama.ptrace_scope=0.

usage: gamemem.py info | cap <ms> | step <ms> | clock <seconds>
                  | wait-mode <mode key or id> <timeout s> | watch <seconds>

  cap    writes the frame limit; 0 lifts it
  step   writes the fixed time step; 0 goes back to wall-clock steps
  clock  samples the app's two time accumulators and prints how fast they advance
"""
import os, struct, sys, time

def find_game():
    """The game's process id and image base. GAMEPID picks one when several copies run."""
    pids = [os.environ["GAMEPID"]] if os.environ.get("GAMEPID") else filter(str.isdigit, os.listdir("/proc"))
    for pid in pids:
        try:
            with open(f"/proc/{pid}/maps") as f:
                starts = [int(l.split("-")[0], 16) for l in f if l.rstrip().endswith("SporeApp.exe")]
        except OSError:
            continue
        if starts:
            return int(pid), min(starts)
    raise SystemExit("no SporeApp.exe process")

def load(path):
    out = {}
    with open(path) as f:
        for line in f:
            line = line.split("#")[0].strip()
            if "=" in line:
                key, value = line.split("=", 1)
                out[key.strip()] = int(value.strip(), 0)
    return out

class Game:
    def __init__(self, a, write=False):
        self.a = a
        self.pid, self.base = find_game()
        self.mem = open(f"/proc/{self.pid}/mem", "r+b" if write else "rb", buffering=0)

    def static(self, key):
        return self.a[key] - self.a["PREFERRED_BASE"] + self.base

    def u32(self, addr):
        self.mem.seek(addr)
        return struct.unpack("<I", self.mem.read(4))[0]

    def f32(self, addr):
        self.mem.seek(addr)
        return struct.unpack("<f", self.mem.read(4))[0]

    def singleton(self, key):
        """The object one of the game's static getters returns, or 0 while there is none."""
        self.mem.seek(self.static(key))
        code = self.mem.read(5)
        if code[0] != self.a.get("GETTER_OPCODE", self.a["GAMEMODE_GET_OPCODE"]):
            return 0
        return self.u32(struct.unpack("<I", code[1:5])[0])   # the loader already relocated it

    def app(self, key):
        app = self.singleton("APPSYSTEM_GET")
        if not app:
            raise SystemExit("the app system is not ready")
        return app + self.a[key]

    def clock(self, seconds):
        """Advance of the real-time and game-time accumulators per wall second."""
        wrap = self.f32(self.static("APPSYSTEM_TIME_WRAP"))
        keys = ("APPSYSTEM_REAL_TIME", "APPSYSTEM_GAME_TIME")
        last = [self.f32(self.app(k)) for k in keys]
        total, start = [0.0, 0.0], time.monotonic()
        while time.monotonic() - start < seconds:
            time.sleep(0.05)
            now = [self.f32(self.app(k)) for k in keys]
            for i in range(2):
                total[i] += now[i] - last[i] + (wrap if now[i] < last[i] else 0.0)
            last = now
        wall = time.monotonic() - start
        return total[0] / wall, total[1] / wall

    def mode(self):
        """Active game mode id, or 0 while the mode manager is not ready."""
        a = self.a
        try:
            manager = self.singleton("GAMEMODE_GET")
            if not manager:
                return 0
            begin = self.u32(manager + a["GAMEMODE_ENTRIES"])
            end = self.u32(manager + a["GAMEMODE_ENTRIES"] + 4)
            index = self.u32(manager + a["GAMEMODE_ACTIVE"])
            entry = begin + index * a["GAMEMODE_ENTRY_SIZE"]
            if index >= 0x80000000 or entry >= end:
                return 0
            return self.u32(entry + a["GAMEMODE_ENTRY_ID"])
        except (OSError, struct.error, IndexError):   # unreadable, or the game is exiting
            return 0

    def cap_address(self):
        values = self.u32(self.u32(self.static("APP_PROPERTIES_PTR")) + self.a["FAST_VALUES"])
        return values + 4 * self.a["FRAME_LIMIT_INDEX"]

    def cap(self):
        return self.u32(self.cap_address())

    def set_cap(self, ms):
        self.mem.seek(self.cap_address())
        self.mem.write(struct.pack("<I", ms))

def main():
    need = {"info": 2, "cap": 3, "step": 3, "clock": 3, "wait-mode": 4, "watch": 3}
    if len(sys.argv) < 2 or len(sys.argv) < need.get(sys.argv[1], 2) or "ADDRS" not in os.environ:
        raise SystemExit(__doc__)
    a = load(os.environ["ADDRS"])
    cmd = sys.argv[1]
    g = Game(a, write=cmd in ("cap", "step"))
    if cmd == "info":
        print(f"pid {g.pid} base {g.base:#x} mode {g.mode():#010x} frame limit {g.cap()} ms")
    elif cmd == "cap":
        g.set_cap(int(sys.argv[2]))
        print(f"frame limit {g.cap()} ms")
        if g.cap() != int(sys.argv[2]):
            raise SystemExit("the frame limit did not take the new value")
    elif cmd == "step":
        g.mem.seek(g.app("APPSYSTEM_FIXED_STEP"))
        g.mem.write(struct.pack("<I", int(sys.argv[2])))
        step = g.u32(g.app("APPSYSTEM_FIXED_STEP"))
        print(f"fixed step {step} ms")
        if step != int(sys.argv[2]):
            raise SystemExit("the fixed step did not take the new value")
    elif cmd == "clock":
        step = g.u32(g.app("APPSYSTEM_FIXED_STEP"))
        real, game = g.clock(float(sys.argv[2]))
        line = (f"fixed step {step} ms, time scale {g.f32(g.app('APPSYSTEM_TIME_SCALE')):g}, "
                f"pause count {g.u32(g.app('APPSYSTEM_PAUSE'))}: app time {real:.2f} s "
                f"and game time {game:.2f} s per wall second")
        if step:
            line += f", {real * 1000 / step:.1f} ticks per second"
        print(line)
    elif cmd == "wait-mode":
        try:
            want = a[sys.argv[2]] if sys.argv[2] in a else int(sys.argv[2], 0)
        except ValueError:
            raise SystemExit(f"{sys.argv[2]} is neither a key in the address file nor a number")
        deadline = time.time() + float(sys.argv[3])
        while time.time() < deadline:
            if g.mode() == want:
                return
            time.sleep(0.02)
        raise SystemExit(f"mode {want:#010x} not reached")
    elif cmd == "watch":
        last, end = None, time.time() + float(sys.argv[2])
        while time.time() < end:
            m = g.mode()
            if m != last:
                print(f"{time.time():.2f} mode {m:#010x} frame limit {g.cap()} ms", flush=True)
                last = m
            time.sleep(0.02)
    else:
        raise SystemExit(__doc__)

if __name__ == "__main__":
    main()
