/*
 * MCAuthJava.cpp — Minecraft Java Edition authentication chain
 *
 * Chain (using Java Win32 Title ID "00000000402b5328" via SISU):
 *
 *   1. MSA Device Code  → POST login.live.com/oauth20_connect.srf
 *   2. MSA Token        → poll login.live.com/oauth20_token.srf
 *   3. XBL Device Auth  → POST device.auth.xboxlive.com  (signed P-256)
 *   4. SISU Authorize   → POST sisu.xboxlive.com          (signed P-256)
 *                          RelyingParty = "rp://api.minecraftservices.com/"
 *                          → JavaXstsToken {token, uhs}
 *   5. Launcher Login   → POST api.minecraftservices.com/launcher/login
 *                          xtoken = "XBL3.0 x=<uhs>;<token>"
 *                          → access_token, token_type, expires_in
 *   6. Profile          → GET  api.minecraftservices.com/minecraft/profile
 *                          Authorization: <token_type> <access_token>
 *                          → id (undashed UUID), name
 */

#include "../include/MCAuth.h"
#include "MCAuthCrypto.h"
#include "MCAuthHttp.h"
#include "MCAuthInternal.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>

#include <fstream>
#include <sstream>
#include <stdexcept>
#include <chrono>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <ctime>
#include <map>

namespace MCAuth {

using namespace mcauth;

struct JavaAuthManager::Impl {

    // Persistent
    struct MsaState {
        std::string accessToken, refreshToken;
        int64_t expireMs = 0;
        bool IsExpired() const { return NowMs() >= expireMs - 60000; }
    } msa;

    ECKeyPair deviceKeyP256;
    std::string deviceId;

    // Derived / cached
    struct XblDeviceState {
        std::string token, did;
        int64_t expireMs = 0;
        bool IsExpired() const { return NowMs() >= expireMs - 60000; }
    } xblDevice;

    struct JavaXstsState {
        std::string token, uhs;
        int64_t expireMs = 0;
        bool IsExpired() const { return NowMs() >= expireMs - 60000; }
    } javaXsts;

    struct MinecraftTokenState {
        std::string tokenType, accessToken;
        int64_t expireMs = 0;
        std::string AuthHeader() const { return tokenType + " " + accessToken; }
        bool IsExpired() const { return NowMs() >= expireMs - 60000; }
    } mcToken;

    std::atomic<bool> loggedIn{false};

    // Cancellation: condition_variable for instant wakeup from poll sleep
    std::atomic<bool>       cancelRequested{false};
    std::mutex              cancelMutex;
    std::condition_variable cancelCv;

    // Waitable sleep that returns immediately on cancel.
    // Returns true if cancel was requested.
    bool SleepOrCancel(int64_t ms) {
        std::unique_lock<std::mutex> lock(cancelMutex);
        return cancelCv.wait_for(lock, std::chrono::milliseconds(ms), [this] {
            return cancelRequested.load(std::memory_order_relaxed);
        });
    }

    Impl() {
        deviceKeyP256 = GenerateP256KeyPair();
        deviceId      = GenerateUUID();
    }

    // Step 1: Request MSA device code
    struct DevCodeState {
        std::string deviceCode, userCode, verificationUri;
        int64_t expiresMs, intervalMs;
    };

    DevCodeState RequestDeviceCode() {
        auto resp = HttpPost(
            "https://login.live.com/oauth20_connect.srf",
            BuildFormBody({{"client_id", JAVA_CLIENT_ID},
                      {"scope",     MSA_SCOPE},  // same scope as Bedrock
                      {"response_type", "device_code"}}),
            "application/x-www-form-urlencoded");

        if (resp.statusCode != 200)
            throw std::runtime_error("Java DeviceCode HTTP " +
                std::to_string(resp.statusCode) + ": " + resp.body);

        DevCodeState dc;
        dc.deviceCode      = JsonGetString(resp.body, "device_code");
        dc.userCode        = JsonGetString(resp.body, "user_code");
        dc.verificationUri = JsonGetString(resp.body, "verification_uri");
        if (dc.deviceCode.empty() || dc.userCode.empty() || dc.verificationUri.empty())
            throw std::runtime_error("Java DeviceCode: missing required fields in response");
        int64_t expiresIn  = JsonGetInt(resp.body, "expires_in");
        int64_t intervalIn = JsonGetInt(resp.body, "interval");
        dc.expiresMs       = NowMs() + (expiresIn > 0 ? expiresIn : 300) * 1000;
        dc.intervalMs      = (intervalIn > 0 ? intervalIn : 5) * 1000;
        return dc;
    }

    // Step 2: Poll for MSA token
    bool PollMsaToken(const DevCodeState& dc, int timeoutSec, std::string& error) {
        int64_t deadline = NowMs() + (int64_t)timeoutSec * 1000;
        int64_t intervalMs = dc.intervalMs > 0 ? dc.intervalMs : 5000;
        while (NowMs() < deadline && NowMs() < dc.expiresMs) {
            if (SleepOrCancel(intervalMs)) {
                error = "cancelled";
                return false;
            }

            HttpResponse resp;
            try {
                resp = HttpPost(
                    "https://login.live.com/oauth20_token.srf",
                    BuildFormBody({{"client_id",   JAVA_CLIENT_ID},
                              {"scope",       MSA_SCOPE},
                              {"grant_type",  "device_code"},
                              {"device_code", dc.deviceCode}}),
                    "application/x-www-form-urlencoded");
            } catch (const std::exception& ex) {
                error = std::string("MSA poll network error: ") + ex.what();
                return false;
            }

            if (resp.statusCode == 200) {
                msa.accessToken  = JsonGetString(resp.body, "access_token");
                msa.refreshToken = JsonGetString(resp.body, "refresh_token");
                msa.expireMs     = NowMs() + JsonGetInt(resp.body, "expires_in") * 1000;
                return true;
            }
            std::string err = JsonGetString(resp.body, "error");
            if (err == "authorization_pending") continue;
            if (err == "slow_down") { intervalMs += 5000; continue; }
            error = "MSA poll error: " + err;
            return false;
        }
        error = "MSA device code login timed out";
        return false;
    }

    // Step 2b: Refresh MSA token
    bool RefreshMsaToken(std::string& error) {
        if (msa.refreshToken.empty()) { error = "No refresh token"; return false; }
        HttpResponse resp;
        try {
            resp = HttpPost(
                "https://login.live.com/oauth20_token.srf",
                BuildFormBody({{"client_id",     JAVA_CLIENT_ID},
                          {"scope",         MSA_SCOPE},
                          {"grant_type",    "refresh_token"},
                          {"refresh_token", msa.refreshToken}}),
                "application/x-www-form-urlencoded");
        } catch (const std::exception& ex) {
            error = std::string("MSA refresh network error: ") + ex.what();
            return false;
        }

        if (resp.statusCode != 200) {
            error = "MSA refresh HTTP " + std::to_string(resp.statusCode);
            return false;
        }
        msa.accessToken  = JsonGetString(resp.body, "access_token");
        std::string nr   = JsonGetString(resp.body, "refresh_token");
        if (!nr.empty()) msa.refreshToken = nr;
        msa.expireMs     = NowMs() + JsonGetInt(resp.body, "expires_in") * 1000;
        return true;
    }

    // Step 3: XBL Device Authentication
    bool AuthXblDevice(std::string& error) {
        std::string proofKey = BuildProofKeyJson(deviceKeyP256);
        std::string bodyJson =
            "{\"Properties\":{"
            "\"DeviceType\":\"Win32\","
            "\"Id\":\"{" + deviceId + "}\","
            "\"AuthMethod\":\"ProofOfPossession\","
            "\"ProofKey\":" + proofKey +
            "},\"RelyingParty\":\"http://auth.xboxlive.com\","
            "\"TokenType\":\"JWT\"}";

        std::string sig = BuildXblSignatureHeader(
            deviceKeyP256, "POST", "/device/authenticate", bodyJson);

        auto resp = HttpPost(
            "https://device.auth.xboxlive.com/device/authenticate",
            bodyJson, "application/json",
            {{"x-xbl-contract-version","1"},{"Signature", sig}});

        if (resp.statusCode != 200) {
            error = "XBL device auth HTTP " + std::to_string(resp.statusCode);
            return false;
        }
        xblDevice.token    = JsonGetString(resp.body, "Token");
        xblDevice.expireMs = ParseIso8601Ms(JsonGetString(resp.body, "NotAfter"));
        std::string xdi    = JsonRawValue(JsonRawValue(resp.body, "DisplayClaims"), "xdi");
        xblDevice.did      = JsonGetString(xdi, "did");
        return true;
    }

    // Step 4: SISU Authorize — Java relying party
    bool AuthSisu(std::string& error) {
        std::string proofKey = BuildProofKeyJson(deviceKeyP256);
        std::string bodyJson =
            "{\"Sandbox\":\"RETAIL\","
            "\"UseModernGamertag\":true,"
            "\"AppId\":\"" + std::string(JAVA_CLIENT_ID) + "\","
            "\"AccessToken\":\"t=" + msa.accessToken + "\","
            "\"DeviceToken\":\"" + xblDevice.token + "\","
            "\"ProofKey\":" + proofKey + ","
            // Java Edition relying party
            "\"RelyingParty\":\"rp://api.minecraftservices.com/\"}";

        std::string sig = BuildXblSignatureHeader(
            deviceKeyP256, "POST", "/authorize", bodyJson);

        auto resp = HttpPost(
            "https://sisu.xboxlive.com/authorize",
            bodyJson, "application/json", {{"Signature", sig}});

        if (resp.statusCode != 200) {
            error = "SISU authorize HTTP " + std::to_string(resp.statusCode)
                  + ": " + resp.body;
            return false;
        }

        // AuthorizationToken → JavaXstsToken
        std::string authObj = JsonRawValue(resp.body, "AuthorizationToken");
        javaXsts.token      = JsonGetString(authObj, "Token");
        javaXsts.expireMs   = ParseIso8601Ms(JsonGetString(authObj, "NotAfter"));

        std::string disp = JsonRawValue(authObj, "DisplayClaims");
        std::string xui  = JsonRawValue(disp, "xui");
        std::string xui0 = JsonFirstArrayObject(xui);
        javaXsts.uhs     = JsonGetString(xui0, "uhs");
        if (javaXsts.token.empty() || javaXsts.uhs.empty()) {
            error = "SISU response missing XSTS token or uhs";
            return false;
        }
        return true;
    }

    // Step 5: Minecraft Launcher Login
    bool AuthMcLauncherLogin(std::string& error) {
        std::string xtoken = "XBL3.0 x=" + javaXsts.uhs + ";" + javaXsts.token;
        std::string bodyJson =
            "{\"platform\":\"PC_LAUNCHER\","
            "\"xtoken\":\"" + xtoken + "\"}";

        auto resp = HttpPost(
            "https://api.minecraftservices.com/launcher/login",
            bodyJson, "application/json");

        if (resp.statusCode != 200) {
            error = "Launcher login HTTP " + std::to_string(resp.statusCode)
                  + ": " + resp.body;
            return false;
        }

        mcToken.tokenType   = JsonGetString(resp.body, "token_type");
        mcToken.accessToken = JsonGetString(resp.body, "access_token");
        mcToken.expireMs    = NowMs() + JsonGetInt(resp.body, "expires_in") * 1000;
        return true;
    }

    // Step 6: Minecraft Profile
    bool FetchProfile(JavaSession& out, std::string& error) {
        auto resp = HttpGet(
            "https://api.minecraftservices.com/minecraft/profile",
            {{"Authorization", mcToken.AuthHeader()}});

        if (resp.statusCode == 404) {
            // Account exists but doesn't own Minecraft Java Edition
            error = "This Microsoft account does not own Minecraft Java Edition";
            return false;
        }
        if (resp.statusCode != 200) {
            error = "Profile HTTP " + std::to_string(resp.statusCode)
                  + ": " + resp.body;
            return false;
        }

        std::string rawId = JsonGetString(resp.body, "id");
        out.uuid        = DashUuid(rawId);
        out.username    = JsonGetString(resp.body, "name");
        out.accessToken = mcToken.AuthHeader();
        out.expireMs    = mcToken.expireMs;
        if (out.uuid.empty() || out.username.empty()) {
            error = "Minecraft profile response missing uuid or username";
            return false;
        }
        return true;
    }

    // Full login chain
    bool DoFullAuth(DeviceCodeCallback onDeviceCode,
                    JavaSession& out, std::string& error, int timeoutSec) {
        cancelRequested.store(false, std::memory_order_relaxed);
        DevCodeState dc;
        try { dc = RequestDeviceCode(); }
        catch (const std::exception& ex) {
            error = std::string("DeviceCode network error: ") + ex.what();
            return false;
        }

        DeviceCodeInfo info;
        info.userCode        = dc.userCode;
        info.verificationUri = dc.verificationUri;
        info.directUri       = dc.verificationUri + "?otc=" + dc.userCode;
        info.deviceCode      = dc.deviceCode;
        info.expiresMs       = dc.expiresMs;
        info.intervalMs      = dc.intervalMs;
        onDeviceCode(info);

        if (!PollMsaToken(dc, timeoutSec, error)) return false;
        return DoAuthChain(out, error);
    }

    bool DoAuthChain(JavaSession& out, std::string& error) {
        try {
            if (!AuthXblDevice(error))        return false;
            if (!AuthSisu(error))             return false;
            if (!AuthMcLauncherLogin(error))  return false;
            if (!FetchProfile(out, error))    return false;
        } catch (const std::runtime_error& ex) {
            // Network/crypto exceptions carry context; propagate as-is
            error = ex.what();
            return false;
        } catch (const std::exception& ex) {
            error = std::string("Unexpected auth error: ") + ex.what();
            return false;
        } catch (...) {
            error = "Unknown internal error during auth chain";
            return false;
        }
        loggedIn = true;
        return true;
    }

    // Serialisation helpers
    std::string Serialise() const {
        std::ostringstream o;
        o << "{\n"
          << "\"msaAccessToken\":"  << mcauth::JsonStr(msa.accessToken)  << ",\n"
          << "\"msaRefreshToken\":" << mcauth::JsonStr(msa.refreshToken) << ",\n"
          << "\"msaExpireMs\":"     << msa.expireMs              << ",\n"
          << "\"deviceId\":"        << mcauth::JsonStr(deviceId)         << ",\n"
          << "\"deviceKeyPriv\":"   << mcauth::JsonStr(Base64Encode(deviceKeyP256.privateBlob)) << ",\n"
          << "\"deviceKeyPub\":"    << mcauth::JsonStr(Base64Encode(deviceKeyP256.publicBlob))  << "\n"
          << "}";
        return o.str();
    }

    static ECKeyPair RebuildP256(const std::vector<uint8_t>& priv,
                                  const std::vector<uint8_t>& pub) {
        if (pub.size() < sizeof(BCRYPT_ECCKEY_BLOB)) return {};
        const BCRYPT_ECCKEY_BLOB* hdr =
            reinterpret_cast<const BCRYPT_ECCKEY_BLOB*>(pub.data());
        ULONG cbKey = hdr->cbKey;
        if (pub.size() < 8 + (size_t)cbKey * 2) return {};
        std::vector<uint8_t> x(pub.begin()+8, pub.begin()+8+cbKey);
        std::vector<uint8_t> y(pub.begin()+8+cbKey, pub.begin()+8+cbKey*2);

        ECKeyPair kp;
        kp.bitSize = 256; kp.privateBlob = priv; kp.publicBlob = pub;
        kp.x = x; kp.y = y;
        kp.publicKeyDER = BuildSubjectPublicKeyInfoDER(256, x, y);
        return kp;
    }

    bool Deserialise(const std::string& json) {
        msa.accessToken  = JsonGetString(json, "msaAccessToken");
        msa.refreshToken = JsonGetString(json, "msaRefreshToken");
        msa.expireMs     = JsonGetInt(json, "msaExpireMs");
        deviceId         = JsonGetString(json, "deviceId");
        auto priv = Base64Decode(JsonGetString(json, "deviceKeyPriv"));
        auto pub  = Base64Decode(JsonGetString(json, "deviceKeyPub"));
        if (priv.empty() || pub.empty()) return false;
        deviceKeyP256 = RebuildP256(priv, pub);
        return true;
    }
};

JavaAuthManager::JavaAuthManager()  : m_impl(std::make_unique<Impl>()) {}
JavaAuthManager::~JavaAuthManager() = default;

bool JavaAuthManager::Login(DeviceCodeCallback onDeviceCode,
                             JavaSession& out, std::string& error, int timeoutSec)
{
    return m_impl->DoFullAuth(onDeviceCode, out, error, timeoutSec);
}

bool JavaAuthManager::Refresh(JavaSession& out, std::string& error) {
    m_impl->cancelRequested.store(false, std::memory_order_relaxed);
    if (!m_impl->RefreshMsaToken(error)) return false;
    return m_impl->DoAuthChain(out, error);
}

bool JavaAuthManager::IsLoggedIn() const { return m_impl->loggedIn; }

void JavaAuthManager::Logout() {
    m_impl->msa      = {};
    m_impl->javaXsts = {};
    m_impl->mcToken  = {};
    m_impl->loggedIn = false;
}

void JavaAuthManager::RequestCancel() {
    m_impl->cancelRequested.store(true, std::memory_order_release);
    m_impl->cancelCv.notify_all();
}

bool JavaAuthManager::SaveTokens(const std::string& path) const {
    std::ofstream f(path);
    if (!f) return false;
    f << m_impl->Serialise();
    return f.good();
}

bool JavaAuthManager::LoadTokens(const std::string& path) {
    std::ifstream f(path);
    if (!f) return false;
    std::string content((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
    return m_impl->Deserialise(content);
}

} // namespace MCAuth
