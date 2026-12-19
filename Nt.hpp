#pragma once
#include <windows.h>
#include <cstdint>
#include "NtOffsets.hpp"

namespace nt {

    using fn = int64_t(*)(void*, ...);

    inline fn       g_stub[512]{};
    inline uint8_t* g_page = nullptr;

    inline uint8_t* ImageBase() { return (uint8_t*)GetModuleHandleA("ntdll.dll"); }

    inline uint32_t Ssn(const char* name)
    {
        uint8_t* b = ImageBase(); if (!b) return 0;
        auto dos = (IMAGE_DOS_HEADER*)b;
        if (dos->e_magic != IMAGE_DOS_SIGNATURE) return 0;
        auto nth = (IMAGE_NT_HEADERS64*)(b + dos->e_lfanew);
        auto dir = nth->OptionalHeader.DataDirectory[0];
        auto exp = (IMAGE_EXPORT_DIRECTORY*)(b + dir.VirtualAddress);
        if (!exp) return 0;

        auto names = (uint32_t*)(b + exp->AddressOfNames);
        auto ords = (uint16_t*)(b + exp->AddressOfNameOrdinals);
        auto funcs = (uint32_t*)(b + exp->AddressOfFunctions);

        for (DWORD i = 0; i < exp->NumberOfNames; i++) {
            if (strcmp((const char*)(b + names[i]), name)) continue;
            uint32_t rva = funcs[ords[i]];
            if (rva >= dir.VirtualAddress && rva < dir.VirtualAddress + dir.Size) continue;
            uint8_t* f = b + rva;
            if (f[0] == 0x4C && f[1] == 0x8B && f[2] == 0xD1 && f[3] == 0xB8)
                return *(uint32_t*)(f + 4);
        }
        return 0;
    }

    inline fn Get(const char* name, uint32_t slot)
    {
        if (g_stub[slot]) return g_stub[slot];
        uint32_t s = Ssn(name); if (!s) return nullptr;
        if (!g_page)
            g_page = (uint8_t*)VirtualAlloc(nullptr, 0x4000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
        if (!g_page) return nullptr;

        uint8_t* st = g_page + (slot * 16);
        st[0] = 0x4C; st[1] = 0x8B; st[2] = 0xD1;   // mov r10, rcx
        st[3] = 0xB8; *(uint32_t*)(st + 4) = s;      // mov eax, ssn
        st[8] = 0x0F; st[9] = 0x05;                  // syscall
        st[10] = 0xC3;                               // ret
        g_stub[slot] = (fn)st;
        return g_stub[slot];
    }

    enum : uint32_t {
        OPEN_PROCESS = 1, ALLOC_VM, WRITE_VM, READ_VM, PROTECT_VM,
        CREATE_SECTION, MAP_VIEW, UNMAP_VIEW, CLOSE, QUERY_VM,
        QIP, QSI, SET_INFO_THREAD, SUSPEND_THREAD, GET_CTX, SET_CTX, CREATE_THREAD_EX
    };

    inline int64_t OpenProcess(void** h, uint32_t access, void* oa, void* cid)
    {
        return Get("NtOpenProcess", OPEN_PROCESS)(h, access, oa, cid);
    }

    inline int64_t AllocVm(void* h, void** base, size_t* size, uint32_t type, uint32_t prot)
    {
        return Get("NtAllocateVirtualMemory", ALLOC_VM)(h, base, 0, size, type, prot);
    }

    inline int64_t WriteVm(void* h, void* addr, const void* buf, size_t size)
    {
        return Get("NtWriteVirtualMemory", WRITE_VM)(h, addr, (void*)buf, size, nullptr);
    }

    inline int64_t ReadVm(void* h, void* addr, void* buf, size_t size)
    {
        return Get("NtReadVirtualMemory", READ_VM)(h, addr, buf, size, nullptr);
    }

    inline int64_t ProtectVm(void* h, void** addr, size_t* size, uint32_t prot, uint32_t* old)
    {
        return Get("NtProtectVirtualMemory", PROTECT_VM)(h, addr, size, prot, old);
    }

    inline int64_t CreateSection(void** sec, uint32_t access, void* oa, int64_t* maxsize, uint32_t attrs, void* hfile)
    {
        return Get("NtCreateSection", CREATE_SECTION)(sec, access, oa, maxsize, attrs, hfile);
    }

    inline int64_t MapView(void** sec, void* h, void** base, size_t zero, uint64_t* offset, size_t* viewsize, uint32_t type, uint32_t prot)
    {
        return Get("NtMapViewOfSection", MAP_VIEW)(sec, h, base, 0, 0, offset, viewsize, type, prot);
    }

    inline int64_t UnmapView(void* h, void* base)
    {
        return Get("NtUnmapViewOfSection", UNMAP_VIEW)(h, base);
    }

    inline int64_t Close(void* h)
    {
        return Get("NtClose", CLOSE)(h);
    }

    inline int64_t QueryVm(void* h, void* addr, uint32_t cls, void* info, size_t size, size_t* ret)
    {
        return Get("NtQueryVirtualMemory", QUERY_VM)(h, addr, cls, info, size, ret);
    }

    inline int64_t Qip(void* h, uint32_t cls, void* info, size_t size, size_t* ret)
    {
        return Get("NtQueryInformationProcess", QIP)(h, cls, info, size, ret);
    }

    inline int64_t Qsi(uint32_t cls, void* info, size_t size, size_t* ret)
    {
        return Get("NtQuerySystemInformation", QSI)((void*)(uintptr_t)cls, info, size, ret);
    }

    inline int64_t SetInfoThread(void* h, uint32_t cls, void* info, size_t size)
    {
        return Get("NtSetInformationThread", SET_INFO_THREAD)(h, cls, info, size);
    }

    inline int64_t SuspendThread(void* h, uint32_t* prev)
    {
        return Get("NtSuspendThread", SUSPEND_THREAD)(h, prev);
    }

    inline int64_t GetCtx(void* h, void* ctx)
    {
        return Get("NtGetContextThread", GET_CTX)(h, ctx);
    }

    inline int64_t SetCtx(void* h, void* ctx)
    {
        return Get("NtSetContextThread", SET_CTX)(h, ctx);
    }

    inline int64_t CreateThreadEx(void** h, uint32_t access, void* oa, void* proc,
        void* arg, uint32_t flags, size_t zero, size_t stack, size_t maxstack, void* attr)
    {
        return Get("NtCreateThreadEx", CREATE_THREAD_EX)(h, access, oa, proc, arg, flags, zero, stack, maxstack, attr);
    }

} // namespace nt