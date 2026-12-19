#pragma once

#include <string>
#include <Windows.h>
#include "nlohmann/json.hpp"

namespace Auth
{
    struct UserInfo
    {
        std::string discord_id;
        std::string discord_username;
        std::string discord_avatar;
        std::string plan;
        std::string expires_at;
        std::string remaining;
        std::string status;
        int64_t remaining_ms;
        bool is_valid;
    };

    // HWID alma fonksiyonu
    std::string GetHWID();
    
    // Discord ID alma fonksiyonu (kullanıcıdan input alınacak)
    std::string GetDiscordID();
    
    // Auth server'a doğrulama isteği gönder (key ile)
    bool ValidateAuth(const std::string& hwid, const std::string& license_key, UserInfo& outUserInfo, std::string& outError);
    
    // Heartbeat gönder (her 60 saniyede bir)
    bool SendHeartbeat(const std::string& hwid, const std::string& license_key);
    
    // Auth dialog göster ve doğrulama yap
    bool ShowAuthDialog(UserInfo& outUserInfo);
    
    // Heartbeat thread başlat
    void StartHeartbeatThread(const std::string& hwid, const std::string& license_key);
    
    // Heartbeat thread durdur
    void StopHeartbeatThread();

    // ---- Mxstafa Auth bağlantısı ----
    struct ServerConfig
    {
        std::string host = "127.0.0.1";
        int port = 3001;
        bool https = false;
    };

    // auth_server.txt dosyasından okur (yoksa default ile oluşturur).
    // VDS'ye taşınınca rebuild gerekmez, bu dosya yeterli.
    ServerConfig LoadServerConfig();

    // Son doğrulanan kullanıcı (sadece g_Authed true iken geçerli)
    extern UserInfo g_UserInfo;
    extern bool g_Authed;

    // Menüde gösterilecek plan yazısı (authed değilse "Offline")
    std::string DisplayPlan();
}
