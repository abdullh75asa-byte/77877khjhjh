#pragma once
#include <cstdint>

// ============================================================
//  x64 offsets — Win10 19041 → Win11 26100 (ثابتة)
// ============================================================
namespace teb {
    constexpr uint32_t Peb = 0x60;
    constexpr uint32_t ClientId = 0x40;
}
namespace peb {
    constexpr uint32_t BeingDebugged = 0x02;
    constexpr uint32_t Ldr = 0x18;
    constexpr uint32_t NtGlobalFlag = 0xBC;
}
namespace ldr {
    constexpr uint32_t InLoadOrder = 0x10;
    constexpr uint32_t InMemOrder = 0x20;
    constexpr uint32_t InInitOrder = 0x30;
}
namespace ldr_entry {
    constexpr uint32_t InLoadOrderLinks = 0x00;
    constexpr uint32_t InMemOrderLinks = 0x10;
    constexpr uint32_t InInitOrderLinks = 0x20;
    constexpr uint32_t DllBase = 0x30;
    constexpr uint32_t EntryPoint = 0x38;
    constexpr uint32_t SizeOfImage = 0x40;
    constexpr uint32_t FullDllName = 0x48;
    constexpr uint32_t BaseDllName = 0x58;
    constexpr uint32_t Flags = 0x68;
    constexpr uint32_t LoadCount = 0x6C;
    constexpr uint32_t HashLinks = 0x70;
}
namespace ustr {
    constexpr uint32_t Length = 0x00;
    constexpr uint32_t Buffer = 0x08;
}
namespace pbi {
    constexpr uint32_t PebBaseAddress = 0x08;
}

constexpr uint32_t HIJACK_MAX_TRIES = 32;
constexpr uint32_t SCRUB_BYTES = 0x1000;
constexpr uint32_t STUB_SIZE = 0x100;

// أسماء التعرّف على العملية
namespace fivem {
    constexpr const char* ProcessPrefix = "fivem_b";
    constexpr const char* ProcessSuffix = "_gtaprocess.exe";
}