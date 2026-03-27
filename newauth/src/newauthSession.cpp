#include "../include/newauth.h"
#include "newauthCrypto.h"
#include "newauthHttp.h"
#include "newauthInternal.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#include <wincodec.h>
#include <sstream>
#include <cstdint>
#include <cstring>
#include <vector>
#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

namespace newauth {

using namespace newauth;

std::string MakeSkinKey(const std::string& uuid) {
    return "mojang_skin_" + UndashUuid(uuid) + ".png";
}

std::string UndashUuid(const std::string& dashed) {
    std::string out;
    out.reserve(32);
    for (char c : dashed) {
        if (c != '-') out += c;
    }
    return out;
}

std::string DashUuid(const std::string& u) {
    if (u.size() < 32) return u;
    return u.substr(0, 8) + "-" + u.substr(8, 4) + "-" + u.substr(12, 4)
         + "-" + u.substr(16, 4) + "-" + u.substr(20);
}

std::string GenerateOfflineUuid(const std::string& username) {
    std::string input = "OfflinePlayer:" + username;
    auto md5 = ComputeMD5(input.data(), input.size());
    if (md5.size() < 16) return "";
    uint8_t hash[16];
    memcpy(hash, md5.data(), 16);

    hash[6] = (hash[6] & 0x0F) | 0x30;
    hash[8] = (hash[8] & 0x3F) | 0x80;

    char hex[33];
    for (int i = 0; i < 16; i++)
        snprintf(hex + i * 2, 3, "%02x", hash[i]);
    hex[32] = '\0';

    return DashUuid(std::string(hex, 32));
}

static uint8_t HexNibble(char c) {
    if (c >= '0' && c <= '9') return (uint8_t)(c - '0');
    if (c >= 'a' && c <= 'f') return (uint8_t)(c - 'a' + 10);
    if (c >= 'A' && c <= 'F') return (uint8_t)(c - 'A' + 10);
    return 0;
}

Uuid128 ParseUuid128(const std::string& dashed) {
    std::string hex = UndashUuid(dashed);
    if (hex.size() != 32) return {};

    Uuid128 result;
    result.hi = 0;
    result.lo = 0;
    for (int i = 0; i < 16; i++) {
        uint8_t byte = (HexNibble(hex[i * 2]) << 4) | HexNibble(hex[i * 2 + 1]);
        if (i < 8)
            result.hi = (result.hi << 8) | byte;
        else
            result.lo = (result.lo << 8) | byte;
    }
    return result;
}

static AuthErrorCode ClassifyHttpStatus(int status) {
    if (status == 401 || status == 403) return AuthErrorCode::InvalidCredentials;
    if (status == 429)                  return AuthErrorCode::RateLimited;
    if (status >= 500 && status < 600)  return AuthErrorCode::ServerUnavailable;
    return AuthErrorCode::HttpError;
}

static bool JoinServerImpl(const std::string& url,
                           const std::string& accessToken,
                           const std::string& undashedUuid,
                           const std::string& serverId,
                           const std::string& errorPrefix,
                           std::string& error)
{
    std::string body = "{\"accessToken\":\"" + JsonEscape(accessToken)
                     + "\",\"selectedProfile\":\"" + JsonEscape(undashedUuid)
                     + "\",\"serverId\":\"" + JsonEscape(serverId) + "\"}";

    try {
        auto resp = HttpPost(url, body, "application/json");

        if (resp.statusCode == 204 || resp.statusCode == 200)
            return true;

        error = errorPrefix + " HTTP " + std::to_string(resp.statusCode);
        if (!resp.body.empty()) {
            std::string msg = JsonGetString(resp.body, "errorMessage");
            if (!msg.empty()) error += ": " + msg;
            else error += " body: " + resp.body.substr(0, 200);
        }
    } catch (const std::exception& e) {
        error = errorPrefix + " network error: " + e.what();
    }
    return false;
}

bool JoinServer(const std::string& accessToken,
                const std::string& undashedUuid,
                const std::string& serverId,
                std::string& error)
{
    return JoinServerImpl(
        "https://sessionserver.mojang.com/session/minecraft/join",
        accessToken, undashedUuid, serverId, "JoinServer", error);
}

static void ParseTextureProperties(const std::string& body, std::string& skinUrl, std::string& capeUrl) {
    size_t propsPos = body.find("\"properties\"");
    if (propsPos == std::string::npos) return;

    size_t texNamePos = body.find("\"textures\"", propsPos);
    if (texNamePos == std::string::npos) return;

    std::string b64Value = JsonGetString(body.substr(texNamePos), "value");
    if (b64Value.empty()) return;

    std::string decoded = Base64DecodeStr(b64Value);
    if (decoded.empty()) return;

    std::string skinObj = JsonRawValue(decoded, "SKIN");
    if (!skinObj.empty())
        skinUrl = JsonGetString(skinObj, "url");

    std::string capeObj = JsonRawValue(decoded, "CAPE");
    if (!capeObj.empty())
        capeUrl = JsonGetString(capeObj, "url");
}

static HasJoinedResult HasJoinedImpl(const std::string& baseUrl,
                                     const std::string& username,
                                     const std::string& serverId,
                                     const std::string& errorPrefix,
                                     std::string& error)
{
    std::string url = baseUrl + "?username="
                    + UrlEncode(username) + "&serverId=" + UrlEncode(serverId);

    HasJoinedResult result;

    try {
        auto resp = HttpGet(url);

        if (resp.statusCode == 200 && !resp.body.empty()) {
            result.success  = true;
            result.uuid     = JsonGetString(resp.body, "id");
            result.username = JsonGetString(resp.body, "name");
            ParseTextureProperties(resp.body, result.skinUrl, result.capeUrl);
            return result;
        }

        result.success = false;
        if (resp.statusCode == 204) {
            error = "Player has not joined (session not found)";
            result.error = { AuthErrorCode::InvalidCredentials, error, 204 };
        } else {
            error = errorPrefix + " HTTP " + std::to_string(resp.statusCode);
            result.error = { ClassifyHttpStatus(resp.statusCode), error, resp.statusCode };
        }
    } catch (const std::exception& e) {
        error = errorPrefix + " network error: " + e.what();
        result.success = false;
        result.error = { AuthErrorCode::NetworkError, error, 0 };
    }
    return result;
}

HasJoinedResult HasJoined(const std::string& username,
                          const std::string& serverId,
                          std::string& error)
{
    return HasJoinedImpl(
        "https://sessionserver.mojang.com/session/minecraft/hasJoined",
        username, serverId, "HasJoined", error);
}

static std::vector<uint8_t> CropSkinTo64x32(const std::vector<uint8_t>& pngData) {
    try {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    bool needUninit = SUCCEEDED(hr);

    IWICImagingFactory*   factory   = nullptr;
    IWICStream*           stream    = nullptr;
    IWICBitmapDecoder*    decoder   = nullptr;
    IWICBitmapFrameDecode*frame     = nullptr;
    IWICFormatConverter*  converter = nullptr;
    IWICStream*           outStream = nullptr;
    IStream*              memStream = nullptr;
    IWICBitmapEncoder*    encoder   = nullptr;
    IWICBitmapFrameEncode*outFrame  = nullptr;

    auto cleanup = [&]() {
        if (outFrame)  outFrame->Release();
        if (encoder)   encoder->Release();
        if (outStream) outStream->Release();
        if (memStream) memStream->Release();
        if (converter) converter->Release();
        if (frame)     frame->Release();
        if (decoder)   decoder->Release();
        if (stream)    stream->Release();
        if (factory)   factory->Release();
        if (needUninit) CoUninitialize();
    };

    hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                          IID_PPV_ARGS(&factory));
    if (FAILED(hr)) { cleanup(); return pngData; }

    #define WIC_CHECK(expr) do { hr = (expr); if (FAILED(hr)) { cleanup(); return pngData; } } while(0)

    WIC_CHECK(factory->CreateStream(&stream));
    WIC_CHECK(stream->InitializeFromMemory((BYTE*)pngData.data(), (DWORD)pngData.size()));
    WIC_CHECK(factory->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand, &decoder));
    WIC_CHECK(decoder->GetFrame(0, &frame));

    UINT width = 0, height = 0;
    WIC_CHECK(frame->GetSize(&width, &height));

    if (width != 64 || height != 64) { cleanup(); return pngData; }

    WIC_CHECK(factory->CreateFormatConverter(&converter));
    WIC_CHECK(converter->Initialize(frame, GUID_WICPixelFormat32bppBGRA,
                         WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom));

    const UINT cropW = 64, cropH = 32;
    const UINT stride = cropW * 4;
    std::vector<BYTE> pixels(stride * cropH);

    WICRect cropRect = { 0, 0, (INT)cropW, (INT)cropH };
    WIC_CHECK(converter->CopyPixels(&cropRect, stride, (UINT)pixels.size(), pixels.data()));

    WIC_CHECK(factory->CreateStream(&outStream));
    hr = CreateStreamOnHGlobal(nullptr, TRUE, &memStream);
    if (FAILED(hr)) { cleanup(); return pngData; }
    WIC_CHECK(outStream->InitializeFromIStream(memStream));

    WIC_CHECK(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder));
    WIC_CHECK(encoder->Initialize(outStream, WICBitmapEncoderNoCache));

    WIC_CHECK(encoder->CreateNewFrame(&outFrame, nullptr));
    WIC_CHECK(outFrame->Initialize(nullptr));
    WIC_CHECK(outFrame->SetSize(cropW, cropH));

    WICPixelFormatGUID pixFmt = GUID_WICPixelFormat32bppBGRA;
    WIC_CHECK(outFrame->SetPixelFormat(&pixFmt));
    WIC_CHECK(outFrame->WritePixels(cropH, stride, (UINT)pixels.size(), pixels.data()));
    WIC_CHECK(outFrame->Commit());
    WIC_CHECK(encoder->Commit());

    STATSTG stat = {};
    WIC_CHECK(memStream->Stat(&stat, STATFLAG_NONAME));
    ULONG pngSize = (ULONG)stat.cbSize.QuadPart;

    #undef WIC_CHECK

    std::vector<uint8_t> result(pngSize);
    LARGE_INTEGER zero = {};
    memStream->Seek(zero, STREAM_SEEK_SET, nullptr);
    memStream->Read(result.data(), pngSize, nullptr);

    cleanup();
    return result;

    } catch (...) {
        return pngData;
    }
}

bool ValidateSkinPng(const uint8_t* data, size_t size) {
    static const uint8_t kPngMagic[8] = { 0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A };

    if (data == nullptr || size < 24)
        return false;
    if (size > kMaxSkinBytes)
        return false;
    if (memcmp(data, kPngMagic, 8) != 0)
        return false;

    uint32_t width  = ((uint32_t)data[16] << 24) | ((uint32_t)data[17] << 16) |
                      ((uint32_t)data[18] << 8)  | (uint32_t)data[19];
    uint32_t height = ((uint32_t)data[20] << 24) | ((uint32_t)data[21] << 16) |
                      ((uint32_t)data[22] << 8)  | (uint32_t)data[23];

    if (width != 64)
        return false;
    if (height != 32 && height != 64)
        return false;

    return true;
}

static std::vector<uint8_t> FetchSkinPngImpl(const std::string& url, bool cropToLCE, std::string& error) {
    if (url.empty()) {
        error = "Empty skin URL";
        return {};
    }

    try {
        auto resp = HttpGet(url);
        if (resp.statusCode == 200 && !resp.body.empty()) {
            auto rawPng = std::vector<uint8_t>(resp.body.begin(), resp.body.end());
            if (!ValidateSkinPng(rawPng.data(), rawPng.size())) {
                error = "FetchSkinPng: invalid PNG data (" + std::to_string(rawPng.size()) + " bytes)";
                return {};
            }
            return cropToLCE ? CropSkinTo64x32(rawPng) : rawPng;
        }
        error = "FetchSkinPng HTTP " + std::to_string(resp.statusCode);
    } catch (const std::exception& e) {
        error = std::string("FetchSkinPng exception: ") + e.what();
    }
    return {};
}

std::vector<uint8_t> FetchSkinPng(const std::string& url, std::string& error) {
    return FetchSkinPngImpl(url, /*cropToLCE=*/true, error);
}

std::vector<uint8_t> FetchSkinPngRaw(const std::string& url, std::string& error) {
    return FetchSkinPngImpl(url, /*cropToLCE=*/false, error);
}

static std::string FetchProfileSkinUrlImpl(const std::string& baseUrl,
                                            const std::string& uuid,
                                            const std::string& errorPrefix,
                                            const std::string& noSkinMsg,
                                            std::string& error)
{
    std::string undashed = UndashUuid(uuid);
    if (undashed.empty()) {
        error = "Empty UUID";
        return "";
    }

    std::string url = baseUrl + undashed;

    try {
        auto resp = HttpGet(url);
        if (resp.statusCode != 200 || resp.body.empty()) {
            error = errorPrefix + " HTTP " + std::to_string(resp.statusCode);
            return "";
        }

        std::string skinUrl, capeUrl;
        ParseTextureProperties(resp.body, skinUrl, capeUrl);
        if (skinUrl.empty())
            error = noSkinMsg;
        return skinUrl;
    } catch (const std::exception& e) {
        error = errorPrefix + " exception: " + e.what();
        return "";
    }
}

std::string FetchProfileSkinUrl(const std::string& uuid, std::string& error) {
    return FetchProfileSkinUrlImpl(
        "https://sessionserver.mojang.com/session/minecraft/profile/",
        uuid, "Profile", "No skin in profile", error);
}

std::string MakeElybySkinKey(const std::string& uuid) {
    return "elyby_skin_" + UndashUuid(uuid) + ".png";
}

bool ElybyJoinServer(const std::string& accessToken,
                     const std::string& undashedUuid,
                     const std::string& serverId,
                     std::string& error)
{
    return JoinServerImpl(
        "https://authserver.ely.by/session/join",
        accessToken, undashedUuid, serverId, "ElybyJoinServer", error);
}

HasJoinedResult ElybyHasJoined(const std::string& username,
                                const std::string& serverId,
                                std::string& error)
{
    return HasJoinedImpl(
        "https://authserver.ely.by/session/hasJoined",
        username, serverId, "ElybyHasJoined", error);
}

std::string ElybyFetchProfileSkinUrl(const std::string& uuid, std::string& error) {
    return FetchProfileSkinUrlImpl(
        "https://authserver.ely.by/session/profile/",
        uuid, "ElybyProfile", "No skin in ely.by profile", error);
}

}
