#pragma once
#include "Pe.hpp"

namespace conceal {

    inline bool ScrubHeaders(void* h, uint64_t base)
    {
        std::vector<uint8_t> zeros(SCRUB_BYTES, 0);
        if (nt::WriteVm(h, (void*)base, zeros.data(), zeros.size()) < 0) return false;
        void* a = (void*)base; size_t s = SCRUB_BYTES; uint32_t old = 0;
        return nt::ProtectVm(h, &a, &s, PAGE_READONLY, &old) >= 0;
    }

    inline void FixupProtections(void* h, uint64_t base, uint8_t* raw)
    {
        auto dos = (IMAGE_DOS_HEADER*)raw;
        auto nth = (IMAGE_NT_HEADERS64*)(raw + dos->e_lfanew);
        auto sec = IMAGE_FIRST_SECTION(nth);

        for (WORD i = 0; i < nth->FileHeader.NumberOfSections; i++) {
            uint32_t ch = sec[i].Characteristics;
            uint32_t prot = PAGE_READONLY;
            if (ch & IMAGE_SCN_MEM_EXECUTE)
                prot = (ch & IMAGE_SCN_MEM_WRITE) ? PAGE_EXECUTE_READWRITE : PAGE_EXECUTE_READ;
            else if (ch & IMAGE_SCN_MEM_WRITE)
                prot = PAGE_READWRITE;

            if (!sec[i].VirtualAddress || !sec[i].Misc.VirtualSize) continue;
            void* a = (void*)(base + sec[i].VirtualAddress);
            size_t s = sec[i].Misc.VirtualSize;
            uint32_t old = 0;
            nt::ProtectVm(h, &a, &s, prot, &old);
        }
    }

    inline bool UnlinkOne(void* h, uint64_t entry, uint32_t linkOff)
    {
        uint64_t self = entry + linkOff, flink = 0, blink = 0;
        if (nt::ReadVm(h, (void*)self, &flink, 8) < 0) return false;
        if (nt::ReadVm(h, (void*)(self + 8), &blink, 8) < 0) return false;
        if (!flink || !blink) return false;
        if (nt::WriteVm(h, (void*)blink, &flink, 8) < 0) return false;
        if (nt::WriteVm(h, (void*)(flink + 8), &blink, 8) < 0) return false;
        if (nt::WriteVm(h, (void*)self, &self, 8) < 0) return false;
        if (nt::WriteVm(h, (void*)(self + 8), &self, 8) < 0) return false;
        return true;
    }

    inline int Unlink(void* h, uint64_t dllBase)
    {
        uint64_t entry = pe::RemoteOwnEntry(h, dllBase);
        if (!entry) return 0;
        int n = 0;
        if (UnlinkOne(h, entry, ldr_entry::InLoadOrderLinks)) n++;
        if (UnlinkOne(h, entry, ldr_entry::InMemOrderLinks)) n++;
        if (UnlinkOne(h, entry, ldr_entry::InInitOrderLinks)) n++;
        if (UnlinkOne(h, entry, ldr_entry::HashLinks)) n++;
        uint16_t zero = 0;
        nt::WriteVm(h, (void*)(entry + ldr_entry::LoadCount), &zero, 2);
        return n;
    }

} // namespace conceal