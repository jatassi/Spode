#!/usr/bin/env python3
"""Reads a running 32-bit game's loaded modules, threads and floating-point state on Windows.

    probe.py <process name or id> [--out <file.json>]

Run it with 64-bit Python on the PC while the game is up. It only reads: each thread is suspended
for the instant its registers are copied and then resumed. For every thread it reports the module
that holds its start address, its name if it has one, its processor time, and the x87 control word
and MXCSR. Precision control in the x87 word is what Direct3D 9 lowers to 24 bits when a device
is created without D3DCREATE_FPU_PRESERVE.

The JSON holds addresses inside the game, so it stays out of this repository.
"""
import argparse, ctypes, json, subprocess, sys
from ctypes import wintypes as w

k32 = ctypes.WinDLL("kernel32", use_last_error=True)
psapi = ctypes.WinDLL("psapi", use_last_error=True)
ntdll = ctypes.WinDLL("ntdll")
k32.OpenProcess.restype = k32.OpenThread.restype = k32.CreateToolhelp32Snapshot.restype = w.HANDLE
k32.OpenProcess.argtypes = k32.OpenThread.argtypes = [w.DWORD, w.BOOL, w.DWORD]
for f in (k32.CloseHandle, k32.Wow64SuspendThread, k32.ResumeThread):
    f.argtypes = [w.HANDLE]
k32.Wow64SuspendThread.restype = w.DWORD        # so a failure compares equal to 0xFFFFFFFF
k32.IsWow64Process.argtypes = [w.HANDLE, ctypes.POINTER(w.BOOL)]
ntdll.NtQueryInformationThread.argtypes = [w.HANDLE, ctypes.c_int, ctypes.c_void_p, w.ULONG, ctypes.c_void_p]

PRECISION = {0: "24-bit", 1: "reserved", 2: "53-bit", 3: "64-bit"}
ROUNDING = {0: "nearest", 1: "down", 2: "up", 3: "toward zero"}


class THREADENTRY32(ctypes.Structure):
    _fields_ = [("dwSize", w.DWORD), ("cntUsage", w.DWORD), ("th32ThreadID", w.DWORD),
                ("th32OwnerProcessID", w.DWORD), ("tpBasePri", w.LONG), ("tpDeltaPri", w.LONG),
                ("dwFlags", w.DWORD)]


class MODULEINFO(ctypes.Structure):
    _fields_ = [("lpBaseOfDll", ctypes.c_void_p), ("SizeOfImage", w.DWORD), ("EntryPoint", ctypes.c_void_p)]


class WOW64_CONTEXT(ctypes.Structure):
    _fields_ = [("ContextFlags", w.DWORD), ("Dr", w.DWORD * 6),
                ("ControlWord", w.DWORD), ("StatusWord", w.DWORD), ("TagWord", w.DWORD),
                ("FloatRest", w.DWORD * 4), ("RegisterArea", ctypes.c_ubyte * 80), ("Cr0NpxState", w.DWORD),
                ("Integer", w.DWORD * 16), ("ExtendedRegisters", ctypes.c_ubyte * 512)]


def find_pid(target):
    if target.isdigit():
        return int(target)
    out = subprocess.run(["tasklist", "/fo", "csv", "/nh", "/fi", f"imagename eq {target}"],
                         capture_output=True, text=True).stdout
    pids = [int(line.split('","')[1]) for line in out.splitlines() if line.startswith('"')]
    if len(pids) != 1:
        raise SystemExit(f"expected one process named {target}, found {len(pids)}")
    return pids[0]


def modules(process):
    handles = (w.HMODULE * 1024)()
    needed = w.DWORD()
    psapi.EnumProcessModulesEx.argtypes = [w.HANDLE, ctypes.c_void_p, w.DWORD, ctypes.POINTER(w.DWORD), w.DWORD]
    psapi.GetModuleFileNameExW.argtypes = [w.HANDLE, w.HMODULE, w.LPWSTR, w.DWORD]
    psapi.GetModuleInformation.argtypes = [w.HANDLE, w.HMODULE, ctypes.POINTER(MODULEINFO), w.DWORD]
    if not psapi.EnumProcessModulesEx(process, handles, ctypes.sizeof(handles), ctypes.byref(needed), 3):
        raise ctypes.WinError(ctypes.get_last_error())
    found = []
    for i in range(needed.value // ctypes.sizeof(w.HMODULE)):
        name = ctypes.create_unicode_buffer(520)
        info = MODULEINFO()
        psapi.GetModuleFileNameExW(process, handles[i], name, 520)
        psapi.GetModuleInformation(process, handles[i], ctypes.byref(info), ctypes.sizeof(info))
        found.append({"path": name.value, "base": info.lpBaseOfDll or 0, "size": info.SizeOfImage})
    return found


def threads(pid, mods):
    def where(address):
        for m in mods:
            if m["base"] <= address < m["base"] + m["size"] and m["base"] < 2 ** 32:
                return m["path"].rsplit("\\", 1)[-1], address - m["base"]
        return None, None

    snapshot = k32.CreateToolhelp32Snapshot(4, 0)
    entry = THREADENTRY32(dwSize=ctypes.sizeof(THREADENTRY32))
    k32.Thread32First.argtypes = k32.Thread32Next.argtypes = [w.HANDLE, ctypes.POINTER(THREADENTRY32)]
    k32.GetThreadDescription.argtypes = [w.HANDLE, ctypes.POINTER(ctypes.c_wchar_p)]
    k32.GetThreadTimes.argtypes = [w.HANDLE] + [ctypes.POINTER(w.FILETIME)] * 4
    k32.Wow64GetThreadContext.argtypes = [w.HANDLE, ctypes.POINTER(WOW64_CONTEXT)]
    found = []
    more = k32.Thread32First(snapshot, ctypes.byref(entry))
    while more:
        if entry.th32OwnerProcessID == pid:
            t = {"id": entry.th32ThreadID, "base_priority": entry.tpBasePri}
            handle = k32.OpenThread(0x0040 | 0x0008 | 0x0002, False, entry.th32ThreadID)
            if handle:
                start = ctypes.c_void_p()
                if ntdll.NtQueryInformationThread(handle, 9, ctypes.byref(start), ctypes.sizeof(start), None) == 0:
                    t["start"] = start.value or 0
                    t["start_module"], t["start_offset"] = where(t["start"])
                name = ctypes.c_wchar_p()
                if k32.GetThreadDescription(handle, ctypes.byref(name)) >= 0 and name.value:
                    t["name"] = name.value
                times = [w.FILETIME() for _ in range(4)]
                if k32.GetThreadTimes(handle, *[ctypes.byref(x) for x in times]):
                    t["cpu_seconds"] = sum((x.dwHighDateTime << 32 | x.dwLowDateTime) for x in times[2:]) / 1e7
                context = WOW64_CONTEXT(ContextFlags=0x10000 | 0x1 | 0x8 | 0x20)   # control, x87, SSE
                if k32.Wow64SuspendThread(handle) != 0xFFFFFFFF:
                    ok = k32.Wow64GetThreadContext(handle, ctypes.byref(context))
                    k32.ResumeThread(handle)
                    if ok:
                        cw = context.ControlWord & 0xFFFF
                        ext = bytes(context.ExtendedRegisters)
                        t["x87_control_word"] = cw
                        t["x87_precision"] = PRECISION[cw >> 8 & 3]
                        t["x87_rounding"] = ROUNDING[cw >> 10 & 3]
                        t["mxcsr"] = int.from_bytes(ext[24:28], "little")
                        t["eip_module"] = where(context.Integer[11])[0]
                k32.CloseHandle(handle)
            found.append(t)
        more = k32.Thread32Next(snapshot, ctypes.byref(entry))
    k32.CloseHandle(snapshot)
    return found


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("process")
    parser.add_argument("--out")
    args = parser.parse_args()
    pid = find_pid(args.process)
    process = k32.OpenProcess(0x0400 | 0x0010, False, pid)
    if not process:
        raise ctypes.WinError(ctypes.get_last_error())
    is_32_bit = w.BOOL()
    k32.IsWow64Process(process, ctypes.byref(is_32_bit))
    if not is_32_bit.value:
        raise SystemExit("the process is not 32-bit; its floating-point state cannot be read this way")
    mods = modules(process)
    result = {"pid": pid, "modules": mods, "threads": threads(pid, mods)}
    k32.CloseHandle(process)
    if args.out:
        with open(args.out, "w", encoding="utf-8") as f:
            json.dump(result, f, indent=1)
    print(f"modules={len(mods)} threads={len(result['threads'])}")
    for t in sorted(result["threads"], key=lambda t: -t.get("cpu_seconds", 0)):
        print(f"thread {t['id']:6} start={t.get('start_module')} cpu={t.get('cpu_seconds', 0):8.2f}s"
              f" x87={t.get('x87_control_word', 0):#06x} {t.get('x87_precision')} {t.get('x87_rounding')}"
              f" mxcsr={t.get('mxcsr', 0):#06x} at={t.get('eip_module')} {t.get('name', '')}")


if __name__ == "__main__":
    sys.exit(main())
