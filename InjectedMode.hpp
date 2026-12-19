#pragma once
#ifdef INJECTED_MODE
#include <windows.h>
#include "NtOffsets.hpp"

namespace Injected {

    // داخل العملية: GetCurrentProcess = pseudo-handle، لا OpenProcess ولا إغلاق
    inline HANDLE Process() { return GetCurrentProcess(); }
    inline DWORD  Pid() { return GetCurrentProcessId(); }

    // إيجاد موديول من PEB الخاص بنا (يعمل حتى بعد فك ارتباط موديولنا)
    inline uint64_t ModuleBaseByName(const wchar_t* name)
    {
        if (!name) return 0;

        uint8_t* teb = (uint8_t*)__readgsqword(0x30);
        uint8_t* peb = *(uint8_t**)(teb + teb::Peb);
        if (!peb) return 0;

        uint8_t* ldr = *(uint8_t**)(peb + peb::Ldr);
        if (!ldr) return 0;

        uint8_t* head = ldr + ldr::InLoadOrder;
        uint8_t* cur = *(uint8_t**)head;

        for (int i = 0; i < 512 && cur && cur != head; i++) {
            uint64_t base = *(uint64_t*)(cur + ldr_entry::DllBase);
            uint16_t len = *(uint16_t*)(cur + ldr_entry::BaseDllName + ustr::Length);
            wchar_t* buf = *(wchar_t**)(cur + ldr_entry::BaseDllName + ustr::Buffer);

            if (base && len && len < 0x200 && buf) {
                wchar_t tmp[0x100]{};
                wmemcpy(tmp, buf, len / sizeof(wchar_t));
                if (_wcsicmp(tmp, name) == 0) return base;
            }
            cur = *(uint8_t**)cur;
        }

        return (uint64_t)GetModuleHandleW(name);
    }

    inline bool IsInjected() { return true; }

} // namespace Injected
#endif