#pragma once
#include <windows.h>
#include <TlHelp32.h>
#include "NtOffsets.hpp"

namespace hijack {

    inline void BuildStub(uint8_t* s, uint64_t fn)
    {
        ZeroMemory(s, STUB_SIZE);
        s[0] = 0xFF; s[1] = 0x15; s[2] = 0; s[3] = 0; s[4] = 0; s[5] = 0;
        *(uint64_t*)(s + 6) = fn;
        s[18] = 0xC7; s[19] = 0x05;
        *(int32_t*)(s + 20) = -14;
        *(int32_t*)(s + 24) = 1;
        s[28] = 0xEB; s[29] = 0xFE;
    }

    struct target { DWORD tid = 0; HANDLE h = nullptr; CONTEXT ctx{}; };

    inline bool PickThread(DWORD pid, target& t)
    {
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        if (snap == INVALID_HANDLE_VALUE) return false;

        THREADENTRY32 te{}; te.dwSize = sizeof(te);
        DWORD candidates[HIJACK_MAX_TRIES]{};
        int n = 0;

        if (Thread32First(snap, &te)) {
            do {
                if (te.th32OwnerProcessID != pid) continue;
                if (n < HIJACK_MAX_TRIES) candidates[n++] = te.th32ThreadID;
            } while (Thread32Next(snap, &te));
        }
        CloseHandle(snap);

        for (int i = 1; i < n; i++) {
            HANDLE h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT |
                THREAD_SET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, candidates[i]);
            if (!h) continue;
            if (SuspendThread(h) == (DWORD)-1) { CloseHandle(h); continue; }
            t.h = h; t.tid = candidates[i];
            t.ctx.ContextFlags = CONTEXT_FULL;
            if (nt::GetCtx(h, &t.ctx) < 0) { ResumeThread(h); CloseHandle(h); t.h = nullptr; continue; }
            return true;
        }
        return false;
    }

    inline bool CallEntry(void* hp, DWORD pid, uint64_t entry, uint64_t base)
    {
        target t{};
        if (!PickThread(pid, t)) return false;

        void* stub = nullptr; size_t stubSize = STUB_SIZE;
        if (nt::AllocVm(hp, &stub, &stubSize, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE) < 0) {
            ResumeThread(t.h); CloseHandle(t.h); return false;
        }

        uint8_t code[STUB_SIZE]{};
        BuildStub(code, entry);
        nt::WriteVm(hp, stub, code, sizeof(code));

        CONTEXT c = t.ctx;
        c.Rip = (uint64_t)stub;
        c.Rcx = base; c.Rdx = 1; c.R8 = 0;

        if (nt::SetCtx(t.h, &c) < 0) {
            nt::UnmapView(hp, stub); ResumeThread(t.h); CloseHandle(t.h); return false;
        }
        ResumeThread(t.h);

        uint32_t flag = 0;
        for (int i = 0; i < 400; i++) {
            if (nt::ReadVm(hp, (uint8_t*)stub + 14, &flag, 4) >= 0 && flag) break;
            Sleep(10);
        }

        if (flag) { CONTEXT r = t.ctx; nt::SetCtx(t.h, &r); }
        ResumeThread(t.h);
        CloseHandle(t.h);
        nt::UnmapView(hp, stub);
        return flag != 0;
    }

} // namespace hijack