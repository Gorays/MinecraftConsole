#include "newauthHttp.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>
#pragma comment(lib, "winhttp.lib")

#include <stdexcept>
#include <string>

namespace newauth {

struct ParsedUrl {
    std::wstring scheme;
    std::wstring host;
    INTERNET_PORT port;
    std::wstring path;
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

struct WinHttpHandle {
    HINTERNET h = nullptr;
    WinHttpHandle() = default;
    explicit WinHttpHandle(HINTERNET handle) : h(handle) {}
    ~WinHttpHandle() { if (h) WinHttpCloseHandle(h); }
    WinHttpHandle(const WinHttpHandle&) = delete;
    WinHttpHandle& operator=(const WinHttpHandle&) = delete;
    WinHttpHandle(WinHttpHandle&& o) noexcept : h(o.h) { o.h = nullptr; }
    operator HINTERNET() const { return h; }
    explicit operator bool() const { return h != nullptr; }
};

static HttpResponse DoRequest(const std::wstring& method,
                              const ParsedUrl& parsed,
                              const std::string& body,
                              const std::string& contentType,
                              const std::map<std::string, std::string>& headers,
                              const std::string& urlForErrors)
{
    bool isHttps = (parsed.scheme == L"https");

    WinHttpHandle session(WinHttpOpen(
        L"newauth/1.0",
        WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0));
    if (!session)
        throw std::runtime_error("WinHttpOpen failed");

    WinHttpSetTimeouts(session, 10000, 10000, 10000, 15000);

    WinHttpHandle connect(WinHttpConnect(session, parsed.host.c_str(), parsed.port, 0));
    if (!connect)
        throw std::runtime_error("WinHttpConnect failed for host: " + WideToUtf8(parsed.host));

    DWORD flags = isHttps ? WINHTTP_FLAG_SECURE : 0;
    WinHttpHandle request(WinHttpOpenRequest(
        connect, method.c_str(), parsed.path.c_str(),
        nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags));
    if (!request)
        throw std::runtime_error("WinHttpOpenRequest failed");

    if (!contentType.empty()) {
        std::wstring ct = L"Content-Type: " + Utf8ToWide(contentType);
        WinHttpAddRequestHeaders(request, ct.c_str(), (DWORD)-1, WINHTTP_ADDREQ_FLAG_ADD);
    }

    for (auto& kv : headers) {
        std::wstring h = Utf8ToWide(kv.first) + L": " + Utf8ToWide(kv.second);
        WinHttpAddRequestHeaders(request, h.c_str(), (DWORD)-1, WINHTTP_ADDREQ_FLAG_ADD);
    }

    BOOL sent = WinHttpSendRequest(
        request,
        WINHTTP_NO_ADDITIONAL_HEADERS, 0,
        body.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(body.c_str()),
        (DWORD)body.size(), (DWORD)body.size(), 0);

    if (!sent || !WinHttpReceiveResponse(request, nullptr))
        throw std::runtime_error("request failed for: " + urlForErrors);

    DWORD statusCode = 0, statusLen = sizeof(statusCode);
    WinHttpQueryHeaders(request,
        WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
        WINHTTP_HEADER_NAME_BY_INDEX,
        &statusCode, &statusLen, WINHTTP_NO_HEADER_INDEX);

    std::string responseBody;
    DWORD bytesAvailable = 0;
    while (WinHttpQueryDataAvailable(request, &bytesAvailable) && bytesAvailable > 0) {
        std::string chunk(bytesAvailable, '\0');
        DWORD bytesRead = 0;
        WinHttpReadData(request, chunk.data(), bytesAvailable, &bytesRead);
        responseBody.append(chunk.data(), bytesRead);
    }

    return { (int)statusCode, std::move(responseBody) };
}

HttpResponse HttpPost(const std::string& url,
                      const std::string& body,
                      const std::string& contentType,
                      const std::map<std::string, std::string>& headers)
{
    return DoRequest(L"POST", ParseUrl(url), body, contentType, headers, url);
}

HttpResponse HttpGet(const std::string& url,
                     const std::map<std::string, std::string>& headers)
{
    return DoRequest(L"GET", ParseUrl(url), "", "", headers, url);
}

}
