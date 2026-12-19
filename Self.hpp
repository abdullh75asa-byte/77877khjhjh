#pragma once
#include <windows.h>
#include "NtOffsets.hpp"

namespace self {

    inline void ClearBeingDebugged()
    {
        uint8_t* teb = (uint8_t*)__readgsqword(0x30);
        uint8_t* peb = *(uint8_t**)(teb + teb::Peb);
        if (peb) peb[peb::BeingDebugged] = 0;
    }

    inline void* OpenMinimal(DWORD pid)
    {
        // VM_READ | VM_WRITE | VM_OPERATION | QUERY_INFORMATION
        const uint32_t access = 0x0008 | 0x0020 | 0x0008 | 0x0400;
        struct { void* p; void* t; } cid{ (void*)(uintptr_t)pid, nullptr };
        uint8_t oa[48]{};
        *(uint16_t*)(oa + 0x00) = sizeof(oa);
        void* h = nullptr;
        if (nt::OpenProcess(&h, access, oa, &cid) < 0) return nullptr;
        return h;
    }

    inline void CloseRemote(void*& h) { if (h) { nt::Close(h); h = nullptr; } }

} // namespace self