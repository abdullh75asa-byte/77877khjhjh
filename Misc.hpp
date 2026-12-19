#pragma once
#include <Windows.h>
#include <string>

typedef LONG NTSTATUS, * PNTSTATUS;
typedef NTSTATUS(WINAPI* RtlGetVersionPtr)(PRTL_OSVERSIONINFOW);

namespace M_base
{
	namespace Misc
	{
		int RandomInt(int Lower = -100, int Max = 100);
		std::wstring RandomString(size_t Length = 12);
		std::string Wstring2String(std::wstring Input);
		std::wstring String2WString(std::string Input);
       
		void InitializeConsole();
		void ShutDownConsole();
		std::string DownloadServerInfo(std::wstring IP, int PORT);
		// Generic GET against the FiveM server HTTP (players.json, info.json, ...).
		std::string DownloadServerFile(std::wstring IP, int PORT, const std::wstring& Path);
		// GET without following redirects; returns the Location header ("" if none).
		// Used to resolve cfx.re/join links to the real server address.
		std::string ResolveHttpRedirect(std::wstring Url);
		//bool GetServerIDFromHeaders(const std::wstring& IP, int PORT);
		//std::string GetServerInfoFromID();
		//std::string DownloadServerInfoFromUrl(const std::string& url);
	}
}