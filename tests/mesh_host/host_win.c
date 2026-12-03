/* SPDX-License-Identifier: GPL-3.0-only */
/* The Mesh host test on Windows, for a trap's whereabouts: its function and line from the PDB (DbgHelp). Opt-in:
 * MESH_CFLAGS="-g -O0 -DHOST_DBGHELP tests/mesh_host/host_win.c -ldbghelp" sh tests/mesh_ui_build.sh OUT
 * (its own file: windows.h and the firmware's names do not mix) */
#include <windows.h>
#include <dbghelp.h>
#include <stdio.h>
#include <string.h>
static LONG WINAPI host_veh(EXCEPTION_POINTERS *e)
{
    DWORD c = e->ExceptionRecord->ExceptionCode;
    HANDLE ph = GetCurrentProcess();
    DWORD64 addr = (DWORD64)(uintptr_t)e->ExceptionRecord->ExceptionAddress, d64 = 0;
    DWORD d = 0;
    char buf[sizeof(SYMBOL_INFO) + 256];
    SYMBOL_INFO *si = (SYMBOL_INFO *)buf;
    IMAGEHLP_LINE64 ln;
    if (c != EXCEPTION_ILLEGAL_INSTRUCTION && c != EXCEPTION_ACCESS_VIOLATION && c != EXCEPTION_INT_DIVIDE_BY_ZERO)
        return EXCEPTION_CONTINUE_SEARCH;
    fprintf(stderr, "mesh: trap %08lx at image+0x%llx\n", (unsigned long)c,
            (unsigned long long)(addr - (DWORD64)(uintptr_t)GetModuleHandleA(NULL)));
    SymSetOptions(SYMOPT_LOAD_LINES);
    if (!SymInitialize(ph, NULL, TRUE))
        fprintf(stderr, "mesh: SymInitialize %lu\n", (unsigned long)GetLastError());
    memset(buf, 0, sizeof buf);
    si->SizeOfStruct = sizeof(SYMBOL_INFO);
    si->MaxNameLen = 255;
    if (SymFromAddr(ph, addr, &d64, si))
        fprintf(stderr, "mesh: trap in %s\n", si->Name);
    else
        fprintf(stderr, "mesh: SymFromAddr %lu\n", (unsigned long)GetLastError());
    memset(&ln, 0, sizeof ln);
    ln.SizeOfStruct = sizeof ln;
    if (SymGetLineFromAddr64(ph, addr, &d, &ln))
        fprintf(stderr, "mesh: at %s:%lu\n", ln.FileName, (unsigned long)ln.LineNumber);
    return EXCEPTION_CONTINUE_SEARCH;
}
void host_win_init(void) { AddVectoredExceptionHandler(1, host_veh); }
