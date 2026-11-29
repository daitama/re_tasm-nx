#!/usr/bin/env python3
"""tasm-nx (2026-11-29): symbolises a thread-stack dump of the PC build (nfsmw_perfil_pc_pilas_s = N ->
app/out/pc/logs/pilas_N.txt, from src/profiler/nfsmw_perfil_pc.cpp) through DbgHelp and the build's PDBs.

The dump: `#modulo;index;name;base;size;path` lines, then per thread `#hilo;tid;name;...` and frames
`tid;depth;module index;offset` (hex). Prints each thread with function + source line per frame.

  python -I tools/pilas_symbolize.py app/out/pc/logs/pilas_1.txt [--thread NAME_SUBSTRING] [--skip-idle]
"""
import argparse
import ctypes
import ctypes.wintypes as wt
import os

dbghelp = ctypes.WinDLL('dbghelp.dll')

SYMOPT_UNDNAME, SYMOPT_DEFERRED_LOADS, SYMOPT_LOAD_LINES = 0x2, 0x4, 0x10
MAX_NAME = 512


class SYMBOL_INFOW(ctypes.Structure):
    _fields_ = [('SizeOfStruct', wt.ULONG), ('TypeIndex', wt.ULONG), ('Reserved', ctypes.c_uint64 * 2),
                ('Index', wt.ULONG), ('Size', wt.ULONG), ('ModBase', ctypes.c_uint64), ('Flags', wt.ULONG),
                ('Value', ctypes.c_uint64), ('Address', ctypes.c_uint64), ('Register', wt.ULONG),
                ('Scope', wt.ULONG), ('Tag', wt.ULONG), ('NameLen', wt.ULONG), ('MaxNameLen', wt.ULONG),
                ('Name', wt.WCHAR * MAX_NAME)]


class IMAGEHLP_LINEW64(ctypes.Structure):
    _fields_ = [('SizeOfStruct', wt.DWORD), ('Key', ctypes.c_void_p), ('LineNumber', wt.DWORD),
                ('FileName', wt.LPWSTR), ('Address', ctypes.c_uint64)]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('dump')
    ap.add_argument('--thread', default='')
    ap.add_argument('--skip-idle', action='store_true', help='leave out threads whose top frames are only waits')
    a = ap.parse_args()
    mods, threads, order = {}, {}, []
    for line in open(a.dump, encoding='utf-8', errors='replace'):
        p = line.rstrip('\n').split(';')
        if p[0] == '#modulo':
            mods[int(p[1])] = (p[2], int(p[3], 16), int(p[4], 16), p[5])
        elif p[0] == '#hilo':
            threads[p[1]] = (p[2], [])
            order.append(p[1])
        elif not p[0].startswith('#') and len(p) >= 4 and p[0] in threads:
            threads[p[0]][1].append((int(p[2]), int(p[3], 16)))
    proc = ctypes.c_void_p(0x7A5E)  # a key only (no process is invaded): a pseudo-handle overflows the ctypes types
    dbghelp.SymInitializeW.argtypes = [ctypes.c_void_p, wt.LPCWSTR, wt.BOOL]
    dbghelp.SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES)
    search = ';'.join(sorted({os.path.dirname(m[3]) for m in mods.values()}))
    if not dbghelp.SymInitializeW(proc, search, False):
        raise SystemExit('SymInitializeW failed')
    dbghelp.SymLoadModuleExW.restype = ctypes.c_uint64
    dbghelp.SymLoadModuleExW.argtypes = [ctypes.c_void_p, ctypes.c_void_p, wt.LPCWSTR, wt.LPCWSTR, ctypes.c_uint64, wt.DWORD,
                                         ctypes.c_void_p, wt.DWORD]
    for name, base, size, path in mods.values():
        dbghelp.SymLoadModuleExW(proc, None, path, None, base, size, None, 0)
    dbghelp.SymFromAddrW.argtypes = [ctypes.c_void_p, ctypes.c_uint64, ctypes.POINTER(ctypes.c_uint64),
                                     ctypes.POINTER(SYMBOL_INFOW)]
    dbghelp.SymGetLineFromAddrW64.argtypes = [ctypes.c_void_p, ctypes.c_uint64, ctypes.POINTER(wt.DWORD),
                                              ctypes.POINTER(IMAGEHLP_LINEW64)]

    def sym(mi, off):
        name, base = mods[mi][0], mods[mi][1]
        addr = base + off
        si = SYMBOL_INFOW()
        si.SizeOfStruct = 88  # sizeof(SYMBOL_INFOW) with its one-character Name
        si.MaxNameLen = MAX_NAME
        disp = ctypes.c_uint64(0)
        s = f'{name}+{off:X}'
        if dbghelp.SymFromAddrW(proc, addr, ctypes.byref(disp), ctypes.byref(si)):
            s = f'{name}!{si.Name}+{disp.value:X}'
        ln = IMAGEHLP_LINEW64()
        ln.SizeOfStruct = ctypes.sizeof(IMAGEHLP_LINEW64)
        d2 = wt.DWORD(0)
        if dbghelp.SymGetLineFromAddrW64(proc, addr, ctypes.byref(d2), ctypes.byref(ln)) and ln.FileName:
            s += f'  ({os.path.basename(ln.FileName)}:{ln.LineNumber})'
        return s

    idle = ('NtWaitFor', 'NtDelayExecution', 'NtRemoveIoCompletion', 'ZwWaitFor', 'NtWaitForAlertByThreadId',
            'NtUserMsgWaitForMultipleObjectsEx', 'SleepConditionVariable', 'WaitForSingleObject')
    for tid in order:
        tname, frames = threads[tid]
        if a.thread and a.thread.lower() not in tname.lower():
            continue
        lines = [sym(mi, off) for mi, off in frames]
        if a.skip_idle and lines and any(w in lines[0] for w in idle) and not any('renut.exe!' in l for l in lines[:3]):
            if not any(k in tname for k in ('render', 'Main XThread')):
                continue
        print(f'== thread {tid} {tname}')
        for i, l in enumerate(lines):
            print(f'  {i:2} {l}')


if __name__ == '__main__':
    main()
