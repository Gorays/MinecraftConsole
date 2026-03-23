#define _CRT_SECURE_NO_WARNINGS
#include "../include/MCAuthManager.h"
#include "MCAuthInternal.h"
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
    // Use _fsopen with _SH_DENYWR so only this process can write
    FILE* f = _fsopen("mcauth_debug.log", "a", _SH_DENYWR);
    if (f) { fputs(buf, f); fclose(f); }
}
#define AUTH_LOG(msg, ...) AuthLogImpl("[MCAuth] " msg "\n", ##__VA_ARGS__)

using namespace mcauth;

MCAuthManager& MCAuthManager::Get() {
    static MCAuthManager instance;
    return instance;
}

MCAuthManager::MCAuthManager() = default;

MCAuthManager::~MCAuthManager() {
    // Cancel all in-flight workers so detached threads exit promptly.
    for (int i = 0; i < XUSER_MAX_COUNT; ++i) {
        ++m_slots[i].generation;
        if (m_slots[i].auth)
            m_slots[i].auth->RequestCancel();
    }
}

std::shared_ptr<MCAuth::JavaAuthManager> MCAuthManager::ResetSlotAuth(AuthSlot& s) {
    // Cancel the old engine's blocking operations
    if (s.auth)
        s.auth->RequestCancel();

    // Create a fresh engine — old threads still hold their shared_ptr copy
    auto fresh = std::make_shared<MCAuth::JavaAuthManager>();
    s.auth = fresh;
    return fresh;
}

MCAuth::JavaSession MCAuthManager::SynthesizeOfflineSession(const JavaAccountInfo& acct) {
    MCAuth::JavaSession s;
    s.username    = acct.username;
    s.uuid        = acct.uuid;
    s.accessToken = "";
    s.expireMs    = 0;
    return s;
}

bool MCAuthManager::LoadJavaAccountIndex() {
    std::ifstream f(kJavaAccountsFile);
    if (!f) {
        AUTH_LOG("LoadJavaAccountIndex: file '%s' not found", kJavaAccountsFile);
        return false;
    }
    std::string content((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());

    std::lock_guard<std::mutex> lock(m_accountsMutex);
    m_javaAccounts.clear();

    int activeIndex = (int)JsonGetInt(content, "activeIndex");

    // Parse accounts array
    std::vector<std::string> objects;
    {
        size_t pos = content.find("\"accounts\"");
        if (pos != std::string::npos) {
            pos = content.find('[', pos);
            if (pos != std::string::npos) {
                int depth = 0; size_t start = pos;
                for (; pos < content.size(); ++pos) {
                    if (content[pos] == '[') ++depth;
                    else if (content[pos] == ']') { --depth; if (depth == 0) { ++pos; break; } }
                }
                std::string arr = content.substr(start, pos - start);
                objects = JsonArrayObjects(arr);
            }
        }
    }

    for (auto& obj : objects) {
        JavaAccountInfo info;
        info.username     = JsonGetString(obj, "username");
        info.uuid         = JsonGetString(obj, "uuid");
        info.tokenFile    = JsonGetString(obj, "tokenFile");
        info.isOffline    = (JsonRawValue(obj, "isOffline") == "true");
        info.authProvider = JsonGetString(obj, "authProvider");
        if (info.authProvider.empty())
            info.authProvider = info.isOffline ? "offline" : "mojang";
        if (!info.tokenFile.empty() || info.isOffline)
            m_javaAccounts.push_back(std::move(info));
    }

    // Set slot 0's active account from saved index
    if (activeIndex >= 0 && activeIndex < (int)m_javaAccounts.size())
        m_slots[0].accountIndex = activeIndex;
    else
        m_slots[0].accountIndex = m_javaAccounts.empty() ? -1 : 0;

    AUTH_LOG("LoadJavaAccountIndex: loaded %d accounts, active=%d",
             (int)m_javaAccounts.size(), m_slots[0].accountIndex.load());
    return true;
}

bool MCAuthManager::SaveJavaAccountIndex() const {
    std::lock_guard<std::mutex> lock(m_accountsMutex);

    std::ostringstream o;
    o << "{\n";
    o << "\"activeIndex\":" << m_slots[0].accountIndex.load() << ",\n";
    o << "\"accounts\":[\n";
    for (size_t i = 0; i < m_javaAccounts.size(); ++i) {
        auto& a = m_javaAccounts[i];
        o << "  {\"username\":" << JsonStr(a.username)
          << ",\"uuid\":"      << JsonStr(a.uuid)
          << ",\"tokenFile\":" << JsonStr(a.tokenFile)
          << ",\"isOffline\":" << (a.isOffline ? "true" : "false")
          << ",\"authProvider\":" << JsonStr(a.authProvider.empty() ? "mojang" : a.authProvider) << "}";
        if (i + 1 < m_javaAccounts.size()) o << ",";
        o << "\n";
    }
    o << "]\n}";

    std::ofstream f(kJavaAccountsFile);
    if (!f) return false;
    f << o.str();
    AUTH_LOG("SaveJavaAccountIndex: saved %d accounts, active=%d",
             (int)m_javaAccounts.size(), m_slots[0].accountIndex.load());
    return f.good();
}

std::vector<MCAuthManager::JavaAccountInfo> MCAuthManager::GetJavaAccounts() const {
    std::lock_guard<std::mutex> lock(m_accountsMutex);
    return m_javaAccounts;
}

std::string MCAuthManager::AllocTokenFile(const std::string& uuid) const {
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

const MCAuthManager::AuthSlot& MCAuthManager::GetSlot(int slot) const {
    if (slot < 0 || slot >= XUSER_MAX_COUNT) slot = 0;
    return m_slots[slot];
}

MCAuth::JavaSession MCAuthManager::GetSlotSession(int slot) const {
    if (slot < 0 || slot >= XUSER_MAX_COUNT) slot = 0;
    auto& s = m_slots[slot];

    // Check offline status first (accounts mutex), then get session (slot mutex).
    {
        std::lock_guard<std::mutex> alock(m_accountsMutex);
        if (s.accountIndex >= 0 && s.accountIndex < (int)m_javaAccounts.size()
            && m_javaAccounts[s.accountIndex].isOffline)
            return SynthesizeOfflineSession(m_javaAccounts[s.accountIndex]);
    }
    std::lock_guard<std::mutex> lock(s.mutex);
    return s.session;
}

bool MCAuthManager::IsSlotLoggedIn(int slot) const {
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

bool MCAuthManager::IsTokenExpiringSoon(int slot) const {
    if (slot < 0 || slot >= XUSER_MAX_COUNT) return false;
    auto& s = m_slots[slot];
    std::lock_guard<std::mutex> lock(s.mutex);
    if (s.session.expireMs <= 0) return false;
    return NowMs() > s.session.expireMs - 60000;  // within 60s of expiry
}

bool MCAuthManager::IsAccountInUseByOtherSlot(int slot, int accountIndex) const {
    std::lock_guard<std::mutex> alock(m_accountsMutex);
    if (accountIndex < 0 || accountIndex >= (int)m_javaAccounts.size()) return false;

    for (int i = 0; i < XUSER_MAX_COUNT; ++i) {
        if (i == slot) continue;
        if (m_slots[i].accountIndex == accountIndex) return true;
    }
    return false;
}

void MCAuthManager::RunElybyRefresh(int slot, uint32_t gen, const std::string& tokenFile,
                                     bool failOpen, bool alwaysSaveIndex) {
    auto& s = m_slots[slot];
    std::string error;
    MCAuth::ElybyTokens tokens;
    {
        std::lock_guard<std::mutex> lock(s.mutex);
        tokens = s.elybyTokens;
    }
    bool ok = MCAuth::ElybyRefresh(tokens, error);
    if (s.generation != gen) return;

    {
        std::lock_guard<std::mutex> lock(s.mutex);
        if (ok) {
            s.elybyTokens = tokens;
            s.session.username    = tokens.username;
            s.session.uuid        = MCAuth::DashUuid(tokens.uuid);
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
            MCAuth::ElybySaveTokens(tokenFile, tokens);
        {
            std::lock_guard<std::mutex> alock(m_accountsMutex);
            if (s.accountIndex >= 0 && s.accountIndex < (int)m_javaAccounts.size()) {
                m_javaAccounts[s.accountIndex].username = tokens.username;
                m_javaAccounts[s.accountIndex].uuid = MCAuth::DashUuid(tokens.uuid);
            }
        }
    }
    if (ok || alwaysSaveIndex)
        SaveJavaAccountIndex();
}

void MCAuthManager::RefreshSlot(int slot) {
    if (slot < 0 || slot >= XUSER_MAX_COUNT) return;
    auto& s = m_slots[slot];

    // Check if this is an ely.by account — if so, use ely.by refresh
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

    // Increment generation to invalidate any in-flight work
    uint32_t gen = ++s.generation;

    {
        std::lock_guard<std::mutex> lock(s.mutex);
        s.state = State::Authenticating;
        s.cv.notify_all();
    }

    // Capture auth engine by shared_ptr so it stays alive if replaced.
    auto authCopy = s.auth;

    std::thread([this, slot, gen, authCopy]() {
        auto& s = m_slots[slot];
        std::string error;
        MCAuth::JavaSession session;
        bool ok = false;
        try {
            ok = authCopy->Refresh(session, error);
        } catch (const std::exception& ex) {
            error = std::string("RefreshSlot network error: ") + ex.what();
        } catch (...) {
            error = "RefreshSlot unknown error";
        }

        // Stale check: if a newer operation started, discard silently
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

        // Update account info outside slot mutex (consistent lock order)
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

        // File I/O outside all mutexes
        if (ok && !tokenFile.empty()) {
            authCopy->SaveTokens(tokenFile);
            SaveJavaAccountIndex();
        }
    }).detach();
}

bool MCAuthManager::SetAccountForSlot(int slot, int accountIndex) {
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

    // Invalidate any in-flight work for this slot
    uint32_t gen = ++s.generation;

    if (isOffline) {
        // Offline: set session immediately, no background work.
        MCAuth::JavaSession offlineSession;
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
        // Ely.by: load tokens from file, build session, refresh in background
        {
            std::lock_guard<std::mutex> lock(s.mutex);
            s.accountIndex = accountIndex;
        }

        AUTH_LOG("SetAccountForSlot(%d): switching to elyby account %d, tokenFile='%s'",
                 slot, accountIndex, tokenFile.c_str());

        MCAuth::ElybyTokens elyTokens;
        if (!MCAuth::ElybyLoadTokens(tokenFile, elyTokens)) {
            AUTH_LOG("SetAccountForSlot(%d): ElybyLoadTokens failed", slot);
            std::lock_guard<std::mutex> lock(s.mutex);
            s.state = State::Failed;
            s.cv.notify_all();
            return false;
        }

        // Store tokens and build session
        {
            std::lock_guard<std::mutex> lock(s.mutex);
            s.elybyTokens = elyTokens;
            s.session.username    = elyTokens.username;
            s.session.uuid        = MCAuth::DashUuid(elyTokens.uuid);
            s.session.accessToken = elyTokens.accessToken;
            s.session.expireMs    = 0;  // Ely.by tokens don't have a fixed expiry
            s.state = State::Authenticating;
            s.cv.notify_all();
        }

        // Refresh in background
        uint32_t elyGen = ++s.generation;
        std::thread([this, slot, elyGen, tokenFile]() {
            RunElybyRefresh(slot, elyGen, tokenFile, /*failOpen=*/true, /*alwaysSaveIndex=*/true);
        }).detach();
    } else {
        // Online (Mojang/Microsoft): create a fresh auth engine, load tokens, refresh in background
        {
            std::lock_guard<std::mutex> lock(s.mutex);
            s.accountIndex = accountIndex;
        }

        AUTH_LOG("SetAccountForSlot(%d): switching to online account %d, tokenFile='%s'",
                 slot, accountIndex, tokenFile.c_str());

        auto freshAuth = ResetSlotAuth(s);

        if (!freshAuth->LoadTokens(tokenFile)) {
            AUTH_LOG("SetAccountForSlot(%d): LoadTokens failed", slot);
            std::lock_guard<std::mutex> lock(s.mutex);
            s.state = State::Failed;
            s.cv.notify_all();
            return false;
        }

        // Refresh in background (uses the fresh auth engine via s.auth)
        RefreshSlot(slot);
    }

    SaveJavaAccountIndex();
    return true;
}

void MCAuthManager::ClearSlot(int slot) {
    if (slot < 0 || slot >= XUSER_MAX_COUNT) return;
    auto& s = m_slots[slot];

    ++s.generation;  // invalidate in-flight work

    ResetSlotAuth(s);

    std::lock_guard<std::mutex> lock(s.mutex);
    s.session = {};
    s.accountIndex = -1;
    s.state = State::Idle;
    s.lastError.clear();
    s.cv.notify_all();
}

bool MCAuthManager::WaitForSlotReady(int slot, int timeoutMs) const {
    if (slot < 0 || slot >= XUSER_MAX_COUNT) return false;
    auto& s = m_slots[slot];
    std::unique_lock<std::mutex> lock(s.mutex);
    bool ok = s.cv.wait_for(lock, std::chrono::milliseconds(timeoutMs), [&] {
        State st = s.state.load();
        return st != State::Authenticating && st != State::WaitingForCode;
    });
    return ok && (s.state == State::Success);
}

int MCAuthManager::GetActiveJavaAccountIndex() const {
    return m_slots[0].accountIndex;
}

MCAuth::JavaSession MCAuthManager::GetJavaSession() const {
    return GetSlotSession(0);
}

bool MCAuthManager::IsJavaLoggedIn() const {
    return IsSlotLoggedIn(0);
}

int MCAuthManager::AddOfflineJavaAccount(const std::string& username) {
    if (username.empty()) return -1;

    std::string uuid = MCAuth::GenerateOfflineUuid(username);
    if (uuid.empty()) return -1;

    std::lock_guard<std::mutex> alock(m_accountsMutex);

    // Check if this offline account already exists (by UUID)
    for (int i = 0; i < (int)m_javaAccounts.size(); ++i) {
        if (m_javaAccounts[i].uuid == uuid) {
            m_javaAccounts[i].username = username;

            // Set slot 0 to this account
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

    // Set slot 0 to this account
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

void MCAuthManager::BeginAddJavaAccount(DeviceCodeCb    onDeviceCode,
                                         JavaCompleteCb  onComplete,
                                         int             timeoutSeconds)
{
    auto& s = m_slots[0];

    // Invalidate any in-flight work on slot 0
    uint32_t gen = ++s.generation;

    // Clear stale device code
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

        MCAuth::JavaSession session;
        std::string error;

        bool ok = freshAuth->Login(
            [&](const MCAuth::DeviceCodeInfo& dc) {
                // If a newer flow started, don't overwrite its device code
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

        // ---- STALE CHECK (under mutex for correctness) ----
        // If a newer operation has started, discard results silently.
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

                // Check if this account already exists (by UUID)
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

            // File I/O outside all mutexes
            if (!tokenFile.empty())
                freshAuth->SaveTokens(tokenFile);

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

            // If we had an active account, reload it into the current auth engine
            std::string reloadFile;
            {
                std::lock_guard<std::mutex> alock(m_accountsMutex);
                if (s.accountIndex >= 0 && s.accountIndex < (int)m_javaAccounts.size())
                    reloadFile = m_javaAccounts[s.accountIndex].tokenFile;
            }
            if (!reloadFile.empty())
                freshAuth->LoadTokens(reloadFile);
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

void MCAuthManager::BeginAddElybyAccount(const std::string& username, const std::string& password,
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
        MCAuth::ElybyTokens tokens;
        std::string error;

        bool ok = MCAuth::ElybyLogin(username, password, tokens, error);

        if (!ok && error == "elyby_2fa_required") {
            // Signal caller that 2FA is needed
            {
                std::lock_guard<std::mutex> lock(s.mutex);
                s.state = State::WaitingForCode;  // repurpose: waiting for 2FA input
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
            std::string dashedUuid = MCAuth::DashUuid(tokens.uuid);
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
                MCAuth::ElybySaveTokens(tokenFile, tokens);

            MCAuth::JavaSession session;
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

bool MCAuthManager::RemoveJavaAccount(int index) {
    std::lock_guard<std::mutex> alock(m_accountsMutex);
    if (index < 0 || index >= (int)m_javaAccounts.size()) return false;

    AUTH_LOG("RemoveJavaAccount: removing index %d ('%s')",
             index, m_javaAccounts[index].username.c_str());

    std::remove(m_javaAccounts[index].tokenFile.c_str());
    m_javaAccounts.erase(m_javaAccounts.begin() + index);

    // Adjust all slots' account indices
    for (int i = 0; i < XUSER_MAX_COUNT; ++i) {
        auto& s = m_slots[i];
        if (s.accountIndex == index) {
            // This slot was using the removed account
            if (m_javaAccounts.empty()) {
                s.accountIndex = -1;
                std::lock_guard<std::mutex> lock(s.mutex);
                s.session = {};
                s.state = State::Idle;
                s.cv.notify_all();
            } else {
                s.accountIndex = 0;
                // Caller should call SetAccountForSlot to reload
            }
        } else if (s.accountIndex > index) {
            --s.accountIndex;
        }
    }

    return true;  // caller must call SaveJavaAccountIndex() after
}

void MCAuthManager::TryRestoreActiveJavaAccount() {
    AUTH_LOG("TryRestoreActiveJavaAccount called (already attempted=%d)",
             (int)m_javaRestoreAttempted);

    if (m_javaRestoreAttempted) return;
    m_javaRestoreAttempted = true;

    if (!LoadJavaAccountIndex()) {
        // Try legacy single-file migration
        auto& s = m_slots[0];
        if (s.auth->LoadTokens("java_auth.json")) {
            AUTH_LOG("TryRestoreActiveJavaAccount: migrating legacy java_auth.json");
            std::lock_guard<std::mutex> alock(m_accountsMutex);
            JavaAccountInfo info;
            info.username  = "";
            info.uuid      = "";
            info.tokenFile = "legacy_migrated.json";
            s.auth->SaveTokens(info.tokenFile);
            m_javaAccounts.push_back(std::move(info));
            s.accountIndex = 0;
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
        MCAuth::ElybyTokens elyTokens;
        if (!MCAuth::ElybyLoadTokens(tokenFile, elyTokens)) {
            AUTH_LOG("TryRestoreActiveJavaAccount: ElybyLoadTokens failed for '%s'", tokenFile.c_str());
            std::lock_guard<std::mutex> lock(s.mutex);
            s.state = State::Failed;
            s.lastError = "Failed to load ely.by token file: " + tokenFile;
            s.cv.notify_all();
            return;
        }
        {
            std::lock_guard<std::mutex> lock(s.mutex);
            s.elybyTokens = elyTokens;
            s.session.username    = elyTokens.username;
            s.session.uuid        = MCAuth::DashUuid(elyTokens.uuid);
            s.session.accessToken = elyTokens.accessToken;
            s.session.expireMs    = 0;
            s.state = State::Success;
            s.cv.notify_all();
        }
        // Refresh in background
        RefreshSlot(0);
        return;
    }

    if (isOffline) {
        AUTH_LOG("TryRestoreActiveJavaAccount: offline account %d, no refresh needed", activeIdx);
        MCAuth::JavaSession offlineSession;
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

    if (!s.auth->LoadTokens(tokenFile)) {
        AUTH_LOG("TryRestoreActiveJavaAccount: LoadTokens failed for '%s'", tokenFile.c_str());
        std::lock_guard<std::mutex> lock(s.mutex);
        s.state = State::Failed;
        s.lastError = "Failed to load token file: " + tokenFile;
        s.cv.notify_all();
        return;
    }

    RefreshSlot(0);
}

std::string MCAuthManager::GetJavaDeviceCode() const {
    std::lock_guard<std::mutex> lock(m_deviceCodeMutex);
    return m_javaDeviceCode;
}

std::string MCAuthManager::GetJavaDirectUri() const {
    std::lock_guard<std::mutex> lock(m_deviceCodeMutex);
    return m_javaDirectUri;
}

std::string MCAuthManager::GetLastError() const {
    auto& s = m_slots[0];
    std::lock_guard<std::mutex> lock(s.mutex);
    return s.lastError;
}
