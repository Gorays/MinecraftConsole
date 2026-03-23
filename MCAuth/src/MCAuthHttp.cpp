#include "MCAuthHttp.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>
#pragma comment(lib, "winhttp.lib")

#include <stdexcept>
#include <string>

namespace MCAuth {

// Internal URL parser

struct ParsedUrl {
    std::wstring scheme;   // L"https"
    std::wstring host;
    INTERNET_PORT port;
    std::wstring path;     // includes query string
};

static std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring w(len, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), w.data(), len);
    return w;
}

static std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), s.data(), len, nullptr, nullptr);
    return s;
}

static ParsedUrl ParseUrl(const std::string& url) {
    std::wstring wurl = Utf8ToWide(url);

    URL_COMPONENTS uc = {};
    uc.dwStructSize = sizeof(uc);

    wchar_t scheme[16] = {}, host[256] = {}, path[2048] = {};
    uc.lpszScheme   = scheme;   uc.dwSchemeLength   = _countof(scheme);
    uc.lpszHostName = host;     uc.dwHostNameLength = _countof(host);
    uc.lpszUrlPath  = path;     uc.dwUrlPathLength  = _countof(path);

    if (!WinHttpCrackUrl(wurl.c_str(), (DWORD)wurl.size(), 0, &uc))
        throw std::runtime_error("ParseUrl: WinHttpCrackUrl failed for: " + url);

    ParsedUrl p;
    p.scheme = scheme;
    p.host   = host;
    p.port   = uc.nPort;
    p.path   = path;
    if (p.path.empty()) p.path = L"/";
    return p;
}

HttpResponse HttpPost(const std::string& url,
                      const std::string& body,
                      const std::string& contentType,
                      const std::map<std::string, std::string>& headers)
{
    ParsedUrl parsed = ParseUrl(url);
    bool isHttps = (parsed.scheme == L"https");

    HINTERNET hSession = WinHttpOpen(
        L"MCAuth/1.0",
        WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0);
    if (!hSession)
        throw std::runtime_error("HttpPost: WinHttpOpen failed");

    // Set explicit timeouts to avoid blocking the caller indefinitely
    // (DNS resolve=10s, connect=10s, send=10s, receive=15s)
    WinHttpSetTimeouts(hSession, 10000, 10000, 10000, 15000);

    HINTERNET hConnect = WinHttpConnect(hSession, parsed.host.c_str(), parsed.port, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        throw std::runtime_error("HttpPost: WinHttpConnect failed for host: " + WideToUtf8(parsed.host));
    }

    DWORD flags = isHttps ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hRequest = WinHttpOpenRequest(
        hConnect,
        L"POST",
        parsed.path.c_str(),
        nullptr,
        WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES,
        flags);
    if (!hRequest) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        throw std::runtime_error("HttpPost: WinHttpOpenRequest failed");
    }

    // Add Content-Type
    std::wstring ct = L"Content-Type: " + Utf8ToWide(contentType);
    WinHttpAddRequestHeaders(hRequest, ct.c_str(), (DWORD)-1, WINHTTP_ADDREQ_FLAG_ADD);

    // Add extra headers
    for (auto& kv : headers) {
        std::wstring h = Utf8ToWide(kv.first) + L": " + Utf8ToWide(kv.second);
        WinHttpAddRequestHeaders(hRequest, h.c_str(), (DWORD)-1, WINHTTP_ADDREQ_FLAG_ADD);
    }

    BOOL sent = WinHttpSendRequest(
        hRequest,
        WINHTTP_NO_ADDITIONAL_HEADERS, 0,
        const_cast<char*>(body.c_str()), (DWORD)body.size(),
        (DWORD)body.size(),
        0);

    if (!sent || !WinHttpReceiveResponse(hRequest, nullptr)) {
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        throw std::runtime_error("HttpPost: request failed for: " + url);
    }

    // Read status code
    DWORD statusCode = 0;
    DWORD statusLen  = sizeof(statusCode);
    WinHttpQueryHeaders(hRequest,
        WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
        WINHTTP_HEADER_NAME_BY_INDEX,
        &statusCode, &statusLen, WINHTTP_NO_HEADER_INDEX);

    // Read body
    std::string responseBody;
    DWORD bytesAvailable = 0;
    while (WinHttpQueryDataAvailable(hRequest, &bytesAvailable) && bytesAvailable > 0) {
        std::string chunk(bytesAvailable, '\0');
        DWORD bytesRead = 0;
        WinHttpReadData(hRequest, chunk.data(), bytesAvailable, &bytesRead);
        responseBody.append(chunk.data(), bytesRead);
    }

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);

    return { (int)statusCode, std::move(responseBody) };
}

HttpResponse HttpGet(const std::string& url,
                     const std::map<std::string, std::string>& headers)
{
    ParsedUrl parsed = ParseUrl(url);
    bool isHttps = (parsed.scheme == L"https");

    HINTERNET hSession = WinHttpOpen(L"MCAuth/1.0",
        WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession)
        throw std::runtime_error("HttpGet: WinHttpOpen failed");

    // Set explicit timeouts to avoid blocking the caller indefinitely
    // (DNS resolve=10s, connect=10s, send=10s, receive=15s)
    WinHttpSetTimeouts(hSession, 10000, 10000, 10000, 15000);

    HINTERNET hConnect = WinHttpConnect(hSession, parsed.host.c_str(), parsed.port, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        throw std::runtime_error("HttpGet: WinHttpConnect failed");
    }

    DWORD flags = isHttps ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"GET",
        parsed.path.c_str(), nullptr,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!hRequest) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        throw std::runtime_error("HttpGet: WinHttpOpenRequest failed");
    }

    for (auto& kv : headers) {
        std::wstring h = Utf8ToWide(kv.first) + L": " + Utf8ToWide(kv.second);
        WinHttpAddRequestHeaders(hRequest, h.c_str(), (DWORD)-1, WINHTTP_ADDREQ_FLAG_ADD);
    }

    if (!WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                            WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(hRequest, nullptr))
    {
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        throw std::runtime_error("HttpGet: request failed for: " + url);
    }

    DWORD statusCode = 0, statusLen = sizeof(statusCode);
    WinHttpQueryHeaders(hRequest,
        WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
        WINHTTP_HEADER_NAME_BY_INDEX,
        &statusCode, &statusLen, WINHTTP_NO_HEADER_INDEX);

    std::string responseBody;
    DWORD bytesAvailable = 0;
    while (WinHttpQueryDataAvailable(hRequest, &bytesAvailable) && bytesAvailable > 0) {
        std::string chunk(bytesAvailable, '\0');
        DWORD bytesRead = 0;
        WinHttpReadData(hRequest, chunk.data(), bytesAvailable, &bytesRead);
        responseBody.append(chunk.data(), bytesRead);
    }

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);

    return { (int)statusCode, std::move(responseBody) };
}

} // namespace MCAuth
