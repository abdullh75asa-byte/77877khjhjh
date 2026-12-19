#pragma once

#include "../FrameWork.hpp"
#include <vector>
#include <string>
#include <sstream>
#include <fstream>
#include <ctime>
#include <iomanip>
#include <Psapi.h>   // EnumProcessModules / MODULEINFO (GetRealModuleSize icin)

// Pattern Scanner Log
namespace PatternScanLog
{
	inline void Log(const std::string& message)
	{
		// INJECTED_MODE: %TEMP% yerine oyun klasoru (folder-modification izini azaltir)
		static const std::string logPath = [] {
			char tmp[MAX_PATH]{};
			GetTempPathA(MAX_PATH, tmp);
			return std::string(tmp) + "waveshield_debug.log";
			}();

		std::ofstream logFile(logPath, std::ios::app);
		if (logFile.is_open())
		{
			time_t now = time(0);
			char timeStr[26];
			ctime_s(timeStr, sizeof(timeStr), &now);
			timeStr[24] = '\0';
			logFile << "[" << timeStr << "] [PatternScanner] " << message << std::endl;
			logFile.close();
		}
	}
}

class KEKELER
{
public:
	HANDLE pubHANDLE = NULL;
};
inline KEKELER k_Kekeler;
namespace M_base
{
	namespace mem
	{
		HWND GetWindowHandleByPID(int Pid);
		HWND GetWindowHandleByName(std::wstring WindowName);
		DWORD GetProcessPidByName(std::wstring ProcessName);
		uint64_t GetModuleBaseByName(DWORD Pid, std::wstring ModuleName);

		void AttachProces(DWORD Pid);
		void DetachProcess();
		HANDLE GetAttachedHandle();

		bool ReadProcessMemoryImpl(uint64_t ReadAddress, LPVOID Read, SIZE_T Size);
		bool WriteProcessMemoryImpl(uint64_t WriteAddress, LPVOID Value, SIZE_T Size);

		// ---------------------------------------------------------------
		//  FindSignature - imza tabanli modul kesfi
		//
		//  NEDEN: build listesi (Fivem.cpp'teki 11 blok) her GTA guncellemesinde
		//  bayatliyor ve hileyi kapatiyordu. Bu fonksiyon ayni adresleri
		//  PATTERN ile buluyor - build'e bagli degil.
		//
		//  KURAL: signature'daki 0x00 baytlari WILDCARD'dir (rip-relative
		//  displacement gibi). Bu ayrim onemli - 0x00'i literal saymak
		//  imzayi bulamaz.
		//
		//  Okuma parcali yapilir: modul 105 MB, tek seferde ReadProcessMemory
		//  basarisiz oluyor (got=0). 256 KB chunk + overlap.
		//
		//  DIKKAT: tek basina ilk hit'i dondurmek yetmiyor. 100 MB'lik bir
		//  imajda "48 8B 05" gibi kisa bir imza binlerce yere oturur. Bu
		//  yuzden cagiran taraf BIRDEN FAZLA hit gezmeli ve her hit'i
		//  dogrulamalidir -> FindSignatureFrom.
		// ---------------------------------------------------------------
		uintptr_t FindSignature(const std::vector<uint8_t>& sig,
			uint64_t modBase, uint32_t modSize);

		// Ayni tarama, ama startOff'tan (modul-relative) baslar. Cagiran taraf
		// son hit'in 1 fazlasiyla tekrar cagirip butun adaylari gezer.
		uintptr_t FindSignatureFrom(const std::vector<uint8_t>& sig,
			uint64_t modBase, uint32_t modSize, uint32_t startOff);

		// RIP-relative cozumleme: instruction + opcodeLen + 4 + displacement
		uint64_t ResolveRIPRel(uint64_t instrAddr, int opcodeLen);

		// Genel RIP-relative cozumleme: displacement instrAddr + dispOffset'ta,
		// komutun toplam uzunlugu instrLen. ResolveRIPRel sadece "opcode
		// uzunlugu == disp offset" olan komutlar icin dogru calisir; cmp
		// byte ptr [rip+x], imm8 (80 3D xx xx xx xx xx) gibi komutlarda
		// opcode 2 bayt ama komut 7 bayttir ve ResolveRIPRel bir bayt geride
		// kalir. Bu fonksiyon ikisini ayri verir.
		uint64_t ResolveRIPRelAdv(uint64_t instrAddr, int dispOffset, int instrLen);

		std::string ReadProcessMemoryString(uint64_t ReadAddress, SIZE_T StringSize = 256);

		template <typename T, typename B>
		T Read(B ReadAddress)
		{
			T Read;
			ReadProcessMemoryImpl((uint64_t)ReadAddress, &Read, sizeof(T));
			return Read;
		}

		template <typename T, typename B>
		bool WriteMemory(B WriteAddress, T Value)
		{
			return WriteProcessMemoryImpl((uint64_t)WriteAddress, &Value, sizeof(T));
		}

		// Pattern Scanner - IDA style pattern (e.g., "48 83 EC 28 E8 ? ? ? ? 48 85 C0")
		inline std::vector<int> ParsePattern(const std::string& pattern)
		{
			std::vector<int> bytes;
			std::istringstream iss(pattern);
			std::string byte;

			while (iss >> byte)
			{
				if (byte == "?" || byte == "??")
				{
					bytes.push_back(-1); // Wildcard
				}
				else
				{
					bytes.push_back(std::stoi(byte, nullptr, 16));
				}
			}
			return bytes;
		}

		// Modulun gercek boyutunu MODULEINFO'dan alir.
		// Onceki sabit 0x3200000 degeri modulun sadece %49'unu tarardi;
		// FiveM_b3407_GTAProcess 0x6483000 (105 MB) boyutunda.
		inline size_t GetRealModuleSize(uint64_t moduleBase)
		{
			const HANDLE h = GetAttachedHandle();
			if (h)
			{
				HMODULE mods[1024];
				DWORD need = 0;
				if (EnumProcessModules(h, mods, sizeof(mods), &need))
				{
					const int cnt = (int)(need / sizeof(HMODULE));
					for (int i = 0; i < cnt; i++)
					{
						MODULEINFO mi{};
						if (!GetModuleInformation(h, mods[i], &mi, sizeof(mi))) continue;
						if ((uint64_t)mi.lpBaseOfDll == moduleBase)
							return (size_t)mi.SizeOfImage;
					}
				}
			}
			return 0;
		}

		inline uint64_t FindPattern(uint64_t moduleBase, size_t moduleSize, const std::string& pattern)
		{
			PatternScanLog::Log("=== Pattern Scan Started ===");
			PatternScanLog::Log("Module Base: 0x" + std::to_string(moduleBase));
			PatternScanLog::Log("Scan Size: " + std::to_string(moduleSize) + " bytes (" + std::to_string(moduleSize / 1024 / 1024) + " MB)");
			PatternScanLog::Log("Pattern: " + pattern);

			std::vector<int> patternBytes = ParsePattern(pattern);
			if (patternBytes.empty())
			{
				PatternScanLog::Log("ERROR: Pattern parsing failed - empty pattern");
				return 0;
			}

			const size_t patLen = patternBytes.size();
			PatternScanLog::Log("Pattern Length: " + std::to_string(patLen) + " bytes");

			// Chunk tasmasini onlemek icin her chunk pattern uzunlugunca
			// fazla taranir; boylece chunk sinirinda yarilan pattern de yakalanir.
			const size_t chunkSize = 0x100000; // 1 MB
			const size_t overlap = patLen + 16;
			std::vector<uint8_t> buffer(chunkSize + overlap);

			int chunksScanned = 0;
			int failedReads = 0;
			PatternScanLog::Log("Scanning in 1MB chunks with overlap...");

			for (size_t offset = 0; offset < moduleSize; )
			{
				const size_t readSize = (moduleSize - offset < chunkSize) ? (moduleSize - offset) : chunkSize;

				// Okuma basarisizsa 0 doner; o bolgeye bakma, say ve devam et.
				// (ReadProcessMemoryImpl hatada tamponu sifirlar)
				if (!ReadProcessMemoryImpl(moduleBase + offset, buffer.data(), readSize))
				{
					failedReads++;
					offset += readSize;
					continue;
				}
				chunksScanned++;

				if (readSize >= patLen)
				{
					const size_t last = readSize - patLen;
					for (size_t i = 0; i <= last; i++)
					{
						size_t j = 0;
						for (; j < patLen; j++)
						{
							if (patternBytes[j] != -1 && buffer[i + j] != patternBytes[j])
								break;
						}
						if (j == patLen)
						{
							const uint64_t foundAddress = moduleBase + offset + i;
							PatternScanLog::Log("SUCCESS: Pattern found!");
							PatternScanLog::Log("Offset from base: 0x" + std::to_string(offset + i));
							PatternScanLog::Log("Chunks scanned: " + std::to_string(chunksScanned));
							PatternScanLog::Log("=== Pattern Scan Completed ===");
							return foundAddress;
						}
					}
				}

				if (readSize <= overlap) break;          // son chunk, ilerleme yok
				offset += readSize - overlap;             // geriye overlap birak
			}

			PatternScanLog::Log("FAILED: Pattern not found after " + std::to_string(chunksScanned) +
				" chunks okundu, " + std::to_string(failedReads) + " okunamadi");
			PatternScanLog::Log("=== Pattern Scan Completed ===");
			return 0;
		}

		// Overload: modül boyutunu kendisi alir (sabit varsayim yok)
		inline uint64_t FindPattern(uint64_t moduleBase, const std::string& pattern)
		{
			size_t realSize = GetRealModuleSize(moduleBase);
			if (!realSize) realSize = 0x6483000; // FiveM gTAProcess fallback
			return FindPattern(moduleBase, realSize, pattern);
		}
	}
}