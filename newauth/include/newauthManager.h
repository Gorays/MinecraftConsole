#pragma once

#include "newauth.h"
#include <functional>
#include <mutex>
#include <atomic>
#include <string>
#include <vector>
#include <memory>
#include <condition_variable>

#ifndef XUSER_MAX_COUNT
#define XUSER_MAX_COUNT 4
#endif

class newauthManager {
public:
    enum class State {
        Idle,
        WaitingForCode,
        Authenticating,
        Success,
        Failed,
    };

    struct JavaAccountInfo {
        std::string username;
        std::string uuid;
        std::string tokenFile;
        bool        isOffline = false;
        std::string authProvider;
    };

    struct AuthSlot {
        std::shared_ptr<newauth::JavaAuthManager> auth;

        newauth::ElybyTokens       elybyTokens;
        newauth::JavaSession       session;
        std::atomic<int>          accountIndex{-1};
        mutable std::mutex        mutex;
        std::atomic<uint32_t>     generation{0};
        std::atomic<State>        state{State::Idle};
        mutable std::condition_variable cv;
        std::string               lastError;

        bool hasSession() const { return !session.uuid.empty(); }

        AuthSlot() : auth(std::make_shared<newauth::JavaAuthManager>()) {}
    };

    using DeviceCodeCb      = newauth::DeviceCodeCallback;
    using JavaCompleteCb    = std::function<void(bool, const newauth::JavaSession&, const std::string&)>;

    static newauthManager& Get();

    newauthManager(const newauthManager&) = delete;
    newauthManager& operator=(const newauthManager&) = delete;

    bool LoadJavaAccountIndex();
    bool SaveJavaAccountIndex() const;

    std::vector<JavaAccountInfo> GetJavaAccounts() const;

    const AuthSlot& GetSlot(int slot) const;

    bool SetAccountForSlot(int slot, int accountIndex);

    void ClearSlot(int slot);

    newauth::JavaSession GetSlotSession(int slot) const;

    bool IsSlotLoggedIn(int slot) const;

    bool IsTokenExpiringSoon(int slot) const;

    void RefreshSlot(int slot);

    bool WaitForSlotReady(int slot, int timeoutMs = 15000) const;

    bool IsAccountInUseByOtherSlot(int slot, int accountIndex) const;

    int  GetActiveJavaAccountIndex() const;
    bool SetActiveJavaAccount(int index) { return SetAccountForSlot(0, index); }
    newauth::JavaSession GetJavaSession() const;
    bool IsJavaLoggedIn() const;
    State GetState() const { return m_slots[0].state.load(); }
    State GetSlotState(int slot) const {
        if (slot < 0 || slot >= XUSER_MAX_COUNT) slot = 0;
        return m_slots[slot].state.load();
    }
    bool WaitForAuthReady(int timeoutMs = 15000) const { return WaitForSlotReady(0, timeoutMs); }

    void BeginAddJavaAccount(DeviceCodeCb onDeviceCode, JavaCompleteCb onComplete,
                             int timeoutSeconds = 300);

    using ElybyCompleteCb = std::function<void(bool ok, const newauth::JavaSession& session, const std::string& error)>;
    using Elyby2FACb = std::function<void()>;
    void BeginAddElybyAccount(const std::string& username, const std::string& password,
                              ElybyCompleteCb onComplete, Elyby2FACb on2FA = nullptr);

    int AddOfflineJavaAccount(const std::string& username);

    bool RemoveJavaAccount(int index);

    void TryRestoreActiveJavaAccount();

    std::string GetJavaDeviceCode() const;
    std::string GetJavaDirectUri()  const;
    std::string GetLastError() const;

    static constexpr const char* kJavaAccountsFile = "java_accounts.json";

private:
    newauthManager();
    ~newauthManager();

    std::string AllocTokenFile(const std::string& uuid) const;

    static newauth::JavaSession SynthesizeOfflineSession(const JavaAccountInfo& acct);

    std::shared_ptr<newauth::JavaAuthManager> ResetSlotAuth(AuthSlot& s);

    void RunElybyRefresh(int slot, uint32_t gen, const std::string& tokenFile,
                         bool failOpen, bool alwaysSaveIndex);

    AuthSlot m_slots[XUSER_MAX_COUNT];

    mutable std::mutex           m_accountsMutex;
    std::vector<JavaAccountInfo> m_javaAccounts;

    mutable std::mutex           m_deviceCodeMutex;
    std::string                  m_javaDeviceCode;
    std::string                  m_javaDirectUri;

    bool m_javaRestoreAttempted = false;
};
