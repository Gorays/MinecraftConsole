#pragma once

#include <string>
#include <functional>
#include <cstdint>
#include <memory>
#include <vector>

namespace newauth {

enum class AuthErrorCode {
    None = 0,
    NetworkTimeout,
    NetworkError,
    HttpError,
    InvalidCredentials,
    TokenExpired,
    ServerUnavailable,
    RateLimited,
    ProfileNotOwned,
    Cancelled,
    InternalError,
};

struct AuthError {
    AuthErrorCode code = AuthErrorCode::None;
    std::string   message;
    int           httpStatus = 0;

    bool ok() const { return code == AuthErrorCode::None; }
    explicit operator bool() const { return !ok(); }
};

static constexpr const char* JAVA_CLIENT_ID       = "00000000402b5328";

static constexpr const char* MSA_SCOPE             = "service::user.auth.xboxlive.com::MBI_SSL";

struct DeviceCodeInfo {
    std::string userCode;
    std::string verificationUri;
    std::string directUri;
    std::string deviceCode;
    int64_t     expiresMs;
    int64_t     intervalMs;
};

using DeviceCodeCallback = std::function<void(const DeviceCodeInfo&)>;

struct JavaSession {
    std::string username;
    std::string uuid;
    std::string accessToken;
    int64_t     expireMs;
};

class JavaAuthManager {
public:
    JavaAuthManager();
    ~JavaAuthManager();

    JavaAuthManager(const JavaAuthManager&) = delete;
    JavaAuthManager& operator=(const JavaAuthManager&) = delete;

    bool Login(DeviceCodeCallback onDeviceCode,
               JavaSession& outSession,
               std::string& error,
               int timeoutSeconds = 300);

    bool Refresh(JavaSession& outSession, std::string& error);

    bool IsLoggedIn() const;
    void Logout();

    void RequestCancel();

    bool SaveTokens(const std::string& filePath) const;
    bool LoadTokens(const std::string& filePath);

    std::string SerializeTokens() const;
    bool DeserializeTokens(const std::string& json);

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

struct ElybyTokens {
    std::string accessToken;
    std::string clientToken;
    std::string uuid;
    std::string username;
};

bool ElybyLogin(const std::string& username, const std::string& password,
                ElybyTokens& outTokens, std::string& error);

bool ElybyRefresh(ElybyTokens& tokens, std::string& error);

bool ElybyValidate(const std::string& accessToken, std::string& error);

bool ElybyLoadTokens(const std::string& path, ElybyTokens& out);
bool ElybySaveTokens(const std::string& path, const ElybyTokens& tokens);

std::string ElybySerializeTokens(const ElybyTokens& tokens);
bool ElybyDeserializeTokens(const std::string& json, ElybyTokens& out);

std::string MakeSkinKey(const std::string& uuid);

std::string UndashUuid(const std::string& dashed);

std::string DashUuid(const std::string& undashed);

std::string GenerateOfflineUuid(const std::string& username);

struct Uuid128 {
    uint64_t hi = 0;
    uint64_t lo = 0;
    bool isValid() const { return hi != 0 || lo != 0; }
};
Uuid128 ParseUuid128(const std::string& dashed);

bool JoinServer(const std::string& accessToken,
                const std::string& undashedUuid,
                const std::string& serverId,
                std::string& error);

struct HasJoinedResult {
    bool        success = false;
    AuthError   error;
    std::string username;
    std::string uuid;
    std::string skinUrl;
    std::string capeUrl;
};

HasJoinedResult HasJoined(const std::string& username,
                          const std::string& serverId,
                          std::string& error);

std::vector<uint8_t> FetchSkinPng(const std::string& url, std::string& error);

std::string FetchProfileSkinUrl(const std::string& uuid, std::string& error);

std::vector<uint8_t> FetchSkinPngRaw(const std::string& url, std::string& error);

bool ElybyJoinServer(const std::string& accessToken,
                     const std::string& undashedUuid,
                     const std::string& serverId,
                     std::string& error);

HasJoinedResult ElybyHasJoined(const std::string& username,
                                const std::string& serverId,
                                std::string& error);

std::string ElybyFetchProfileSkinUrl(const std::string& uuid, std::string& error);

std::string MakeElybySkinKey(const std::string& uuid);

static constexpr size_t kMaxSkinBytes = 32768;

bool ValidateSkinPng(const uint8_t* data, size_t size);

}
