// Alternative Auth implementation using WinHTTP (no external dependencies)
// Use this if you don't want to install libcurl

#include "Auth.hpp"
#include <sstream>
#include <fstream>
#include <thread>
#include <atomic>
#include <chrono>
#include <intrin.h>
#include <iphlpapi.h>
#include <comdef.h>
#include <Wbemidl.h>
#include <winhttp.h>

#pragma comment(lib, "wbemuuid.lib")
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "winhttp.lib")

using json = nlohmann::json;

namespace Auth
{
    // Son doğrulanan kullanıcı (ShowAuthDialog başarılıyken dolar)
    UserInfo g_UserInfo;
    bool g_Authed = false;

    std::string DisplayPlan()
    {
        if (g_Authed && !g_UserInfo.plan.empty())
            return g_UserInfo.plan;
        return "Offline";
    }

    static inline std::string TrimStr(std::string s)
    {
        while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ' || s.back() == '\t'))
            s.pop_back();
        size_t i = 0;
        while (i < s.size() && (s[i] == ' ' || s[i] == '\t'))
            ++i;
        return s.substr(i);
    }

    // auth_server.txt: host/port/https. Yoksa default ile oluşturulur.
    // VDS'ye taşınınca sadece bu dosya düzenlenir, rebuild gerekmez.
    ServerConfig LoadServerConfig()
    {
        ServerConfig cfg;
        bool needWrite = true;

        std::ifstream f("auth_server.txt");
        if (f.is_open())
        {
            needWrite = false;
            std::string line;
            while (std::getline(f, line))
            {
                line = TrimStr(line);
                if (line.empty() || line[0] == '#')
                    continue;
                size_t eq = line.find('=');
                if (eq == std::string::npos)
                    continue;
                std::string k = TrimStr(line.substr(0, eq));
                std::string v = TrimStr(line.substr(eq + 1));
                if (k == "host" && !v.empty()) cfg.host = v;
                else if (k == "port") { try { cfg.port = std::stoi(v); } catch (...) {} }
                else if (k == "https") cfg.https = (v == "1" || v == "true" || v == "yes");
            }
            f.close();
        }

        if (needWrite)
        {
            std::ofstream o("auth_server.txt");
            if (o.is_open())
            {
                o << "# HAINE auth server - VDS'ye tasininca burayi duzenle, rebuild gerekmez\n";
                o << "host=127.0.0.1\n";
                o << "port=3001\n";
                o << "https=0\n";
                o.close();
            }
        }

        if (cfg.port <= 0 || cfg.port > 65535)
            cfg.port = 3001;
        return cfg;
    }

    static bool ValidLicenseKey(const std::string& s)
    {
        if (s.size() < 6 || s.size() > 64)
            return false;
        for (char c : s)
        {
            bool ok = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') ||
                      (c >= 'a' && c <= 'z') || c == '-';
            if (!ok)
                return false;
        }
        return true;
    }

    static bool ValidDiscordId(const std::string& s)
    {
        if (s.size() < 17 || s.size() > 20)
            return false;
        for (char c : s)
            if (c < '0' || c > '9')
                return false;
        return true;
    }
    
    // Heartbeat thread kontrolü
    static std::atomic<bool> g_HeartbeatRunning(false);
    static std::thread g_HeartbeatThread;
    
    // WinHTTP Helper - HTTP POST request
    bool HttpPost(const std::string& host, int port, const std::string& path, const std::string& jsonData, std::string& response, bool useHttps = false)
    {
        HINTERNET hSession = NULL;
        HINTERNET hConnect = NULL;
        HINTERNET hRequest = NULL;
        bool success = false;
        
        try
        {
            // Session oluştur
            hSession = WinHttpOpen(
                L"HAINE/1.0",
                WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                WINHTTP_NO_PROXY_NAME,
                WINHTTP_NO_PROXY_BYPASS,
                0
            );
            
            if (!hSession) return false;
            
            // Connection oluştur
            std::wstring wHost(host.begin(), host.end());
            hConnect = WinHttpConnect(
                hSession,
                wHost.c_str(),
                port,
                0
            );
            
            if (!hConnect) goto cleanup;
            
            // Request oluştur
            std::wstring wPath(path.begin(), path.end());
            hRequest = WinHttpOpenRequest(
                hConnect,
                L"POST",
                wPath.c_str(),
                NULL,
                WINHTTP_NO_REFERER,
                WINHTTP_DEFAULT_ACCEPT_TYPES,
                useHttps ? WINHTTP_FLAG_SECURE : 0
            );
            
            if (!hRequest) goto cleanup;

            // Timeoutlar: server kapalıysa startup'ta takılıp kalmayalım
            {
                DWORD to = 8000;
                WinHttpSetOption(hRequest, WINHTTP_OPTION_CONNECT_TIMEOUT, &to, sizeof(to));
                WinHttpSetOption(hRequest, WINHTTP_OPTION_SEND_TIMEOUT, &to, sizeof(to));
                WinHttpSetOption(hRequest, WINHTTP_OPTION_RECEIVE_TIMEOUT, &to, sizeof(to));
            }
            
            // HTTPS için SSL hatalarını ignore et (self-signed cert için)
            if (useHttps)
            {
                DWORD dwFlags = SECURITY_FLAG_IGNORE_UNKNOWN_CA |
                               SECURITY_FLAG_IGNORE_CERT_WRONG_USAGE |
                               SECURITY_FLAG_IGNORE_CERT_CN_INVALID |
                               SECURITY_FLAG_IGNORE_CERT_DATE_INVALID;
                
                WinHttpSetOption(hRequest, WINHTTP_OPTION_SECURITY_FLAGS, &dwFlags, sizeof(dwFlags));
            }
            
            // Headers
            std::wstring headers = L"Content-Type: application/json\r\n";
            
            // Request gönder
            if (!WinHttpSendRequest(
                hRequest,
                headers.c_str(),
                -1,
                (LPVOID)jsonData.c_str(),
                jsonData.length(),
                jsonData.length(),
                0
            ))
            {
                goto cleanup;
            }
            
            // Response al
            if (!WinHttpReceiveResponse(hRequest, NULL))
                goto cleanup;
            
            // Response'u oku
            DWORD dwSize = 0;
            DWORD dwDownloaded = 0;
            std::string tempResponse;
            
            do
            {
                dwSize = 0;
                if (!WinHttpQueryDataAvailable(hRequest, &dwSize))
                    break;
                
                if (dwSize == 0)
                    break;
                
                char* buffer = new char[dwSize + 1];
                ZeroMemory(buffer, dwSize + 1);
                
                if (WinHttpReadData(hRequest, buffer, dwSize, &dwDownloaded))
                {
                    tempResponse.append(buffer, dwDownloaded);
                }
                
                delete[] buffer;
                
            } while (dwSize > 0);
            
            response = tempResponse;
            success = true;
        }
        catch (...)
        {
            success = false;
        }
        
    cleanup:
        if (hRequest) WinHttpCloseHandle(hRequest);
        if (hConnect) WinHttpCloseHandle(hConnect);
        if (hSession) WinHttpCloseHandle(hSession);
        
        return success;
    }
    
    // HWID oluşturma fonksiyonu (CPU + Motherboard + MAC)
    std::string GetHWID()
    {
        std::stringstream hwid;
        
        // CPU ID al
        int cpuInfo[4] = { 0 };
        __cpuid(cpuInfo, 0);
        hwid << std::hex << cpuInfo[1] << cpuInfo[3] << cpuInfo[2];
        
        // MAC Address al
        IP_ADAPTER_INFO adapterInfo[16];
        DWORD dwBufLen = sizeof(adapterInfo);
        DWORD dwStatus = GetAdaptersInfo(adapterInfo, &dwBufLen);
        
        if (dwStatus == ERROR_SUCCESS)
        {
            PIP_ADAPTER_INFO pAdapterInfo = adapterInfo;
            if (pAdapterInfo)
            {
                for (UINT i = 0; i < pAdapterInfo->AddressLength; i++)
                {
                    hwid << std::hex << (int)pAdapterInfo->Address[i];
                }
            }
        }
        
        // Motherboard Serial Number al (WMI)
        HRESULT hres;
        hres = CoInitializeEx(0, COINIT_MULTITHREADED);
        if (SUCCEEDED(hres))
        {
            hres = CoInitializeSecurity(
                NULL, -1, NULL, NULL,
                RPC_C_AUTHN_LEVEL_DEFAULT,
                RPC_C_IMP_LEVEL_IMPERSONATE,
                NULL, EOAC_NONE, NULL
            );
            
            if (SUCCEEDED(hres))
            {
                IWbemLocator* pLoc = NULL;
                hres = CoCreateInstance(CLSID_WbemLocator, 0, CLSCTX_INPROC_SERVER, IID_IWbemLocator, (LPVOID*)&pLoc);
                
                if (SUCCEEDED(hres))
                {
                    IWbemServices* pSvc = NULL;
                    hres = pLoc->ConnectServer(
                        _bstr_t(L"ROOT\\CIMV2"), NULL, NULL, 0, NULL, 0, 0, &pSvc
                    );
                    
                    if (SUCCEEDED(hres))
                    {
                        hres = CoSetProxyBlanket(
                            pSvc, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, NULL,
                            RPC_C_AUTHN_LEVEL_CALL, RPC_C_IMP_LEVEL_IMPERSONATE, NULL, EOAC_NONE
                        );
                        
                        if (SUCCEEDED(hres))
                        {
                            IEnumWbemClassObject* pEnumerator = NULL;
                            hres = pSvc->ExecQuery(
                                bstr_t("WQL"),
                                bstr_t("SELECT SerialNumber FROM Win32_BaseBoard"),
                                WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY,
                                NULL, &pEnumerator
                            );
                            
                            if (SUCCEEDED(hres))
                            {
                                IWbemClassObject* pclsObj = NULL;
                                ULONG uReturn = 0;
                                
                                while (pEnumerator)
                                {
                                    HRESULT hr = pEnumerator->Next(WBEM_INFINITE, 1, &pclsObj, &uReturn);
                                    if (0 == uReturn) break;
                                    
                                    VARIANT vtProp;
                                    hr = pclsObj->Get(L"SerialNumber", 0, &vtProp, 0, 0);
                                    if (SUCCEEDED(hr) && vtProp.vt == VT_BSTR)
                                    {
                                        _bstr_t serialNum(vtProp.bstrVal, false);
                                        hwid << (char*)serialNum;
                                    }
                                    VariantClear(&vtProp);
                                    pclsObj->Release();
                                }
                                pEnumerator->Release();
                            }
                        }
                        pSvc->Release();
                    }
                    pLoc->Release();
                }
            }
            CoUninitialize();
        }
        
        // Hash olarak döndür
        std::string hwidStr = hwid.str();
        std::hash<std::string> hasher;
        size_t hash = hasher(hwidStr);
        
        std::stringstream finalHwid;
        finalHwid << std::hex << hash;
        
        return finalHwid.str();
    }
    
    // Auth doğrulama (key ile)
    bool ValidateAuth(const std::string& hwid, const std::string& license_key, UserInfo& outUserInfo, std::string& outError)
    {
        try
        {
            ServerConfig cfg = LoadServerConfig();

            // JSON payload oluştur
            json payload;
            payload["hwid"] = hwid;
            payload["license_key"] = license_key;
            std::string jsonStr = payload.dump();
            
            // HTTP request
            std::string response;
            if (!HttpPost(cfg.host, cfg.port, "/api/hwid/validate-key", jsonStr, response, cfg.https))
            {
                outError = "Failed to connect to auth server (" + cfg.host + ":" + std::to_string(cfg.port) + ")";
                return false;
            }
            
            // Parse response
            json responseJson = json::parse(response);
            
            if (!responseJson["success"].get<bool>())
            {
                outError = responseJson.value("error", "Authentication failed");
                return false;
            }
            
            // User bilgilerini doldur (null-alan güvenli: DB'de boş kolonlar olabilir)
            if (responseJson.contains("user"))
            {
                json user = responseJson["user"];
                auto getStr = [](const json& j, const char* k, const std::string& dflt) -> std::string {
                    auto it = j.find(k);
                    if (it == j.end() || it->is_null() || !it->is_string())
                        return dflt;
                    return it->get<std::string>();
                };
                auto getI64 = [](const json& j, const char* k, int64_t dflt) -> int64_t {
                    auto it = j.find(k);
                    if (it == j.end() || it->is_null() || !it->is_number())
                        return dflt;
                    return it->get<int64_t>();
                };
                outUserInfo.discord_id = getStr(user, "discord_id", "");
                outUserInfo.discord_username = getStr(user, "discord_username", "Unknown");
                outUserInfo.discord_avatar = getStr(user, "discord_avatar", "");
                outUserInfo.plan = getStr(user, "plan", "Unknown");
                outUserInfo.expires_at = getStr(user, "expires_at", "Never");
                outUserInfo.remaining = getStr(user, "remaining", "N/A");
                outUserInfo.status = getStr(user, "status", "unknown");
                outUserInfo.remaining_ms = getI64(user, "remaining_ms", 0);
                outUserInfo.is_valid = true;
            }
            
            return true;
        }
        catch (const json::exception& e)
        {
            outError = "Failed to parse server response: " + std::string(e.what());
            return false;
        }
        catch (...)
        {
            outError = "Unknown error during authentication";
            return false;
        }
    }
    
    // Heartbeat gönder
    bool SendHeartbeat(const std::string& hwid, const std::string& license_key)
    {
        try
        {
            ServerConfig cfg = LoadServerConfig();

            json payload;
            payload["hwid"] = hwid;
            payload["license_key"] = license_key;
            std::string jsonStr = payload.dump();
            
            std::string response;
            if (!HttpPost(cfg.host, cfg.port, "/api/hwid/heartbeat-key", jsonStr, response, cfg.https))
                return false;
            
            json responseJson = json::parse(response);
            
            if (!responseJson["success"].get<bool>())
            {
                // License artık geçersiz
                MessageBoxA(NULL, 
                    "Your license is no longer valid. Application will close.", 
                    "License Error", MB_OK | MB_ICONERROR);
                exit(0);
                return false;
            }
            
            return true;
        }
        catch (...)
        {
            return false;
        }
    }
    
    // Heartbeat thread
    void HeartbeatThreadFunc(std::string hwid, std::string license_key)
    {
        while (g_HeartbeatRunning.load())
        {
            SendHeartbeat(hwid, license_key);
            
            // 60 saniye bekle
            for (int i = 0; i < 60 && g_HeartbeatRunning.load(); i++)
            {
                std::this_thread::sleep_for(std::chrono::seconds(1));
            }
        }
    }
    
    void StartHeartbeatThread(const std::string& hwid, const std::string& license_key)
    {
        if (g_HeartbeatRunning.load()) return;
        
        g_HeartbeatRunning.store(true);
        g_HeartbeatThread = std::thread(HeartbeatThreadFunc, hwid, license_key);
        g_HeartbeatThread.detach();
    }
    
    void StopHeartbeatThread()
    {
        g_HeartbeatRunning.store(false);
    }
    
    // ---- License Key giriş penceresi (ilk kurulumda bir kez sorulur) ----
    static HWND s_promptEdit = NULL;
    static std::string s_promptResult;
    static bool s_promptDone = false;
    static bool s_promptOk = false;

    static LRESULT CALLBACK PromptWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
    {
        switch (msg)
        {
        case WM_COMMAND:
            if (LOWORD(wp) == 1) { s_promptOk = true; s_promptDone = true; }
            else if (LOWORD(wp) == 2) { s_promptOk = false; s_promptDone = true; }
            break;
        case WM_CLOSE:
            s_promptOk = false;
            s_promptDone = true;
            break;
        }
        return DefWindowProcA(hwnd, msg, wp, lp);
    }

    // Modal License Key dialog. Geçerli key girilirse döndürür, iptalde "" döner.
    static std::string PromptLicenseKey()
    {
        const char* cls = "HAINEAuthPrompt";
        WNDCLASSA wc = {};
        wc.lpfnWndProc = PromptWndProc;
        wc.hInstance = GetModuleHandleA(NULL);
        wc.lpszClassName = cls;
        wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
        wc.hCursor = LoadCursorA(NULL, MAKEINTRESOURCEA(32512)); // IDC_ARROW
        RegisterClassA(&wc);

        int sw = GetSystemMetrics(SM_CXSCREEN);
        int sh = GetSystemMetrics(SM_CYSCREEN);
        HWND hwnd = CreateWindowExA(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
            cls, "HAINE - License Key",
            WS_POPUP | WS_CAPTION | WS_SYSMENU,
            (sw - 380) / 2, (sh - 170) / 2, 380, 170,
            NULL, NULL, GetModuleHandleA(NULL), NULL);
        if (!hwnd)
            return "";

        CreateWindowExA(0, "STATIC",
            "License Key:",
            WS_VISIBLE | WS_CHILD, 15, 12, 340, 20, hwnd, NULL, GetModuleHandleA(NULL), NULL);
        s_promptEdit = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "",
            WS_VISIBLE | WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL,
            15, 38, 335, 26, hwnd, NULL, GetModuleHandleA(NULL), NULL);
        SendMessageA(s_promptEdit, EM_SETLIMITTEXT, 64, 0);
        HWND okBtn = CreateWindowExA(0, "BUTTON", "OK",
            WS_VISIBLE | WS_CHILD | BS_DEFPUSHBUTTON,
            185, 78, 80, 28, hwnd, (HMENU)1, GetModuleHandleA(NULL), NULL);
        CreateWindowExA(0, "BUTTON", "Skip",
            WS_VISIBLE | WS_CHILD,
            272, 78, 80, 28, hwnd, (HMENU)2, GetModuleHandleA(NULL), NULL);
        (void)okBtn;

        HFONT font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
        SendMessageA(s_promptEdit, WM_SETFONT, (WPARAM)font, TRUE);

        ShowWindow(hwnd, SW_SHOW);
        SetForegroundWindow(hwnd);
        SetFocus(s_promptEdit);

        s_promptDone = false;
        s_promptOk = false;
        MSG m;
        while (!s_promptDone && IsWindow(hwnd))
        {
            while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE))
            {
                if (m.message == WM_QUIT)
                    break;
                TranslateMessage(&m);
                DispatchMessageA(&m);
            }
            if (s_promptDone)
                break;
            // Enter = OK, Esc = Skip
            if ((GetAsyncKeyState(VK_RETURN) & 1) && GetFocus() == s_promptEdit)
            {
                s_promptOk = true;
                s_promptDone = true;
            }
            if (GetAsyncKeyState(VK_ESCAPE) & 1)
            {
                s_promptOk = false;
                s_promptDone = true;
            }
            Sleep(10);
        }

        std::string out;
        if (s_promptOk && IsWindow(s_promptEdit))
        {
            char buf[96] = { 0 };
            GetWindowTextA(s_promptEdit, buf, sizeof(buf));
            out = TrimStr(buf);
            if (!ValidLicenseKey(out))
            {
                MessageBoxA(hwnd, "Invalid license key.", "HAINE", MB_OK | MB_ICONWARNING);
                out.clear();
            }
        }

        DestroyWindow(hwnd);
        UnregisterClassA(cls, GetModuleHandleA(NULL));
        s_promptEdit = NULL;
        return out;
    }

    static void EnterOfflineMode(UserInfo& outUserInfo, const std::string& licenseKey)
    {
        outUserInfo.discord_id = "";
        outUserInfo.discord_username = "Offline";
        outUserInfo.discord_avatar = "";
        outUserInfo.plan = "Offline";
        outUserInfo.expires_at = "N/A";
        outUserInfo.remaining = "N/A";
        outUserInfo.status = "offline";
        outUserInfo.remaining_ms = 0;
        outUserInfo.is_valid = false;
        g_UserInfo = outUserInfo;
        g_Authed = false;
    }

    // Auth dialog göster. Gevşek mod: server yoksa / key yoksa uyarıp
    // offline devam eder (false döner ama kapatmaz, caller devam eder).
    bool ShowAuthDialog(UserInfo& outUserInfo)
    {
        // HWID al
        std::string hwid = GetHWID();

        // License key'i dosyadan oku
        std::string licenseKey;
        {
            std::ifstream configFile("license_key.dat");
            if (configFile.is_open())
            {
                std::getline(configFile, licenseKey);
                configFile.close();
                licenseKey = TrimStr(licenseKey);
            }
        }

        // Dosyada yoksa / bozuksa bir kez sor
        if (!ValidLicenseKey(licenseKey))
        {
            licenseKey = PromptLicenseKey();
            if (ValidLicenseKey(licenseKey))
            {
                std::ofstream saveFile("license_key.dat");
                if (saveFile.is_open())
                {
                    saveFile << licenseKey;
                    saveFile.close();
                }
            }
        }

        // Hâlâ key yoksa -> offline devam
        if (!ValidLicenseKey(licenseKey))
        {
            MessageBoxA(NULL,
                "No license key set. Running in OFFLINE mode.\nStart the auth server and restart to log in.",
                "HAINE - Offline Mode", MB_OK | MB_ICONWARNING);
            EnterOfflineMode(outUserInfo, licenseKey);
            return false;
        }

        // Auth doğrulama yap
        std::string error;
        if (!ValidateAuth(hwid, licenseKey, outUserInfo, error))
        {
            MessageBoxA(NULL,
                ("License check failed, running OFFLINE.\n\n" + error).c_str(),
                "HAINE - Offline Mode", MB_OK | MB_ICONWARNING);
            EnterOfflineMode(outUserInfo, licenseKey);
            return false;
        }

        // Başarılı: kaydet + heartbeat başlat
        g_UserInfo = outUserInfo;
        g_Authed = true;

        {
            std::ofstream saveFile("license_key.dat");
            if (saveFile.is_open())
            {
                saveFile << licenseKey;
                saveFile.close();
            }
        }

        StartHeartbeatThread(hwid, licenseKey);

        return true;
    }
}
