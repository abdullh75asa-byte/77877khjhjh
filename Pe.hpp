#pragma once
#include <windows.h>
#include <cstdint>
#include <vector>
#include "Nt.hpp"

namespace pe {

    inline uint64_t RemotePeb(void* h)
    {
        uint8_t buf[0x30]{};
        size_t got = 0;
        if (nt::Qip(h, 0, buf, sizeof(buf), &got) < 0) return 0;
        return *(uint64_t*)(buf + pbi::PebBaseAddress);
    }

    inline uint64_t RemoteLdr(void* h)
    {
        uint64_t pebAddr = RemotePeb(h);
        if (!pebAddr) return 0;
        uint64_t l = 0;
        if (nt::ReadVm(h, (void*)(pebAddr + peb::Ldr), &l, sizeof(l)) < 0) return 0;
        return l;
    }

    inline uint64_t RemoteModule(void* h, const wchar_t* name)
    {
        uint64_t ldrAddr = RemoteLdr(h);
        if (!ldrAddr) return 0;
        uint64_t head = ldrAddr + ldr::InLoadOrder, cur = 0;
        if (nt::ReadVm(h, (void*)head, &cur, 8) < 0) return 0;

        for (int i = 0; i < 512 && cur && cur != head; i++) {
            uint64_t base = 0, bufAddr = 0;
            uint16_t len = 0;
            nt::ReadVm(h, (void*)(cur + ldr_entry::DllBase), &base, 8);
            nt::ReadVm(h, (void*)(cur + ldr_entry::BaseDllName + ustr::Length), &len, 2);
            nt::ReadVm(h, (void*)(cur + ldr_entry::BaseDllName + ustr::Buffer), &bufAddr, 8);

            if (base && len && len < 0x200 && bufAddr) {
                wchar_t buf[0x100]{};
                nt::ReadVm(h, (void*)bufAddr, buf, len);
                if (_wcsicmp(buf, name) == 0) return base;
            }
            if (nt::ReadVm(h, (void*)cur, &cur, 8) < 0) break;
        }
        return 0;
    }

    inline uint64_t RemoteOwnEntry(void* h, uint64_t dllBase)
    {
        uint64_t ldrAddr = RemoteLdr(h);
        if (!ldrAddr) return 0;
        uint64_t head = ldrAddr + ldr::InLoadOrder, cur = 0;
        if (nt::ReadVm(h, (void*)head, &cur, 8) < 0) return 0;

        for (int i = 0; i < 512 && cur && cur != head; i++) {
            uint64_t base = 0;
            if (nt::ReadVm(h, (void*)(cur + ldr_entry::DllBase), &base, 8) < 0) break;
            if (base == dllBase) return cur;
            if (nt::ReadVm(h, (void*)cur, &cur, 8) < 0) break;
        }
        return 0;
    }

    inline uint64_t RemoteExport(void* h, uint64_t modBase, const char* name)
    {
        uint8_t dosBuf[0x40]{};
        if (nt::ReadVm(h, (void*)modBase, dosBuf, 0x40) < 0) return 0;
        auto dos = (IMAGE_DOS_HEADER*)dosBuf;
        if (dos->e_magic != IMAGE_DOS_SIGNATURE) return 0;

        IMAGE_NT_HEADERS64 nth{};
        if (nt::ReadVm(h, (void*)(modBase + dos->e_lfanew), &nth, sizeof(nth)) < 0) return 0;
        if (nth.Signature != IMAGE_NT_SIGNATURE) return 0;

        auto dir = nth.OptionalHeader.DataDirectory[0];
        if (!dir.VirtualAddress || !dir.Size) return 0;

        IMAGE_EXPORT_DIRECTORY exp{};
        if (nt::ReadVm(h, (void*)(modBase + dir.VirtualAddress), &exp, sizeof(exp)) < 0) return 0;

        std::vector<uint32_t> names(exp.NumberOfNames), funcs(exp.NumberOfFunctions);
        std::vector<uint16_t> ords(exp.NumberOfNames);
        if (nt::ReadVm(h, (void*)(modBase + exp.AddressOfNames), names.data(), names.size() * 4) < 0) return 0;
        if (nt::ReadVm(h, (void*)(modBase + exp.AddressOfNameOrdinals), ords.data(), ords.size() * 2) < 0) return 0;
        if (nt::ReadVm(h, (void*)(modBase + exp.AddressOfFunctions), funcs.data(), funcs.size() * 4) < 0) return 0;

        for (uint32_t i = 0; i < exp.NumberOfNames; i++) {
            char nm[256]{};
            if (nt::ReadVm(h, (void*)(modBase + names[i]), nm, sizeof(nm) - 1) < 0) continue;
            if (strcmp(nm, name)) continue;
            uint32_t rva = funcs[ords[i]];
            if (rva >= dir.VirtualAddress && rva < dir.VirtualAddress + dir.Size) continue;
            return modBase + rva;
        }
        return 0;
    }

} // namespace pe