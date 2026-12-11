#!/usr/bin/env python3
"""Reads and writes the running game's memory under Wine through /proc/<pid>/mem.

A Wine process is a Linux process, so nothing is injected into the game. The game's addresses,
structure offsets and mode ids come from a private file named by the ADDRS environment variable;
none is kept in this repository. Static addresses in that file are for the preferred image base
and are rebased to where the executable is mapped. Needs root or kernel.yama.ptrace_scope=0.

usage: gamemem.py info | cap <ms> | wait-mode <mode key or id> <timeout s> | watch <seconds>
"""
import os, struct, sys, time

def find_game():
    for pid in filter(str.isdigit, os.listdir("/proc")):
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

    def mode(self):
        """Active game mode id, or 0 while the mode manager is not ready."""
        a = self.a
        try:
            self.mem.seek(self.static("GAMEMODE_GET"))
            code = self.mem.read(5)
            if code[0] != a["GAMEMODE_GET_OPCODE"]:
                return 0
            manager = self.u32(struct.unpack("<I", code[1:5])[0])   # the loader already relocated it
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
    if len(sys.argv) < 2 or "ADDRS" not in os.environ:
        raise SystemExit(__doc__)
    a = load(os.environ["ADDRS"])
    cmd = sys.argv[1]
    g = Game(a, write=cmd == "cap")
    if cmd == "info":
        print(f"pid {g.pid} base {g.base:#x} mode {g.mode():#010x} frame limit {g.cap()} ms")
    elif cmd == "cap":
        g.set_cap(int(sys.argv[2]))
        print(f"frame limit {g.cap()} ms")
        if g.cap() != int(sys.argv[2]):
            raise SystemExit("the frame limit did not take the new value")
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
