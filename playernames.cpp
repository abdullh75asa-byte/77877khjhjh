#include "playernames.hpp"
#include "Main/Options.hpp"
#include <Utils/Utilities/Memory.hpp>
#include <thread>
#include <chrono>
#include <cstring>
#include <cctype>
#include <vector>
#include <fstream>
#include <atomic>
#include <unordered_set>
#include <windows.h>
#include <tlhelp32.h>

namespace Cheat
{
    namespace PlayerNames
    {
        // Diagnosis log: if names stay Unknown, this file tells exactly why.
        static void PnLog(const std::string& msg)
        {
            std::ofstream f("playernames_debug.log", std::ios::app);
            if (f.is_open())
            {
                SYSTEMTIME st;
                GetLocalTime(&st);
                char ts[32];
                snprintf(ts, sizeof(ts), "%02d:%02d:%02d ",
                    st.wHour, st.wMinute, st.wSecond);
                f << ts << msg << "\n";
                f.close();
            }
        }
        // High-performance cache variables
        static uintptr_t citizenbase_address = 0;
        static size_t citizenbase_size = 0;
        static int64_t names_list_offset = -1; // discovered file-offset of {listptr,count}
        static int names_list_layout = 0;      // 1 = direct list, 2 = outer struct +0x8
        static std::unordered_map<int, std::string> fastNameCache; // O(1) lookup cache
        static std::mutex cacheSwapMutex; // Only for cache swapping
        static bool systemInitialized = false;
        static bool updateThreadRunning = false;
        static std::thread updateThread;
        static uint64_t lastCacheUpdate = 0;
        static uint64_t cacheUpdateInterval = 2000; // 2 seconds
        static uint64_t lastModuleRetry = 0;
        static int failStreak = 0;
        // Auto-calibrated CPlayerInfo offset holding the citizen-list netId.
        // The hardcoded PlayerNetID global is per-build guesswork; this finds
        // the true offset at runtime by matching cached ids against memory.
        static std::atomic<int> calibratedNetIdOffset{ -1 };
        static std::atomic<bool> calibrationDone{ false };
        // Kesif backoff durumu (sonsuz tam-modul taramasini onler)
        static uint64_t nextDiscoverAllowed = 0;
        static int      discoverFailCount  = 0;

        // Forward decls (defined below UpdatePlayerNamesInBackground).
        static int ReadCalibratedNetId(CPlayerInfo* playerInfo);
        static bool CalibrateNetIdOffset();
        static void LogCachePairs();
        static void DumpDiagnosis();

        // Helper function to get module base address
        uintptr_t GetBaseAddress(const char* moduleName)
        {
            std::wstring wModuleName(moduleName, moduleName + strlen(moduleName));
            return M_base::mem::GetModuleBaseByName(C_Five.GetPid(), wModuleName);
        }

        static bool IsUserPtr(uint64_t p)
        {
            return p >= 0x10000ULL && p < 0x7FF000000000ULL && (p & 0x7) == 0;
        }

        // Find citizen-playernames module by substring (case-insensitive), return base+size.
        // Retries are throttled by the caller — snapshot itself is cheap.
        static bool FindCitizenModule()
        {
            DWORD pid = C_Five.GetPid();
            if (!pid)
                return false;

            HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
            if (!hSnap || hSnap == INVALID_HANDLE_VALUE)
                return false;

            bool found = false;
            MODULEENTRY32W me;
            me.dwSize = sizeof(me);
            if (Module32FirstW(hSnap, &me))
            {
                do
                {
                    std::wstring n = me.szModule;
                    for (auto& c : n) c = (wchar_t)towlower(c);
                    if (n.find(L"playernames") != std::wstring::npos)
                    {
                        citizenbase_address = (uintptr_t)me.modBaseAddr;
                        citizenbase_size = (size_t)me.modBaseSize;
                        found = true;
                        break;
                    }
                } while (Module32NextW(hSnap, &me));
            }
            CloseHandle(hSnap);

            if (!found)
            {
                // Fallback: exact old name (keeps working if snapshot missed it)
                uintptr_t b = GetBaseAddress("citizen-playernames-five.dll");
                if (b)
                {
                    citizenbase_address = b;
                    citizenbase_size = 0;
                    found = true;
                }
            }
            static bool loggedModule = false;
            if (found && !loggedModule)
            {
                loggedModule = true;
                char buf[160];
                snprintf(buf, sizeof(buf), "module ok base=0x%llX size=%llu",
                    (unsigned long long)citizenbase_address, (unsigned long long)citizenbase_size);
                PnLog(buf);
            }
            else if (!found)
            {
                static int nfBudget = 3;
                if (nfBudget > 0)
                {
                    --nfBudget;
                    PnLog("module NOT found (retrying)");
                }
            }
            return found;
        }

        static bool ValidName(const std::string& s)
        {
            // 1 karakterlik isimler de gecerli. Once s.size() < 2 ile eleniyordu;
            // "x", "7" gibi isimli oyuncular zinciri bozuyordu.
            if (s.empty() || s.size() > 128)
                return false;
            // Accept any printable text incl. UTF-8 / Cyrillic / Turkish.
            // Only control chars disqualify. Require at least one letter
            // (ASCII alnum OR any high byte) so random bytes fail.
            bool hasAlpha = false;
            for (char ch : s)
            {
                unsigned char u = (unsigned char)ch;
                if (u < 32 || u == 127)
                    return false;
                if ((u >= 'A' && u <= 'Z') || (u >= 'a' && u <= 'z') || u >= 128)
                    hasAlpha = true;
            }
            return hasAlpha;
        }

        // Bounds-checked remote MSVC std::string read. Returns "" on anything sus.
        static std::string SafeReadStdString(uint64_t strAddr)
        {
            if (!IsUserPtr(strAddr) && strAddr < 0x10000ULL)
                return "";
            uint8_t raw[32];
            memset(raw, 0, sizeof(raw));
            M_base::mem::ReadProcessMemoryImpl(strAddr, raw, sizeof(raw));
            uint64_t len = 0;
            memcpy(&len, raw + 16, 8);
            if (len == 0 || len > 48)
                return "";
            if (len <= 15)
            {
                std::string r((char*)raw, (size_t)len);
                if (memchr(raw, 0, (size_t)len) != nullptr)
                    return "";
                return r;
            }
            uint64_t heap = 0;
            memcpy(&heap, raw, 8);
            if (heap < 0x10000ULL || heap >= 0x7FF000000000ULL)
                return "";
            char buf[56];
            memset(buf, 0, sizeof(buf));
            M_base::mem::ReadProcessMemoryImpl(heap, buf, (SIZE_T)len);
            if (memchr(buf, 0, (size_t)len) == nullptr && len == 48)
            {
                // full-size read without terminator — still usable if valid
            }
            std::string r(buf, (size_t)len);
            // trim at first NUL (failed read leaves zeros)
            size_t z = r.find('\0');
            if (z != std::string::npos)
                r.resize(z);
            return r;
        }

        // Validate one list node: netId u16 at +0x10, name std::string at
        // +0x18 (fallback +0x20 for shifted builds). Needs >=1 valid node
        // shape; the caller demands several consistent nodes before trusting
        // a layout, so a wrong guess can't poison the cache.
        // Tek bir dugumu oku.
//
// ONEMLI: isim dogrulanamasa bile outNext DOLDURULUR. Once ReadNode
// isim gecersiz oldugunda false donup next'i sifir birakiyordu, WalkChain de
// "break" deyip zinciri tamamen birakiyordu -> o oyuncudan sonraki
// BUTUN oyuncular isimsiz kaliyordu. 10 kiside 5 isim gorunmesinin sebebi buydu.
//
// outNameOk = isim kullanilabilir mi diye ayri bildiriliyor; cagrici oyunculari
// atlayip zincirde devam edebilsin diye.
static bool ReadNode(uint64_t node, uint16_t& outId, std::string& outName,
                            uint64_t& outNext, bool& outNameOk)
        {
            outNext = 0;
            outNameOk = false;
            outName.clear();
            if (!IsUserPtr(node))
                return false;

            uint8_t nb[0x28];
            memset(nb, 0, sizeof(nb));
            M_base::mem::ReadProcessMemoryImpl(node, nb, sizeof(nb));

            uint64_t next = 0;
            memcpy(&next, nb + 0, 8);

            uint16_t nid = 0;
            memcpy(&nid, nb + 0x10, 2);

            // next'i isimden ONCE dondur: dugumun yapisi okunabildiyse zincir
            // devam edebilir, isim olmasa bile.
            outNext = next;

            if (nid == 0)
                return false;                    // gecersiz dugum, zincir koptu

            std::string nm = SafeReadStdString(node + 0x18);
            if (!ValidName(nm))
                nm = SafeReadStdString(node + 0x20);

            if (!ValidName(nm)) {
                outNameOk = false;              // atlanacak ama zincir devam edecek
                outId = nid;
                return true;
            }

            outId = nid;
            outName = nm;
            outNameOk = true;
            return true;
        }

        // Dugum zincirini yuruyup id->isim toplar. minValid gecen ogelerin
        // sayisindan azini kabul etmez.
        //
        // Onceki surum iki yerde TUM zinciri reddediyordu:
        //   - ReadNode basarisiz olunca 'break'  -> kalan oyuncular hep kayboluyordu
        //   - ayni id iki kez gelince 'return false' -> NetId geri donusumunde
        //     ( FiveM bosalan NetId'i yeni oyuncuya verir) butun liste atiliyordu
        // Artik kotu dugumler atlanir, dongu korumasi icin gidilen dugumler
        // isaretlenir, yinelenen id sessizce gecersiz sayilir.
        static bool WalkChain(uint64_t firstNode, int count, std::unordered_map<int, std::string>& out, int minValid)
        {
            if (!IsUserPtr(firstNode) || count <= 0 || count > 512)
                return false;

            uint64_t cur = firstNode;
            int ok = 0, skipped = 0;
            std::unordered_set<uint64_t> visited;
            visited.reserve((size_t)count * 2 + 8);

            for (int i = 0; i < count; ++i)
            {
                if (!IsUserPtr(cur)) break;

                // dongu korumasi: ayni dugume iki kez girmeyelim
                if (!visited.insert(cur).second) break;

                uint16_t nid = 0;
                std::string nm;
                uint64_t next = 0;
                bool nameOk = false;

                if (!ReadNode(cur, nid, nm, next, nameOk))
                    break;                       // yapı okunamadi -> zincir gercekten koptu

                if (nameOk && ValidName(nm))
                {
                    auto it = out.find((int)nid);
                    if (it == out.end())
                        out[(int)nid] = nm;      // yinelenen id: sessizce gecersiz
                    ++ok;
                }
                else
                {
                    ++skipped;                   // bu oyuncu isimsiz kalir, zincir devam eder
                }

                if (next == 0 || next == cur) break;
                cur = next;
            }

            if (skipped > 0 && ok > 0)
            {
                char b[96];
                snprintf(b, sizeof(b),
                    "names: %d ok, %d atlandi (kotu isim) -> zincir kesilmedi",
                    ok, skipped);
                // yalnizca sayi degisince yaz, her turda degil
                static int lastOk = -1;
                if ((int)ok != lastOk) { lastOk = (int)ok; PnLog(b); }
            }

            return ok >= minValid;
        }

        // Try one {ptr,count} candidate with both known layouts.
        static bool TryCandidate(uint64_t ptrVal, int count, int& outLayout, std::unordered_map<int, std::string>& out)
        {
            if (!IsUserPtr(ptrVal) || count <= 0 || count > 400)
                return false;
            // layout 1: ptrVal IS the list head holder -> first node = *ptrVal
            {
                uint8_t tmp[8] = { 0 };
                M_base::mem::ReadProcessMemoryImpl(ptrVal, tmp, 8);
                uint64_t first = 0;
                memcpy(&first, tmp, 8);
                std::unordered_map<int, std::string> t;
                if (WalkChain(first, count, t, count == 1 ? 1 : 2))
                {
                    out = std::move(t);
                    outLayout = 1;
                    return true;
                }
            }
            // layout 2 (newer builds): ptrVal is outer struct, node = *(ptrVal+0x8)
            {
                uint8_t tmp[8] = { 0 };
                M_base::mem::ReadProcessMemoryImpl(ptrVal + 0x8, tmp, 8);
                uint64_t first = 0;
                memcpy(&first, tmp, 8);
                std::unordered_map<int, std::string> t;
                if (WalkChain(first, count, t, count == 1 ? 1 : 2))
                {
                    out = std::move(t);
                    outLayout = 2;
                    return true;
                }
            }
            return false;
        }

        // Known offsets first (fast path), then full .data scan.
        static bool DiscoverListOffset()
        {
            if (!citizenbase_address)
                return false;

            // 1) fast path: offsets seen across builds
            static const uint64_t kKnown[] = { 0x30D38, 0x34D28 };
            for (uint64_t k : kKnown)
            {
                uint8_t hdr[16] = { 0 };
                M_base::mem::ReadProcessMemoryImpl(citizenbase_address + k, hdr, sizeof(hdr));
                uint64_t p = 0;
                int cnt = 0;
                memcpy(&p, hdr + 0, 8);
                memcpy(&cnt, hdr + 8, 4);
                int layout = 0;
                std::unordered_map<int, std::string> tmp;
                if (TryCandidate(p, cnt, layout, tmp) && !tmp.empty())
                {
                    std::lock_guard<std::mutex> lock(cacheSwapMutex);
                    fastNameCache = std::move(tmp);
                    names_list_offset = (int64_t)k;
                    names_list_layout = layout;
                    failStreak = 0;
                    {
                        char buf[192];
                        auto it = fastNameCache.begin();
                        snprintf(buf, sizeof(buf),
                            "discovery FAST ok off=0x%llX layout=%d count=%d sample='%s'",
                            (unsigned long long)k, layout, (int)fastNameCache.size(),
                            it != fastNameCache.end() ? it->second.c_str() : "-");
                        PnLog(buf);
                    }
                    return true;
                }
            }
            {
                static int missBudget = 5;
                if (missBudget > 0)
                {
                    --missBudget;
                    PnLog("discovery fast path missed, scanning module image");
                }
            }

            // 2) slow path: scan module image for {heapPtr, smallCount} headers
            if (citizenbase_size < 0x10000 || citizenbase_size > 0x4000000)
                return false;

            const size_t chunk = 0x10000;
            std::vector<uint8_t> buf(chunk + 16, 0);
            struct Cand { uint64_t off; uint64_t ptr; int cnt; };
            std::vector<Cand> cands;
            cands.reserve(256);

            for (size_t base = 0; base < citizenbase_size && cands.size() < 256; base += chunk)
            {
                size_t rd = chunk;
                if (base + rd > citizenbase_size)
                    rd = citizenbase_size - base;
                memset(buf.data(), 0, buf.size());
                M_base::mem::ReadProcessMemoryImpl(citizenbase_address + base, buf.data(), rd);
                for (size_t i = 0; i + 16 <= rd; i += 8)
                {
                    uint64_t p = 0;
                    int cnt = 0, pad = 0;
                    memcpy(&p, buf.data() + i, 8);
                    memcpy(&cnt, buf.data() + i + 8, 4);
                    memcpy(&pad, buf.data() + i + 12, 4);
                    if (pad != 0)
                        continue;
                    if (cnt < 1 || cnt > 400)
                        continue;
                    if (!IsUserPtr(p))
                        continue;
                    cands.push_back({ base + i, p, cnt });
                }
            }

            for (auto& c : cands)
            {
                int layout = 0;
                std::unordered_map<int, std::string> tmp;
                if (TryCandidate(c.ptr, c.cnt, layout, tmp) && !tmp.empty())
                {
                    std::lock_guard<std::mutex> lock(cacheSwapMutex);
                    fastNameCache = std::move(tmp);
                    names_list_offset = (int64_t)c.off;
                    names_list_layout = layout;
                    failStreak = 0;
                    {
                        char buf[192];
                        auto it = fastNameCache.begin();
                        snprintf(buf, sizeof(buf),
                            "discovery SCAN ok off=0x%llX layout=%d count=%d (from %d cands) sample='%s'",
                            (unsigned long long)c.off, layout, (int)fastNameCache.size(),
                            (int)cands.size(),
                            it != fastNameCache.end() ? it->second.c_str() : "-");
                        PnLog(buf);
                    }
                    return true;
                }
            }
            {
                static int failBudget = 5;
                if (failBudget > 0)
                {
                    --failBudget;
                    char buf[128];
                    snprintf(buf, sizeof(buf), "discovery FAILED (%d candidates, size=%llu)",
                        (int)cands.size(), (unsigned long long)citizenbase_size);
                    PnLog(buf);
                }
            }
            return false;
        }

        // Make sure the module is known (cheap, throttled). Discovery happens in bg thread.
        static void EnsureModule()
        {
            if (citizenbase_address)
                return;
            uint64_t now = GetTickCount64();
            if (now - lastModuleRetry < 5000)
                return;
            lastModuleRetry = now;
            FindCitizenModule();
        }

        bool Initialize()
        {
            if (systemInitialized)
                return true;

            if (!FindCitizenModule())
                return false;

            systemInitialized = true;
            return true;
        }

        std::string GetPedName(CPed* ped)
        {
            if (!ped)
            {
                return "Unknown";
            }

            CPlayerInfo* playerInfo = ped->GetPlayerInfo();
            if (!playerInfo)
            {
                return "Unknown";
            }

            // Get NetID: calibrated CPlayerInfo offset first (auto-found at
            // runtime), per-build global as fallback.
            int playerNetId = ReadCalibratedNetId(playerInfo);
            if (playerNetId <= 0)
                playerNetId = playerInfo->GetPlayerID();
            if (playerNetId <= 0)
            {
                return "Unknown";
            }

            // Check our fast cache first
            {
                std::lock_guard<std::mutex> lock(cacheSwapMutex);
                auto it = fastNameCache.find(playerNetId);
                if (it != fastNameCache.end())
                {
                    return it->second;
                }
            }

            auto serverIt = C_Five.PlayerIdToName.find(playerNetId);
            if (serverIt != C_Five.PlayerIdToName.end() && !serverIt->second.empty())
            {
                std::lock_guard<std::mutex> lock(cacheSwapMutex);
                fastNameCache[playerNetId] = serverIt->second;
                return serverIt->second;
            }

            EnsureModule();
            TriggerBackgroundUpdate();
            {
                // Throttled miss log: shows exactly which ids lookups ask for.
                static int missLogged = 0;
                if (missLogged < 12)
                {
                    ++missLogged;
                    char buf[128];
                    size_t cs = 0;
                    {
                        std::lock_guard<std::mutex> lock(cacheSwapMutex);
                        cs = fastNameCache.size();
                    }
                    snprintf(buf, sizeof(buf),
                        "miss #%d: asked netId=%d (cache has %d)",
                        missLogged, playerNetId, (int)cs);
                    PnLog(buf);
                }
            }
            return "Unknown";
        }

        std::string GetPlayerNameById(int playerId)
        {
            // ULTRA-FAST O(1) cache lookup - same as GetPedName
            {
                std::lock_guard<std::mutex> lock(cacheSwapMutex);
                auto it = fastNameCache.find(playerId);
                if (it != fastNameCache.end())
                {
                    return it->second; // Instant return from cache
                }
            }

            auto serverIt = C_Five.PlayerIdToName.find(playerId);
            if (serverIt != C_Five.PlayerIdToName.end() && !serverIt->second.empty())
                return serverIt->second;

            // If not in cache, trigger background update
            TriggerBackgroundUpdate();
            return "Unknown";
        }

        // Trigger background update - ultra lightweight
        void TriggerBackgroundUpdate()
        {
            uint64_t currentTime = GetTickCount64();
            if (currentTime - lastCacheUpdate > cacheUpdateInterval)
            {
                lastCacheUpdate = currentTime;
                // Background thread will handle the actual update
            }
        }

        // Background cache update - runs in separate thread
        void UpdatePlayerNamesInBackground()
        {
            if (!citizenbase_address)
            {
                EnsureModule();
                if (!citizenbase_address)
                    return;
            }

            // No working offset yet (or it broke) -> discover it
            if (names_list_offset < 0)
            {
                // BACKOFF: basarisiz kesif her tick tekrar ediyordu. Tam modul
                // taramasi (yuzlerce KB) saniyede bir calisiyor, offset bulunamayinca
                // sonsuza kadar donuyordu -> CPU yiyordu. Simdi basarisizlik
                // sayisi arttikca bekleme 1s -> 2s -> 4s ... 60s'e kadar uyor.
                {
                    const uint64_t nowMs = GetTickCount64();
                    if (nowMs < nextDiscoverAllowed)
                        return;                       // henuz zamani gelmedi

                    if (DiscoverListOffset())
                    {
                        discoverFailCount = 0;
                        nextDiscoverAllowed = 0;
                        LogCachePairs();
                        DumpDiagnosis();
                    }
                    else
                    {
                        ++discoverFailCount;
                        uint64_t delayMs = 1000ull << (discoverFailCount > 6 ? 6 : discoverFailCount);
                        if (delayMs > 60000ull) delayMs = 60000ull;
                        nextDiscoverAllowed = nowMs + delayMs;

                        if (discoverFailCount == 1 || discoverFailCount == 5 ||
                            (discoverFailCount % 20) == 0)
                        {
                            char b[160];
                            snprintf(b, sizeof(b),
                                "discovery backoff: fail #%d, sonraki deneme %llu sn",
                                discoverFailCount, (unsigned long long)(delayMs / 1000));
                            PnLog(b);
                        }
                    }
                }
                return;
            }

            uint8_t hdr[16] = { 0 };
            M_base::mem::ReadProcessMemoryImpl(citizenbase_address + (uint64_t)names_list_offset, hdr, sizeof(hdr));
            uint64_t ptrVal = 0;
            int count = 0;
            memcpy(&ptrVal, hdr + 0, 8);
            memcpy(&count, hdr + 8, 4);

            std::unordered_map<int, std::string> newCache;
            newCache.reserve(count > 0 && count <= 400 ? (size_t)count : 32);

            bool ok = false;
            if (names_list_layout == 1)
            {
                uint8_t tmp[8] = { 0 };
                M_base::mem::ReadProcessMemoryImpl(ptrVal, tmp, 8);
                uint64_t first = 0;
                memcpy(&first, tmp, 8);
                ok = WalkChain(first, count, newCache, 1);
            }
            else if (names_list_layout == 2)
            {
                uint8_t tmp[8] = { 0 };
                M_base::mem::ReadProcessMemoryImpl(ptrVal + 0x8, tmp, 8);
                uint64_t first = 0;
                memcpy(&first, tmp, 8);
                ok = WalkChain(first, count, newCache, 1);
            }

            if (!ok || newCache.empty())
            {
                if (++failStreak > 5)
                {
                    // Offset likely changed (FiveM update) -> rediscover from scratch
                    PnLog("list broke 5x, rediscovering");
                    names_list_offset = -1;
                    names_list_layout = 0;
                    failStreak = 0;
                    calibratedNetIdOffset.store(-1);
                    calibrationDone.store(false);
                    // Kırılma gerçek bir değişiklik: backoff'u sıfırla ki
                    // yeni offset hemen aransın (keşif zaten başarısızdıysa
                    // kendi backoff'u devreye girecek).
                    nextDiscoverAllowed = 0;
                    discoverFailCount = 0;
                    {
                        std::lock_guard<std::mutex> lock(cacheSwapMutex);
                        fastNameCache.clear();
                    }
                }
                return;
            }

            failStreak = 0;

            // Merge server-list names for ids we haven't seen in memory
            for (auto& kv : C_Five.PlayerIdToName)
            {
                if (!kv.second.empty() && newCache.find(kv.first) == newCache.end())
                    newCache[kv.first] = kv.second;
            }

            // Ultra-fast cache swap - minimal lock time
            {
                std::lock_guard<std::mutex> lock(cacheSwapMutex);
                static size_t lastLogged = (size_t)-1;
                if (newCache.size() != lastLogged)
                {
                    lastLogged = newCache.size();
                    char buf[96];
                    snprintf(buf, sizeof(buf), "cache live: %d names", (int)newCache.size());
                    PnLog(buf);
                }
                fastNameCache = std::move(newCache); // Atomic swap
            }

            lastCacheUpdate = GetTickCount64();

            // Self-calibration: find which CPlayerInfo offset holds these ids.
            if (!calibrationDone.load())
                CalibrateNetIdOffset();
        }

        // Dump the whole id->name table once (diagnosis gold).
        static void LogCachePairs()
        {
            std::lock_guard<std::mutex> lock(cacheSwapMutex);
            for (auto& kv : fastNameCache)
            {
                char buf[128];
                snprintf(buf, sizeof(buf), "cached id=%d name='%s'", kv.first,
                    kv.second.c_str());
                PnLog(buf);
            }
        }

        static std::string HexDump(const uint8_t* data, size_t len)
        {
            static const char* hexd = "0123456789ABCDEF";
            std::string out;
            out.reserve(len * 2);
            for (size_t i = 0; i < len; ++i)
            {
                out.push_back(hexd[(data[i] >> 4) & 0xF]);
                out.push_back(hexd[data[i] & 0xF]);
            }
            return out;
        }

        // One-shot deep dump: local playerinfo blob, one remote playerinfo
        // blob, one citizen node. Lets us eyeball the true id mapping offline.
        static void DumpDiagnosis()
        {
            static bool dumped = false;
            if (dumped)
                return;
            dumped = true;

            auto lp = C_Five.GetLocalPlayerInfo();
            if (lp.Ped)
            {
                CPlayerInfo* pi = lp.Ped->GetPlayerInfo();
                if (pi)
                {
                    uint8_t blob[0x300];
                    memset(blob, 0, sizeof(blob));
                    M_base::mem::ReadProcessMemoryImpl((uint64_t)pi, blob, sizeof(blob));
                    PnLog("diag local playerinfo+0x0: " + HexDump(blob, 0x80));
                    PnLog("diag local playerinfo+0x80: " + HexDump(blob + 0x80, 0x80));
                    PnLog("diag local playerinfo+0x100: " + HexDump(blob + 0x100, 0x80));
                    int classic = pi->GetPlayerID();
                    char buf[64];
                    snprintf(buf, sizeof(buf), "diag local GetPlayerID()=0x%X (%d)", classic, classic);
                    PnLog(buf);
                }
            }

            try
            {
                auto& list = C_Five.GetEntitiyList();
                C_Five.GetLockLists().lock();
                CPed* firstRemote = nullptr;
                for (auto& e : list)
                {
                    if (!e.StaticInfo.bIsLocalPlayer && e.StaticInfo.Ped)
                    {
                        firstRemote = e.StaticInfo.Ped;
                        break;
                    }
                }
                C_Five.GetLockLists().unlock();
                if (firstRemote)
                {
                    CPlayerInfo* rpi = firstRemote->GetPlayerInfo();
                    if (rpi)
                    {
                        uint8_t blob[0x300];
                        memset(blob, 0, sizeof(blob));
                        M_base::mem::ReadProcessMemoryImpl((uint64_t)rpi, blob, sizeof(blob));
                        PnLog("diag remote playerinfo+0x0: " + HexDump(blob, 0x80));
                        PnLog("diag remote playerinfo+0x80: " + HexDump(blob + 0x80, 0x80));
                        PnLog("diag remote playerinfo+0x100: " + HexDump(blob + 0x100, 0x80));
                        int classic = rpi->GetPlayerID();
                        char buf[64];
                        snprintf(buf, sizeof(buf), "diag remote GetPlayerID()=0x%X (%d)", classic, classic);
                        PnLog(buf);
                    }
                }
            }
            catch (const std::exception& e) { PnLog(std::string("[EXC] netId kalibrasyonu: ") + e.what()); }
            catch (...) { PnLog("[EXC] netId kalibrasyonu (bilinmeyen)"); }

            if (names_list_offset >= 0)
            {
                uint8_t hdr[16] = { 0 };
                M_base::mem::ReadProcessMemoryImpl(citizenbase_address + (uint64_t)names_list_offset, hdr, sizeof(hdr));
                uint64_t ptrVal = 0;
                memcpy(&ptrVal, hdr, 8);
                uint64_t node = 0;
                if (names_list_layout == 2)
                    M_base::mem::ReadProcessMemoryImpl(ptrVal + 0x8, &node, 8);
                else
                    M_base::mem::ReadProcessMemoryImpl(ptrVal, &node, 8);
                if (IsUserPtr(node))
                {
                    uint8_t nb[0x40];
                    memset(nb, 0, sizeof(nb));
                    M_base::mem::ReadProcessMemoryImpl(node, nb, sizeof(nb));
                    PnLog("diag citizen node+0x0: " + HexDump(nb, 0x40));
                }
            }
        }

        // Find the CPlayerInfo byte offset that holds citizen-list netIds:
        // 1) read the LOCAL player's CPlayerInfo blob,
        // 2) candidate offsets = slots matching any cached id,
        // 3) score candidates on REMOTE peds (most cache hits wins).
        static bool CalibrateNetIdOffset()
        {
            std::vector<int> ids;
            {
                std::lock_guard<std::mutex> lock(cacheSwapMutex);
                if (fastNameCache.size() < 2)
                    return false;
                for (auto& kv : fastNameCache)
                    ids.push_back(kv.first);
            }

            auto lp = C_Five.GetLocalPlayerInfo();
            if (!lp.Ped)
                return false;
            CPlayerInfo* pi = lp.Ped->GetPlayerInfo();
            if (!pi)
                return false;

            uint8_t blob[0x300];
            memset(blob, 0, sizeof(blob));
            M_base::mem::ReadProcessMemoryImpl((uint64_t)pi, blob, sizeof(blob));

            struct Cand { int off; bool is32; };
            std::vector<Cand> cands;
            for (int off = 0; off + 4 <= (int)sizeof(blob); off += 2)
            {
                uint16_t v16 = 0;
                memcpy(&v16, blob + off, 2);
                for (int id : ids)
                {
                    if (v16 != 0 && v16 == (uint16_t)id)
                    {
                        cands.push_back({ off, false });
                        break;
                    }
                }
                if ((off % 4) == 0)
                {
                    uint32_t v32 = 0;
                    memcpy(&v32, blob + off, 4);
                    for (int id : ids)
                    {
                        if (v32 != 0 && (int)v32 == id)
                        {
                            cands.push_back({ off, true });
                            break;
                        }
                    }
                }
            }
            // dedupe (u16 hit + u32 hit at same off -> keep u32)
            for (size_t i = 0; i < cands.size(); ++i)
                for (size_t j = i + 1; j < cands.size();)
                    if (cands[j].off == cands[i].off)
                        cands.erase(cands.begin() + j);
                    else
                        ++j;

            if (cands.empty())
            {
                static int noneBudget = 3;
                if (noneBudget > 0)
                {
                    --noneBudget;
                    PnLog("calibrate: no candidate offsets in local playerinfo");
                }
                return false;
            }

            // snapshot remote peds
            std::vector<CPed*> peds;
            try
            {
                auto& list = C_Five.GetEntitiyList();
                C_Five.GetLockLists().lock();
                for (auto& e : list)
                {
                    if (e.StaticInfo.bIsLocalPlayer) continue;
                    if (!e.StaticInfo.Ped) continue;
                    peds.push_back(e.StaticInfo.Ped);
                    if (peds.size() >= 24) break;
                }
                C_Five.GetLockLists().unlock();
            }
            catch (...) { return false; }

            if (peds.size() < 2)
                return false;

            int bestIdx = -1, bestHits = 0, runnerUp = 0;
            for (size_t ci = 0; ci < cands.size(); ++ci)
            {
                int hits = 0;
                for (CPed* ped : peds)
                {
                    CPlayerInfo* rpi = ped->GetPlayerInfo();
                    if (!rpi) continue;
                    int v = 0;
                    if (cands[ci].is32)
                        v = (int)M_base::mem::Read<uint32_t>((uint64_t)rpi + cands[ci].off);
                    else
                        v = (int)M_base::mem::Read<uint16_t>((uint64_t)rpi + cands[ci].off);
                    if (v <= 0) continue;
                    std::lock_guard<std::mutex> lock(cacheSwapMutex);
                    if (fastNameCache.find(v) != fastNameCache.end())
                        ++hits;
                }
                if (hits > bestHits) { runnerUp = bestHits; bestHits = hits; bestIdx = (int)ci; }
                else if (hits > runnerUp) { runnerUp = hits; }
            }

            // Winner needs >=2 hits with a clear margin over noise. (No
            // fraction requirement: the entity list also holds NPC peds that
            // can never match, so ratios mislead.)
            static int calLogBudget = 3;
            bool verbose = (calLogBudget > 0);
            if (verbose) --calLogBudget;
            if (verbose)
            {
                char buf[160];
                snprintf(buf, sizeof(buf), "calibrate: %d cands, %d peds, best=%d hits (runner %d)",
                    (int)cands.size(), (int)peds.size(), bestHits, runnerUp);
                PnLog(buf);
            }

            if (bestIdx < 0 || bestHits < 2 || bestHits <= runnerUp + 1)
            {
                if (verbose)
                    PnLog("calibrate: no conclusive offset, keeping default");
                return false;
            }

            int code = cands[bestIdx].off * 2 + (cands[bestIdx].is32 ? 1 : 0);
            calibratedNetIdOffset.store(code);
            calibrationDone.store(true);
            {
                char buf2[128];
                snprintf(buf2, sizeof(buf2), "calibrate OK: playerinfo+0x%X %s (%d/%d peds)",
                    cands[bestIdx].off, cands[bestIdx].is32 ? "u32" : "u16",
                    bestHits, (int)peds.size());
                PnLog(buf2);
            }
            return true;
        }

        // Read the netId using the calibrated offset (or -1).
        static int ReadCalibratedNetId(CPlayerInfo* playerInfo)
        {
            int code = calibratedNetIdOffset.load();
            if (code < 0 || !playerInfo)
                return -1;
            int off = code / 2;
            bool is32 = (code % 2) == 1;
            int v = 0;
            if (is32)
                v = (int)M_base::mem::Read<uint32_t>((uint64_t)playerInfo + off);
            else
                v = (int)M_base::mem::Read<uint16_t>((uint64_t)playerInfo + off);
            return v;
        }

        // Legacy function for compatibility
        void UpdatePlayerNamesCache()
        {
            UpdatePlayerNamesInBackground();
        }

        void ClearCache()
        {
            std::lock_guard<std::mutex> lock(cacheSwapMutex);
            fastNameCache.clear();
        }

        bool IsInitialized()
        {
            return systemInitialized;
        }

        std::unordered_map<int, std::string> GetAllPlayerNames()
        {
            std::lock_guard<std::mutex> lock(cacheSwapMutex);
            return fastNameCache;
        }

        void RefreshCache()
        {
            UpdatePlayerNamesInBackground();
        }

        void PlayerNamesUpdateLoop()
        {
            // Give the game a moment on first start, then recover module/offset
            // even if Initialize() ran before FiveM finished loading.
            while (updateThreadRunning && !g_Options.General.ShutDown)
            {
                if (!systemInitialized)
                    Initialize();
                UpdatePlayerNamesInBackground();

                // Update every 2 seconds for optimal performance
                std::this_thread::sleep_for(std::chrono::milliseconds(2000));
            }
        }

        void StartUpdateThread()
        {
            if (updateThreadRunning)
                return;

            updateThreadRunning = true;
            updateThread = std::thread(PlayerNamesUpdateLoop);
            updateThread.detach();
        }

        void StopUpdateThread()
        {
            updateThreadRunning = false;
            if (updateThread.joinable())
            {
                updateThread.join();
            }
        }
    }
}
