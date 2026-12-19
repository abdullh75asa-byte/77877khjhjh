#include "Memory.hpp"
#include "../Render/kaanlar.h"

#ifdef INJECTED_MODE
#include "../Injector/InjectedMode.hpp"
#endif

// ============================================
// NT-API based memory operations (bypass user-mode hooks)
// ============================================
typedef LONG NTSTATUS_T;
typedef NTSTATUS_T(NTAPI* pNtReadVirtualMemory)(HANDLE, PVOID, PVOID, SIZE_T, PSIZE_T);
typedef NTSTATUS_T(NTAPI* pNtWriteVirtualMemory)(HANDLE, PVOID, PVOID, SIZE_T, PSIZE_T);
typedef NTSTATUS_T(NTAPI* pNtOpenProcess)(PHANDLE, ACCESS_MASK, PVOID, PVOID);

static pNtReadVirtualMemory  fnNtRead = nullptr;
static pNtWriteVirtualMemory fnNtWrite = nullptr;
static pNtOpenProcess        fnNtOpen = nullptr;
static bool ntApiResolved = false;

static void ResolveNtApi()
{
	if (ntApiResolved) return;
	ntApiResolved = true;
	HMODULE hNtdll = GetModuleHandleA("ntdll.dll");
	if (hNtdll)
	{
		fnNtRead = (pNtReadVirtualMemory)GetProcAddress(hNtdll, "NtReadVirtualMemory");
		fnNtWrite = (pNtWriteVirtualMemory)GetProcAddress(hNtdll, "NtWriteVirtualMemory");
		fnNtOpen = (pNtOpenProcess)GetProcAddress(hNtdll, "NtOpenProcess");
	}
}

struct TGetWindowHandleData
{
	DWORD Pid;
	std::wstring WindowName;
	HWND hWnd;
};

HANDLE AttachedProcessHandle;
DWORD AttachedProcessPid;

BOOL CALLBACK EnumWindowsCallback(HWND Handle, LPARAM lParam)
{
	TGetWindowHandleData& Data = *(TGetWindowHandleData*)lParam;

	if (Data.Pid == 0)
	{
		int Length = SafeCall(GetWindowTextLength)(Handle);
		if (Length == 0)
			return true;

		std::wstring Buffer(Length + 1, L'\0');
		SafeCall(GetWindowText)(Handle, &Buffer[0], Length + 1);

		if (Data.WindowName != Buffer)
			return true;

		Data.hWnd = Handle;
		return false;
	}
	else
	{
		DWORD Pid;
		SafeCall(GetWindowThreadProcessId)(Handle, &Pid);

		if (Data.Pid != Pid)
			return true;

		Data.hWnd = Handle;
		return false;
	}

	return true;
}

namespace M_base
{
	HWND mem::GetWindowHandleByPID(int Pid)
	{
		TGetWindowHandleData HandleData;
		HandleData.Pid = Pid;
		HandleData.WindowName = xorstr_(L"");
		HandleData.hWnd = NULL;

		SafeCall(EnumWindows)(EnumWindowsCallback, (LPARAM)&HandleData);
		return HandleData.hWnd;
	}

	HWND mem::GetWindowHandleByName(std::wstring WindowName)
	{
		TGetWindowHandleData HandleData;
		HandleData.Pid = 0;
		HandleData.WindowName = WindowName;
		HandleData.hWnd = NULL;

		SafeCall(EnumWindows)(EnumWindowsCallback, (LPARAM)&HandleData);
		return HandleData.hWnd;
	}

	DWORD mem::GetProcessPidByName(std::wstring ProcessName)
	{
#ifdef INJECTED_MODE
		return Injected::Pid();
#else
		HANDLE hSnapshot = SafeCall(CreateToolhelp32Snapshot)(TH32CS_SNAPPROCESS, 0);
		if (!hSnapshot || hSnapshot == INVALID_HANDLE_VALUE || hSnapshot == ((HANDLE)(LONG_PTR)ERROR_BAD_LENGTH))
			return 0;

		DWORD Pid;
		PROCESSENTRY32 ProcessEntry;
		ProcessEntry.dwSize = sizeof(ProcessEntry);
		if (SafeCall(Process32First)(hSnapshot, &ProcessEntry))
		{
			while (_wcsicmp(ProcessEntry.szExeFile, ProcessName.c_str()))
			{
				if (!SafeCall(Process32Next)(hSnapshot, &ProcessEntry))
				{
					SafeCall(CloseHandle)(hSnapshot);
					return 0;
				}
			}
			Pid = ProcessEntry.th32ProcessID;
		}
		else
		{
			SafeCall(CloseHandle)(hSnapshot);
			return 0;
		}

		SafeCall(CloseHandle)(hSnapshot);
		return Pid;
#endif
	}

	uint64_t mem::GetModuleBaseByName(DWORD Pid, std::wstring ModuleName)
	{
#ifdef INJECTED_MODE
		// PEB الخاص بنا — يعمل حتى لو لم يظهر موديولنا في Toolhelp
		uint64_t b = Injected::ModuleBaseByName(ModuleName.c_str());
		if (b) return b;
#endif
		HANDLE hSnapshot = SafeCall(CreateToolhelp32Snapshot)(TH32CS_SNAPMODULE, Pid);
		if (!hSnapshot || hSnapshot == INVALID_HANDLE_VALUE || hSnapshot == ((HANDLE)(LONG_PTR)ERROR_BAD_LENGTH))
			return 0;

		uint64_t ModuleBase;
		MODULEENTRY32 ModuleEntry;
		ModuleEntry.dwSize = sizeof(ModuleEntry);
		if (SafeCall(Module32First)(hSnapshot, &ModuleEntry))
		{
			while (_wcsicmp(ModuleEntry.szModule, ModuleName.c_str()))
			{
				if (!SafeCall(Module32Next)(hSnapshot, &ModuleEntry))
				{
					SafeCall(CloseHandle)(hSnapshot);
					return 0;
				}
			}
			ModuleBase = (uint64_t)ModuleEntry.modBaseAddr;
		}
		else
		{
			SafeCall(CloseHandle)(hSnapshot);
			return 0;
		}

		SafeCall(CloseHandle)(hSnapshot);
		return ModuleBase;
	}

	// -----------------------------------------------------------------
	//  فتح بأقل حقوق — PROCESS_ALL_ACCESS يترك بصمة أوسع
	// -----------------------------------------------------------------
	void mem::AttachProces(DWORD Pid)
	{
#ifdef INJECTED_MODE
		// لا OpenProcess ولا إغلاق: نحن داخل العملية
		AttachedProcessHandle = Injected::Process();
		AttachedProcessPid = Pid ? Pid : Injected::Pid();
		return;
#endif
		ResolveNtApi();

		const ACCESS_MASK access = 0x0008 | 0x0020 | 0x0008 | 0x0400;

		if (fnNtOpen)
		{
			struct { void* UniqueProcess; void* UniqueThread; } cid{ (void*)(uintptr_t)Pid, nullptr };
			unsigned char oa[48]{};
			*(unsigned short*)(oa + 0x00) = sizeof(oa);

			HANDLE h = nullptr;
			if (fnNtOpen(&h, access, oa, &cid) >= 0)
			{
				AttachedProcessHandle = h;
				AttachedProcessPid = Pid;
				return;
			}
		}

		AttachedProcessHandle = SafeCall(OpenProcess)(access, false, Pid);
		AttachedProcessPid = Pid;
	}

	HANDLE mem::GetAttachedHandle()
	{
		return AttachedProcessHandle;
	}

	void mem::DetachProcess()
	{
#ifdef INJECTED_MODE
		// GetCurrentProcess لا يُغلق
		AttachedProcessHandle = nullptr;
		AttachedProcessPid = 0x0;
		return;
#endif
		if (AttachedProcessHandle)
			SafeCall(CloseHandle)(AttachedProcessHandle);
		AttachedProcessHandle = nullptr;
		AttachedProcessPid = 0x0;
	}

	bool mem::ReadProcessMemoryImpl(uint64_t ReadAddress, LPVOID Read, SIZE_T Size)
	{
		if (!Read || Size == 0)
			return false;

#ifdef INJECTED_MODE
		// قراءة مباشرة — أسرع بمراحل من RPM على النفس
		__try
		{
			memcpy(Read, (void*)ReadAddress, Size);
			return true;
		}
		__except (EXCEPTION_EXECUTE_HANDLER)
		{
			memset(Read, 0, Size);
			return false;
		}
#else
		ResolveNtApi();

		if (AttachedProcessHandle && AttachedProcessPid)
		{
			if (fnNtRead && fnNtRead(AttachedProcessHandle, (PVOID)ReadAddress, Read, Size, nullptr) >= 0)
				return true;

			if (SafeCall(ReadProcessMemory)(AttachedProcessHandle, (LPVOID)ReadAddress, Read, Size, NULL))
				return true;
		}

		memset(Read, 0, Size);
		return false;
#endif
	}

	// ============================================
	//  Imza tabanli kesif - build listesinden bagimsiz
	// ============================================
	uintptr_t mem::FindSignatureFrom(const std::vector<uint8_t>& sig,
		uint64_t modBase, uint32_t modSize, uint32_t startOff)
	{
		if (!modBase || modSize == 0 || sig.empty())
			return 0;
		if (startOff >= modSize)
			return 0;

		const uint32_t CHUNK = 0x40000;
		const uint32_t OVER = 64;
		std::vector<uint8_t> buf(CHUNK + OVER);

		const uint32_t firstOff = startOff & ~(CHUNK - 1);

		for (uint32_t off = firstOff; off + CHUNK < modSize; off += CHUNK)
		{
			const uint32_t want = (off + CHUNK + OVER > modSize)
				? (modSize - off) : (CHUNK + OVER);

			if (!ReadProcessMemoryImpl(modBase + off, buf.data(), want))
				continue;
			if (want < sig.size())
				continue;

			const size_t last = want - sig.size();
			for (size_t i = 0; i <= last; i++)
			{
				if ((uint32_t)(off + i) < startOff)
					continue;

				bool ok = true;
				for (size_t j = 0; j < sig.size(); j++)
				{
					if (sig[j] == 0x00) continue;
					if (buf[i + j] != sig[j]) { ok = false; break; }
				}
				if (ok) return modBase + off + i;
			}
		}
		return 0;
	}

	uintptr_t mem::FindSignature(const std::vector<uint8_t>& sig,
		uint64_t modBase, uint32_t modSize)
	{
		return mem::FindSignatureFrom(sig, modBase, modSize, 0);
	}

	uint64_t mem::ResolveRIPRel(uint64_t instrAddr, int opcodeLen)
	{
		if (!instrAddr) return 0;
		int32_t disp = 0;
		if (!ReadProcessMemoryImpl(instrAddr + opcodeLen, &disp, 4))
			return 0;
		return instrAddr + opcodeLen + 4 + disp;
	}

	uint64_t mem::ResolveRIPRelAdv(uint64_t instrAddr, int dispOffset, int instrLen)
	{
		if (!instrAddr) return 0;
		int32_t disp = 0;
		if (!ReadProcessMemoryImpl(instrAddr + dispOffset, &disp, 4))
			return 0;
		return instrAddr + instrLen + disp;
	}

	bool mem::WriteProcessMemoryImpl(uint64_t WriteAddress, LPVOID Value, SIZE_T Size)
	{
#ifdef INJECTED_MODE
		if (!Value || !Size) return false;

		DWORD old = 0;
		if (!VirtualProtect((void*)WriteAddress, Size, PAGE_EXECUTE_READWRITE, &old))
			return false;

		__try { memcpy((void*)WriteAddress, Value, Size); }
		__except (EXCEPTION_EXECUTE_HANDLER)
		{
			VirtualProtect((void*)WriteAddress, Size, old, &old);
			return false;
		}

		VirtualProtect((void*)WriteAddress, Size, old, &old);
		return true;
#else
		ResolveNtApi();

		if (AttachedProcessHandle && AttachedProcessPid)
		{
			if (fnNtWrite && fnNtWrite(AttachedProcessHandle, (PVOID)WriteAddress, Value, Size, nullptr) >= 0)
				return true;

			if (SafeCall(WriteProcessMemory)(AttachedProcessHandle, (LPVOID)WriteAddress, Value, Size, NULL))
				return true;
		}
		return false;
#endif
	}

	std::string mem::ReadProcessMemoryString(uint64_t ReadAddress, SIZE_T StringSize)
	{
		const int BufferSize = 256;
		char Buffer[BufferSize];
		int BytesRead = 0;

		while (BytesRead < BufferSize && BytesRead < StringSize)
		{
			char Character;
			ReadProcessMemoryImpl((uint64_t)ReadAddress + BytesRead, &Character, sizeof(char));
			Buffer[BytesRead] = Character;

			if (Character == '\0')
				break;
			BytesRead++;
		}

		return std::string(Buffer);
	}
}