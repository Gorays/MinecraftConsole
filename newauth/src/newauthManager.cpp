#define _CRT_SECURE_NO_WARNINGS
#include "../include/newauthManager.h"
#include "newauthInternal.h"
#include "newauthDb.h"
#include <cstdio>
#include <sstream>
#include <fstream>
#include <chrono>
#include <thread>
#ifdef _WIN32
#include <Windows.h>
#endif
static void AuthLogImpl(const char* fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
#ifdef _WIN32
    OutputDebugStringA(buf);
#endif
    FILE* f = _fsopen("newauth_debug.log", "a", _SH_DENYWR);
    if (f) { fputs(buf, f); fclose(f); }
}
#define AUTH_LOG(msg, ...) AuthLogImpl("[newauth] " msg "\n", ##__VA_ARGS__)

using namespace newauth;

newauthManager& newauthManager::Get() {
    static newauthManager instance;
    return instance;
}

newauthManager::newauthManager() = default;

newauthManager::~newauthManager() {
    for (int i = 0; i < XUSER_MAX_COUNT; ++i) {
        ++m_slots[i].generation;
        if (m_slots[i].auth)
            m_slots[i].auth->RequestCancel();
    }
}

std::shared_ptr<newauth::JavaAuthManager> newauthManager::ResetSlotAuth(AuthSlot& s) {
    if (s.auth)
        s.auth->RequestCancel();

    auto fresh = std::make_shared<newauth::JavaAuthManager>();
    s.auth = fresh;
    return fresh;
}

newauth::JavaSession newauthManager::SynthesizeOfflineSession(const JavaAccountInfo& acct) {
    newauth::JavaSession s;
    s.username    = acct.username;
    s.uuid        = acct.uuid;
    s.accessToken = "";
    s.expireMs    = 0;
    return s;
}

bool newauthManager::LoadJavaAccountIndex() {
    auto& db = AuthDb::Get();
    if (!db.Open()) {
        AUTH_LOG("LoadJavaAccountIndex: DB open failed");
        return false;
    }

    db.MigrateFromJson(kJavaAccountsFile);

    int activeIndex = -1;
    std::vector<AccountRow> rows;
    if (!db.LoadAccounts(activeIndex, rows)) {
        AUTH_LOG("LoadJavaAccountIndex: DB LoadAccounts failed");
        return false;
    }

    std::lock_guard<std::mutex> lock(m_accountsMutex);
    m_javaAccounts.clear();

    for (auto& row : rows) {
        JavaAccountInfo info;
        info.username     = row.username;
        info.uuid         = row.uuid;
        info.tokenFile    = row.tokenKey;
        info.isOffline    = row.isOffline;
        info.authProvider = row.authProvider;
        if (info.authProvider.empty())
            info.authProvider = info.isOffline ? "offline" : "mojang";
        if (!info.tokenFile.empty() || info.isOffline)
            m_javaAccounts.push_back(std::move(info));
    }

    if (activeIndex >= 0 && activeIndex < (int)m_javaAccounts.size())
        m_slots[0].accountIndex = activeIndex;
    else
        m_slots[0].accountIndex = m_javaAccounts.empty() ? -1 : 0;

    AUTH_LOG("LoadJavaAccountIndex: loaded %d accounts, active=%d",
             (int)m_javaAccounts.size(), m_slots[0].accountIndex.load());
    return true;
}

bool newauthManager::SaveJavaAccountIndex() const {
    std::lock_guard<std::mutex> lock(m_accountsMutex);

    std::vector<AccountRow> rows;
    for (auto& a : m_javaAccounts) {
        AccountRow row;
        row.username     = a.username;
        row.uuid         = a.uuid;
        row.tokenKey     = a.tokenFile;
        row.isOffline    = a.isOffline;
        row.authProvider = a.authProvider.empty() ? "mojang" : a.authProvider;
        rows.push_back(std::move(row));
    }

    int activeIndex = m_slots[0].accountIndex.load();
    if (!AuthDb::Get().SaveAccounts(activeIndex, rows)) {
        AUTH_LOG("SaveJavaAccountIndex: DB SaveAccounts failed");
        return false;
    }

    AUTH_LOG("SaveJavaAccountIndex: saved %d accounts, active=%d",
             (int)m_javaAccounts.size(), activeIndex);
    return true;
}

std::vector<newauthManager::JavaAccountInfo> newauthManager::GetJavaAccounts() const {
    std::lock_guard<std::mutex> lock(m_accountsMutex);
    return m_javaAccounts;
}

std::string newauthManager::AllocTokenFile(const std::string& uuid) const {
    if (!uuid.empty())
        return uuid + ".json";
    for (int i = 0; ; ++i) {
        char buf[64];
        snprintf(buf, sizeof(buf), "java_auth_%d.json", i);
        std::string name(buf);
        bool taken = false;
        for (auto& a : m_javaAccounts) {
            if (a.tokenFile == name) { taken = true; break; }
        }
        if (!taken) return name;
    }
}

const newauthManager::AuthSlot& newauthManager::GetSlot(int slot) const {
    if (slot < 0 || slot >= XUSER_MAX_COUNT) slot = 0;
    return m_slots[slot];
}

newauth::JavaSession newauthManager::GetSlotSession(int slot) const {
    if (slot < 0 || slot >= XUSER_MAX_COUNT) slot = 0;
    auto& s = m_slots[slot];

    {
        std::lock_guard<std::mutex> alock(m_accountsMutex);
        if (s.accountIndex >= 0 && s.accountIndex < (int)m_javaAccounts.size()
            && m_javaAccounts[s.accountIndex].isOffline)
            return SynthesizeOfflineSession(m_javaAccounts[s.accountIndex]);
    }
    std::lock_guard<std::mutex> lock(s.mutex);
    return s.session;
}

bool newauthManager::IsSlotLoggedIn(int slot) const {
    if (slot < 0 || slot >= XUSER_MAX_COUNT) return false;
    auto& s = m_slots[slot];

    {
        std::lock_guard<std::mutex> alock(m_accountsMutex);
        if (s.accountIndex >= 0 && s.accountIndex < (int)m_javaAccounts.size()) {
            if (m_javaAccounts[s.accountIndex].isOffline)
                return true;
            if (m_javaAccounts[s.accountIndex].authProvider == "elyby") {
                std::lock_guard<std::mutex> slock(s.mutex);
                return !s.elybyTokens.accessToken.empty();
            }
        }
    }

    return s.auth && s.auth->IsLoggedIn();
}

bool newauthManager::IsTokenExpiringSoon(int slot) const {
    if (slot < 0 || slot >= XUSER_MAX_COUNT) return false;
    auto& s = m_slots[slot];
    std::lock_guard<std::mutex> lock(s.mutex);
    if (s.session.expireMs <= 0) return false;
    return NowMs() > s.session.expireMs - 60000;
}

bool newauthManager::IsAccountInUseByOtherSlot(int slot, int accountIndex) const {
    std::lock_guard<std::mutex> alock(m_accountsMutex);
    if (accountIndex < 0 || accountIndex >= (int)m_javaAccounts.size()) return false;

    for (int i = 0; i < XUSER_MAX_COUNT; ++i) {
        if (i == slot) continue;
        if (m_slots[i].accountIndex == accountIndex) return true;
    }
    return false;
}

void newauthManager::RunElybyRefresh(int slot, uint32_t gen, const std::string& tokenFile,
                                     bool failOpen, bool alwaysSaveIndex) {
    auto& s = m_slots[slot];
    std::string error;
    newauth::ElybyTokens tokens;
    {
        std::lock_guard<std::mutex> lock(s.mutex);
        tokens = s.elybyTokens;
    }
    bool ok = newauth::ElybyRefresh(tokens, error);
    if (s.generation != gen) return;

    {
        std::lock_guard<std::mutex> lock(s.mutex);
        if (ok) {
            s.elybyTokens = tokens;
            s.session.username    = tokens.username;
            s.session.uuid        = newauth::DashUuid(tokens.uuid);
            s.session.accessToken = tokens.accessToken;
            s.lastError.clear();
            s.state = State::Success;
        } else {
            s.lastError = error;
            s.state = failOpen ? State::Success : State::Failed;
        }
        s.cv.notify_all();
    }
    if (ok) {
        if (!tokenFile.empty())
            AuthDb::Get().SaveTokenBlob(tokenFile, newauth::ElybySerializeTokens(tokens));
        {
            std::lock_guard<std::mutex> alock(m_accountsMutex);
            if (s.accountIndex >= 0 && s.accountIndex < (int)m_javaAccounts.size()) {
                m_javaAccounts[s.accountIndex].username = tokens.username;
                m_javaAccounts[s.accountIndex].uuid = newauth::DashUuid(tokens.uuid);
            }
        }
    }
    if (ok || alwaysSaveIndex)
        SaveJavaAccountIndex();
}

void newauthManager::RefreshSlot(int slot) {
    if (slot < 0 || slot >= XUSER_MAX_COUNT) return;
    auto& s = m_slots[slot];

    std::string provider;
    std::string elyTokenFile;
    {
        std::lock_guard<std::mutex> alock(m_accountsMutex);
        if (s.accountIndex >= 0 && s.accountIndex < (int)m_javaAccounts.size()) {
            provider = m_javaAccounts[s.accountIndex].authProvider;
            elyTokenFile = m_javaAccounts[s.accountIndex].tokenFile;
        }
    }

    if (provider == "elyby") {
        uint32_t gen = ++s.generation;
        {
            std::lock_guard<std::mutex> lock(s.mutex);
            s.state = State::Authenticating;
            s.cv.notify_all();
        }
        std::thread([this, slot, gen, elyTokenFile]() {
            RunElybyRefresh(slot, gen, elyTokenFile, /*failOpen=*/false, /*alwaysSaveIndex=*/false);
        }).detach();
        return;
    }

    uint32_t gen = ++s.generation;

    auto authCopy = s.auth;

    {
        std::lock_guard<std::mutex> lock(s.mutex);
        s.state = State::Authenticating;
        s.cv.notify_all();
    }

    std::thread([this, slot, gen, authCopy]() {
        auto& s = m_slots[slot];
        std::string error;
        newauth::JavaSession session;
        bool ok = false;
        try {
            ok = authCopy->Refresh(session, error);
        } catch (const std::exception& ex) {
            error = std::string("RefreshSlot network error: ") + ex.what();
        } catch (...) {
            error = "RefreshSlot unknown error";
        }

        if (s.generation != gen) {
            AUTH_LOG("RefreshSlot(%d): generation mismatch (%u vs %u), discarding",
                     slot, gen, s.generation.load());
            return;
        }

        std::string tokenFile;
        {
            std::lock_guard<std::mutex> lock(s.mutex);
            if (ok) {
                s.session = session;
                s.lastError.clear();
                s.state = State::Success;
            } else {
                s.lastError = error;
                s.state = State::Failed;
            }
            s.cv.notify_all();
        }

        if (ok) {
            std::lock_guard<std::mutex> alock(m_accountsMutex);
            if (s.accountIndex >= 0 && s.accountIndex < (int)m_javaAccounts.size()) {
                m_javaAccounts[s.accountIndex].username = session.username;
                m_javaAccounts[s.accountIndex].uuid     = session.uuid;
                tokenFile = m_javaAccounts[s.accountIndex].tokenFile;
            }
        }

        AUTH_LOG("RefreshSlot(%d): ok=%d, username='%s', error='%s'",
                 slot, (int)ok, ok ? session.username.c_str() : "", error.c_str());

        if (ok && !tokenFile.empty()) {
            AuthDb::Get().SaveTokenBlob(tokenFile, authCopy->SerializeTokens());
            SaveJavaAccountIndex();
        }
    }).detach();
}

bool newauthManager::SetAccountForSlot(int slot, int accountIndex) {
    if (slot < 0 || slot >= XUSER_MAX_COUNT) return false;
    auto& s = m_slots[slot];

    bool isOffline = false;
    bool isElyby = false;
    std::string tokenFile;
    {
        std::lock_guard<std::mutex> alock(m_accountsMutex);
        if (accountIndex < 0 || accountIndex >= (int)m_javaAccounts.size()) return false;
        isOffline = m_javaAccounts[accountIndex].isOffline;
        isElyby   = (m_javaAccounts[accountIndex].authProvider == "elyby");
        tokenFile = m_javaAccounts[accountIndex].tokenFile;
    }

    uint32_t gen = ++s.generation;

    if (isOffline) {
        newauth::JavaSession offlineSession;
        std::string offlineName;
        {
            std::lock_guard<std::mutex> alock(m_accountsMutex);
            offlineSession = SynthesizeOfflineSession(m_javaAccounts[accountIndex]);
            offlineName = m_javaAccounts[accountIndex].username;
        }
        {
            std::lock_guard<std::mutex> lock(s.mutex);
            s.accountIndex = accountIndex;
            s.session = offlineSession;
            s.state = State::Success;
            s.cv.notify_all();
        }
        AUTH_LOG("SetAccountForSlot(%d): switched to offline account %d '%s'",
                 slot, accountIndex, offlineName.c_str());
        (void)gen;
    } else if (isElyby) {
        {
            std::lock_guard<std::mutex> lock(s.mutex);
            s.accountIndex = accountIndex;
        }

        AUTH_LOG("SetAccountForSlot(%d): switching to elyby account %d, tokenFile='%s'",
                 slot, accountIndex, tokenFile.c_str());

        newauth::ElybyTokens elyTokens;
        {
            std::string blob = AuthDb::Get().LoadTokenBlob(tokenFile);
            if (blob.empty() || !newauth::ElybyDeserializeTokens(blob, elyTokens)) {
                AUTH_LOG("SetAccountForSlot(%d): ElybyLoadTokens from DB failed", slot);
                std::lock_guard<std::mutex> lock(s.mutex);
                s.state = State::Failed;
                s.cv.notify_all();
                return false;
            }
        }

        {
            std::lock_guard<std::mutex> lock(s.mutex);
            s.elybyTokens = elyTokens;
            s.session.username    = elyTokens.username;
            s.session.uuid        = newauth::DashUuid(elyTokens.uuid);
            s.session.accessToken = elyTokens.accessToken;
            s.session.expireMs    = 0;
            s.state = State::Authenticating;
            s.cv.notify_all();
        }

        uint32_t elyGen = ++s.generation;
        std::thread([this, slot, elyGen, tokenFile]() {
            RunElybyRefresh(slot, elyGen, tokenFile, /*failOpen=*/true, /*alwaysSaveIndex=*/true);
        }).detach();
    } else {
        {
            std::lock_guard<std::mutex> lock(s.mutex);
            s.accountIndex = accountIndex;
        }

        AUTH_LOG("SetAccountForSlot(%d): switching to online account %d, tokenFile='%s'",
                 slot, accountIndex, tokenFile.c_str());

        auto freshAuth = ResetSlotAuth(s);

        {
            std::string blob = AuthDb::Get().LoadTokenBlob(tokenFile);
            if (blob.empty() || !freshAuth->DeserializeTokens(blob)) {
                AUTH_LOG("SetAccountForSlot(%d): LoadTokens from DB failed", slot);
                std::lock_guard<std::mutex> lock(s.mutex);
                s.state = State::Failed;
                s.cv.notify_all();
                return false;
            }
        }

        RefreshSlot(slot);
    }

    SaveJavaAccountIndex();
    return true;
}

void newauthManager::ClearSlot(int slot) {
    if (slot < 0 || slot >= XUSER_MAX_COUNT) return;
    auto& s = m_slots[slot];

    ++s.generation;

    ResetSlotAuth(s);

    std::lock_guard<std::mutex> lock(s.mutex);
    s.session = {};
    s.accountIndex = -1;
    s.state = State::Idle;
    s.lastError.clear();
    s.cv.notify_all();
}

bool newauthManager::WaitForSlotReady(int slot, int timeoutMs) const {
    if (slot < 0 || slot >= XUSER_MAX_COUNT) return false;
    auto& s = m_slots[slot];
    std::unique_lock<std::mutex> lock(s.mutex);
    bool ok = s.cv.wait_for(lock, std::chrono::milliseconds(timeoutMs), [&] {
        State st = s.state.load();
        return st != State::Authenticating && st != State::WaitingForCode;
    });
    return ok && (s.state == State::Success);
}

int newauthManager::GetActiveJavaAccountIndex() const {
    return m_slots[0].accountIndex;
}

newauth::JavaSession newauthManager::GetJavaSession() const {
    return GetSlotSession(0);
}

bool newauthManager::IsJavaLoggedIn() const {
    return IsSlotLoggedIn(0);
}

int newauthManager::AddOfflineJavaAccount(const std::string& username) {
    if (username.empty()) return -1;

    std::string uuid = newauth::GenerateOfflineUuid(username);
    if (uuid.empty()) return -1;

    std::lock_guard<std::mutex> alock(m_accountsMutex);

    for (int i = 0; i < (int)m_javaAccounts.size(); ++i) {
        if (m_javaAccounts[i].uuid == uuid) {
            m_javaAccounts[i].username = username;

            {
                std::lock_guard<std::mutex> lock(m_slots[0].mutex);
                m_slots[0].accountIndex = i;
                m_slots[0].session = SynthesizeOfflineSession(m_javaAccounts[i]);
                m_slots[0].state = State::Success;
                m_slots[0].cv.notify_all();
            }

            AUTH_LOG("AddOfflineJavaAccount: updated existing offline account idx=%d '%s'",
                     i, username.c_str());
            return i;
        }
    }

    JavaAccountInfo info;
    info.username     = username;
    info.uuid         = uuid;
    info.tokenFile    = "";
    info.isOffline    = true;
    info.authProvider = "offline";
    m_javaAccounts.push_back(std::move(info));
    int idx = (int)m_javaAccounts.size() - 1;

    {
        std::lock_guard<std::mutex> lock(m_slots[0].mutex);
        m_slots[0].accountIndex = idx;
        m_slots[0].session = SynthesizeOfflineSession(m_javaAccounts[idx]);
        m_slots[0].state = State::Success;
        m_slots[0].cv.notify_all();
    }

    AUTH_LOG("AddOfflineJavaAccount: added new offline account idx=%d '%s' uuid='%s'",
             idx, username.c_str(), uuid.c_str());
    return idx;
}

void newauthManager::BeginAddJavaAccount(DeviceCodeCb    onDeviceCode,
                                         JavaCompleteCb  onComplete,
                                         int             timeoutSeconds)
{
    auto& s = m_slots[0];

    uint32_t gen = ++s.generation;

    {
        std::lock_guard<std::mutex> lock(m_deviceCodeMutex);
        m_javaDeviceCode.clear();
        m_javaDirectUri.clear();
    }

    {
        std::lock_guard<std::mutex> lock(s.mutex);
        s.state = State::WaitingForCode;
        s.cv.notify_all();
    }

    auto freshAuth = ResetSlotAuth(s);

    std::thread([this, freshAuth, onDeviceCode, onComplete, timeoutSeconds, gen]() {
      try {
        auto& s = m_slots[0];

        newauth::JavaSession session;
        std::string error;

        bool ok = freshAuth->Login(
            [&](const newauth::DeviceCodeInfo& dc) {
                if (s.generation != gen) return;

                {
                    std::lock_guard<std::mutex> lock(s.mutex);
                    s.state = State::WaitingForCode;
                    s.cv.notify_all();
                }
                {
                    std::lock_guard<std::mutex> lock(m_deviceCodeMutex);
                    m_javaDeviceCode = dc.userCode;
                    m_javaDirectUri  = dc.directUri;
                }
                if (onDeviceCode) onDeviceCode(dc);
                {
                    std::lock_guard<std::mutex> lock(s.mutex);
                    s.state = State::Authenticating;
                    s.cv.notify_all();
                }
            },
            session, error, timeoutSeconds);

        {
            std::lock_guard<std::mutex> lock(s.mutex);
            if (s.generation != gen) {
                AUTH_LOG("BeginAddJavaAccount: gen %u stale (current %u), discarding",
                         gen, s.generation.load());
                if (onComplete) onComplete(false, {}, "cancelled");
                return;
            }
        }

        if (ok) {
            std::string tokenFile;
            {
                std::lock_guard<std::mutex> alock(m_accountsMutex);

                int existingIdx = -1;
                for (int i = 0; i < (int)m_javaAccounts.size(); ++i) {
                    if (m_javaAccounts[i].uuid == session.uuid) {
                        existingIdx = i;
                        break;
                    }
                }

                if (existingIdx >= 0) {
                    m_javaAccounts[existingIdx].username = session.username;
                    tokenFile = m_javaAccounts[existingIdx].tokenFile;
                    s.accountIndex = existingIdx;
                    AUTH_LOG("BeginAddJavaAccount: updated existing account idx=%d '%s'",
                             existingIdx, session.username.c_str());
                } else {
                    JavaAccountInfo info;
                    info.username     = session.username;
                    info.uuid         = session.uuid;
                    info.tokenFile    = AllocTokenFile(session.uuid);
                    info.authProvider = "mojang";
                    tokenFile = info.tokenFile;
                    m_javaAccounts.push_back(std::move(info));
                    s.accountIndex = (int)m_javaAccounts.size() - 1;
                    AUTH_LOG("BeginAddJavaAccount: added new account idx=%d '%s' file='%s'",
                             s.accountIndex.load(), session.username.c_str(),
                             m_javaAccounts.back().tokenFile.c_str());
                }
            }

            if (!tokenFile.empty())
                AuthDb::Get().SaveTokenBlob(tokenFile, freshAuth->SerializeTokens());

            {
                std::lock_guard<std::mutex> lock(s.mutex);
                s.session = session;
                s.lastError.clear();
                s.state = State::Success;
                s.cv.notify_all();
            }

            SaveJavaAccountIndex();
        } else {
            {
                std::lock_guard<std::mutex> lock(s.mutex);
                s.lastError = error;
                s.state = State::Failed;
                s.cv.notify_all();
            }

            std::string reloadFile;
            {
                std::lock_guard<std::mutex> alock(m_accountsMutex);
                if (s.accountIndex >= 0 && s.accountIndex < (int)m_javaAccounts.size())
                    reloadFile = m_javaAccounts[s.accountIndex].tokenFile;
            }
            if (!reloadFile.empty()) {
                std::string blob = AuthDb::Get().LoadTokenBlob(reloadFile);
                if (!blob.empty()) freshAuth->DeserializeTokens(blob);
            }
        }

        if (onComplete) onComplete(ok, session, error);
      } catch (const std::exception& ex) {
        AUTH_LOG("BeginAddJavaAccount: uncaught exception: %s", ex.what());
        auto& s = m_slots[0];
        {
            std::lock_guard<std::mutex> lock(s.mutex);
            s.lastError = std::string("Auth network error: ") + ex.what();
            s.state = State::Failed;
            s.cv.notify_all();
        }
        if (onComplete) onComplete(false, {}, s.lastError);
      } catch (...) {
        AUTH_LOG("BeginAddJavaAccount: unknown uncaught exception");
        auto& s = m_slots[0];
        {
            std::lock_guard<std::mutex> lock(s.mutex);
            s.lastError = "Unknown auth error";
            s.state = State::Failed;
            s.cv.notify_all();
        }
        if (onComplete) onComplete(false, {}, "Unknown auth error");
      }
    }).detach();
}

void newauthManager::BeginAddElybyAccount(const std::string& username, const std::string& password,
                                          ElybyCompleteCb onComplete, Elyby2FACb on2FA)
{
    auto& s = m_slots[0];
    uint32_t gen = ++s.generation;

    {
        std::lock_guard<std::mutex> lock(s.mutex);
        s.state = State::Authenticating;
        s.cv.notify_all();
    }

    std::thread([this, username, password, onComplete, on2FA, gen]() {
      try {
        auto& s = m_slots[0];
        newauth::ElybyTokens tokens;
        std::string error;

        bool ok = newauth::ElybyLogin(username, password, tokens, error);

        if (!ok && error == "elyby_2fa_required") {
            {
                std::lock_guard<std::mutex> lock(s.mutex);
                s.state = State::WaitingForCode;
                s.cv.notify_all();
            }
            if (on2FA) on2FA();
            if (onComplete) onComplete(false, {}, "elyby_2fa_required");
            return;
        }

        {
            std::lock_guard<std::mutex> lock(s.mutex);
            if (s.generation != gen) {
                if (onComplete) onComplete(false, {}, "cancelled");
                return;
            }
        }

        if (ok) {
            std::string dashedUuid = newauth::DashUuid(tokens.uuid);
            std::string tokenFile;
            {
                std::lock_guard<std::mutex> alock(m_accountsMutex);

                int existingIdx = -1;
                for (int i = 0; i < (int)m_javaAccounts.size(); ++i) {
                    if (m_javaAccounts[i].uuid == dashedUuid) {
                        existingIdx = i;
                        break;
                    }
                }

                if (existingIdx >= 0) {
                    m_javaAccounts[existingIdx].username     = tokens.username;
                    m_javaAccounts[existingIdx].authProvider  = "elyby";
                    tokenFile = m_javaAccounts[existingIdx].tokenFile;
                    s.accountIndex = existingIdx;
                } else {
                    JavaAccountInfo info;
                    info.username     = tokens.username;
                    info.uuid         = dashedUuid;
                    info.tokenFile    = AllocTokenFile(dashedUuid);
                    info.isOffline    = false;
                    info.authProvider = "elyby";
                    tokenFile = info.tokenFile;
                    m_javaAccounts.push_back(std::move(info));
                    s.accountIndex = (int)m_javaAccounts.size() - 1;
                }
            }

            if (!tokenFile.empty())
                AuthDb::Get().SaveTokenBlob(tokenFile, newauth::ElybySerializeTokens(tokens));

            newauth::JavaSession session;
            session.username    = tokens.username;
            session.uuid        = dashedUuid;
            session.accessToken = tokens.accessToken;
            session.expireMs    = 0;

            {
                std::lock_guard<std::mutex> lock(s.mutex);
                s.elybyTokens = tokens;
                s.session = session;
                s.lastError.clear();
                s.state = State::Success;
                s.cv.notify_all();
            }

            SaveJavaAccountIndex();
            if (onComplete) onComplete(true, session, "");
        } else {
            {
                std::lock_guard<std::mutex> lock(s.mutex);
                s.lastError = error;
                s.state = State::Failed;
                s.cv.notify_all();
            }
            if (onComplete) onComplete(false, {}, error);
        }
      } catch (const std::exception& ex) {
        auto& s = m_slots[0];
        {
            std::lock_guard<std::mutex> lock(s.mutex);
            s.lastError = std::string("Elyby auth error: ") + ex.what();
            s.state = State::Failed;
            s.cv.notify_all();
        }
        if (onComplete) onComplete(false, {}, s.lastError);
      } catch (...) {
        auto& s = m_slots[0];
        {
            std::lock_guard<std::mutex> lock(s.mutex);
            s.lastError = "Unknown elyby auth error";
            s.state = State::Failed;
            s.cv.notify_all();
        }
        if (onComplete) onComplete(false, {}, "Unknown elyby auth error");
      }
    }).detach();
}

bool newauthManager::RemoveJavaAccount(int index) {
    std::lock_guard<std::mutex> alock(m_accountsMutex);
    if (index < 0 || index >= (int)m_javaAccounts.size()) return false;

    AUTH_LOG("RemoveJavaAccount: removing index %d ('%s')",
             index, m_javaAccounts[index].username.c_str());

    std::remove(m_javaAccounts[index].tokenFile.c_str());
    m_javaAccounts.erase(m_javaAccounts.begin() + index);

    for (int i = 0; i < XUSER_MAX_COUNT; ++i) {
        auto& s = m_slots[i];
        if (s.accountIndex == index) {
            if (m_javaAccounts.empty()) {
                s.accountIndex = -1;
                std::lock_guard<std::mutex> lock(s.mutex);
                s.session = {};
                s.state = State::Idle;
                s.cv.notify_all();
            } else {
                s.accountIndex = 0;
            }
        } else if (s.accountIndex > index) {
            --s.accountIndex;
        }
    }

    return true;
}

void newauthManager::TryRestoreActiveJavaAccount() {
    AUTH_LOG("TryRestoreActiveJavaAccount called (already attempted=%d)",
             (int)m_javaRestoreAttempted);

    if (m_javaRestoreAttempted) return;
    m_javaRestoreAttempted = true;

    if (!LoadJavaAccountIndex()) {
        auto& s = m_slots[0];
        std::string legacyBlob;
        {
            std::ifstream lf("java_auth.json");
            if (lf) legacyBlob.assign((std::istreambuf_iterator<char>(lf)),
                                       std::istreambuf_iterator<char>());
        }
        if (!legacyBlob.empty() && s.auth->DeserializeTokens(legacyBlob)) {
            AUTH_LOG("TryRestoreActiveJavaAccount: migrating legacy java_auth.json");
            std::lock_guard<std::mutex> alock(m_accountsMutex);
            JavaAccountInfo info;
            info.username  = "";
            info.uuid      = "";
            info.tokenFile = "legacy_migrated";
            AuthDb::Get().SaveTokenBlob(info.tokenFile, s.auth->SerializeTokens());
            m_javaAccounts.push_back(std::move(info));
            s.accountIndex = 0;
            SaveJavaAccountIndex();
            std::remove("java_auth.json");
        } else {
            AUTH_LOG("TryRestoreActiveJavaAccount: no accounts found");
            return;
        }
    }

    auto& s = m_slots[0];
    int activeIdx = s.accountIndex;

    std::string tokenFile;
    bool isOffline = false;
    bool isElyby = false;
    {
        std::lock_guard<std::mutex> alock(m_accountsMutex);
        if (activeIdx < 0 || activeIdx >= (int)m_javaAccounts.size()) {
            AUTH_LOG("TryRestoreActiveJavaAccount: no active account");
            return;
        }
        isOffline = m_javaAccounts[activeIdx].isOffline;
        isElyby   = (m_javaAccounts[activeIdx].authProvider == "elyby");
        tokenFile = m_javaAccounts[activeIdx].tokenFile;
    }

    if (isElyby) {
        AUTH_LOG("TryRestoreActiveJavaAccount: elyby account %d, loading tokens from '%s'",
                 activeIdx, tokenFile.c_str());
        newauth::ElybyTokens elyTokens;
        {
            std::string blob = AuthDb::Get().LoadTokenBlob(tokenFile);
            if (blob.empty() || !newauth::ElybyDeserializeTokens(blob, elyTokens)) {
                AUTH_LOG("TryRestoreActiveJavaAccount: ElybyLoadTokens from DB failed for '%s'", tokenFile.c_str());
                std::lock_guard<std::mutex> lock(s.mutex);
                s.state = State::Failed;
                s.lastError = "Failed to load ely.by tokens: " + tokenFile;
                s.cv.notify_all();
                return;
            }
        }
        {
            std::lock_guard<std::mutex> lock(s.mutex);
            s.elybyTokens = elyTokens;
            s.session.username    = elyTokens.username;
            s.session.uuid        = newauth::DashUuid(elyTokens.uuid);
            s.session.accessToken = elyTokens.accessToken;
            s.session.expireMs    = 0;
            s.state = State::Success;
            s.cv.notify_all();
        }
        RefreshSlot(0);
        return;
    }

    if (isOffline) {
        AUTH_LOG("TryRestoreActiveJavaAccount: offline account %d, no refresh needed", activeIdx);
        newauth::JavaSession offlineSession;
        {
            std::lock_guard<std::mutex> alock(m_accountsMutex);
            offlineSession = SynthesizeOfflineSession(m_javaAccounts[activeIdx]);
        }
        {
            std::lock_guard<std::mutex> lock(s.mutex);
            s.session = offlineSession;
            s.state = State::Success;
            s.cv.notify_all();
        }
        return;
    }

    AUTH_LOG("TryRestoreActiveJavaAccount: loading tokenFile='%s' for account %d",
             tokenFile.c_str(), activeIdx);

    {
        std::string blob = AuthDb::Get().LoadTokenBlob(tokenFile);
        if (blob.empty() || !s.auth->DeserializeTokens(blob)) {
            AUTH_LOG("TryRestoreActiveJavaAccount: LoadTokens from DB failed for '%s'", tokenFile.c_str());
            std::lock_guard<std::mutex> lock(s.mutex);
            s.state = State::Failed;
            s.lastError = "Failed to load token: " + tokenFile;
            s.cv.notify_all();
            return;
        }
    }

    RefreshSlot(0);
}

std::string newauthManager::GetJavaDeviceCode() const {
    std::lock_guard<std::mutex> lock(m_deviceCodeMutex);
    return m_javaDeviceCode;
}

std::string newauthManager::GetJavaDirectUri() const {
    std::lock_guard<std::mutex> lock(m_deviceCodeMutex);
    return m_javaDirectUri;
}

std::string newauthManager::GetLastError() const {
    auto& s = m_slots[0];
    std::lock_guard<std::mutex> lock(s.mutex);
    return s.lastError;
}
