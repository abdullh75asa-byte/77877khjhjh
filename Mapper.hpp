#pragma once
#include <string>
#include "Pe.hpp"
#include "Conceal.hpp"

struct map_result { uint64_t base = 0; uint64_t entry = 0; uint32_t size = 0; };

namespace mapper {

    inline bool PatchRelocs(void* h, uint64_t base, IMAGE_NT_HEADERS64* nth, uint64_t delta)
    {
        auto dir = nth->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC];
        if (!dir.VirtualAddress || !dir.Size) return true;

        uint64_t end = base + dir.VirtualAddress + dir.Size;
        uint64_t blk = base + dir.VirtualAddress;

        while (blk < end) {
            IMAGE_BASE_RELOCATION rh{};
            if (nt::ReadVm(h, (void*)blk, &rh, sizeof(rh)) < 0) return false;
            if (!rh.SizeOfBlock) break;

            uint32_t count = (rh.SizeOfBlock - sizeof(rh)) / 2;
            std::vector<uint16_t> items(count);
            if (count && nt::ReadVm(h, (void*)(blk + sizeof(rh)), items.data(), count * 2) < 0) return false;

            for (uint16_t it : items) {
                uint32_t type = it >> 12, off = it & 0x0FFF;
                uint64_t target = base + rh.VirtualAddress + off;

                if (type == IMAGE_REL_BASED_DIR64) {
                    uint64_t v = 0;
                    if (nt::ReadVm(h, (void*)target, &v, 8) < 0) continue;
                    v += delta; nt::WriteVm(h, (void*)target, &v, 8);
                }
                else if (type == IMAGE_REL_BASED_HIGHLOW) {
                    uint32_t v = 0;
                    if (nt::ReadVm(h, (void*)target, &v, 4) < 0) continue;
                    v += (uint32_t)delta; nt::WriteVm(h, (void*)target, &v, 4);
                }
                else if (type == IMAGE_REL_BASED_HIGH) {
                    uint16_t v = 0;
                    if (nt::ReadVm(h, (void*)target, &v, 2) < 0) continue;
                    v += (uint16_t)(delta >> 16); nt::WriteVm(h, (void*)target, &v, 2);
                }
            }
            blk += rh.SizeOfBlock;
        }
        return true;
    }

    inline bool ResolveImports(void* h, uint64_t base, IMAGE_NT_HEADERS64* nth)
    {
        auto dir = nth->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
        if (!dir.VirtualAddress) return true;

        uint64_t desc = base + dir.VirtualAddress;
        for (int i = 0; i < 128; i++, desc += sizeof(IMAGE_IMPORT_DESCRIPTOR)) {
            IMAGE_IMPORT_DESCRIPTOR imp{};
            if (nt::ReadVm(h, (void*)desc, &imp, sizeof(imp)) < 0) return false;
            if (!imp.Name) break;

            char modName[256]{};
            if (nt::ReadVm(h, (void*)(base + imp.Name), modName, sizeof(modName) - 1) < 0) continue;

            wchar_t wmod[256]{};
            MultiByteToWideChar(CP_ACP, 0, modName, -1, wmod, 256);

            uint64_t modBase = pe::RemoteModule(h, wmod);
            if (!modBase) {
                HMODULE lm = LoadLibraryA(modName);
                if (lm) modBase = pe::RemoteModule(h, wmod);
                if (!modBase) return false;
            }

            uint64_t oft = imp.OriginalFirstThunk ? base + imp.OriginalFirstThunk : base + imp.FirstThunk;
            uint64_t ft = base + imp.FirstThunk;

            for (int j = 0; j < 4096; j++, oft += 8, ft += 8) {
                uint64_t thunk = 0;
                if (nt::ReadVm(h, (void*)oft, &thunk, 8) < 0) break;
                if (!thunk) break;

                uint64_t resolved = 0;
                if (thunk & IMAGE_ORDINAL_FLAG64) {
                    HMODULE lm = GetModuleHandleA(modName);
                    if (lm) resolved = (uint64_t)GetProcAddress(lm, (LPCSTR)(uintptr_t)(thunk & 0xFFFF));
                }
                else {
                    char fn[256]{};
                    if (nt::ReadVm(h, (void*)(base + thunk + 2), fn, sizeof(fn) - 1) < 0) continue;
                    resolved = pe::RemoteExport(h, modBase, fn);
                }
                if (!resolved) continue;
                nt::WriteVm(h, (void*)ft, &resolved, 8);
            }
        }
        return true;
    }

    inline bool MapFromFile(void* h, const wchar_t* dllPath, map_result& out)
    {
        HANDLE f = CreateFileW(dllPath, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        if (f == INVALID_HANDLE_VALUE) return false;

        LARGE_INTEGER sz{};
        GetFileSizeEx(f, &sz);
        if (sz.QuadPart <= 0 || sz.QuadPart > 0x4000000) { CloseHandle(f); return false; }

        std::vector<uint8_t> file((size_t)sz.QuadPart);
        DWORD got = 0;
        if (!ReadFile(f, file.data(), (DWORD)file.size(), &got, nullptr) || got != file.size()) {
            CloseHandle(f); return false;
        }

        auto dos = (IMAGE_DOS_HEADER*)file.data();
        if (dos->e_magic != IMAGE_DOS_SIGNATURE) { CloseHandle(f); return false; }
        auto nth = (IMAGE_NT_HEADERS64*)(file.data() + dos->e_lfanew);
        if (nth->Signature != IMAGE_NT_SIGNATURE) { CloseHandle(f); return false; }
        if (nth->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) { CloseHandle(f); return false; }

        uint32_t imgSize = nth->OptionalHeader.SizeOfImage;
        uint32_t hdrSize = nth->OptionalHeader.SizeOfHeaders;
        uint64_t pref = nth->OptionalHeader.ImageBase;

        // section من الملف نفسه → MappedFileName = مسار DLL الحقيقي، و MEM_IMAGE
        void* section = nullptr;
        int64_t maxSize = imgSize;
        if (nt::CreateSection(&section, 0xF001F, nullptr, &maxSize, SEC_IMAGE, f) < 0) {
            CloseHandle(f); return false;
        }

        void* base = nullptr;
        size_t viewSize = imgSize;
        uint64_t off = 0;
        int64_t st = nt::MapView(&section, h, &base, 0, &off, &viewSize, 2 /*ViewUnmap*/, PAGE_READWRITE);

        CloseHandle(f);
        if (st < 0) { nt::Close(section); return false; }

        nt::WriteVm(h, base, file.data(), hdrSize);

        auto sec = IMAGE_FIRST_SECTION(nth);
        for (WORD i = 0; i < nth->FileHeader.NumberOfSections; i++) {
            if (!sec[i].SizeOfRawData || !sec[i].VirtualAddress) continue;
            nt::WriteVm(h, (uint8_t*)base + sec[i].VirtualAddress,
                file.data() + sec[i].PointerToRawData, sec[i].SizeOfRawData);
        }

        uint64_t delta = (uint64_t)base - pref;
        if (delta && !PatchRelocs(h, (uint64_t)base, nth, delta)) {
            nt::UnmapView(h, base); nt::Close(section); return false;
        }
        if (!ResolveImports(h, (uint64_t)base, nth)) {
            nt::UnmapView(h, base); nt::Close(section); return false;
        }

        out.base = (uint64_t)base;
        out.entry = (uint64_t)base + nth->OptionalHeader.AddressOfEntryPoint;
        out.size = imgSize;

        conceal::FixupProtections(h, (uint64_t)base, file.data());
        conceal::ScrubHeaders(h, (uint64_t)base);
        nt::Close(section);
        return true;
    }

} // namespace mapper