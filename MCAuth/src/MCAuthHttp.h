#pragma once
#include <string>
#include <map>

namespace MCAuth {

struct HttpResponse {
    int         statusCode;
    std::string body;
};

// HTTPS POST
HttpResponse HttpPost(const std::string& url,
                      const std::string& body,
                      const std::string& contentType,
                      const std::map<std::string, std::string>& headers = {});

// HTTPS GET
HttpResponse HttpGet(const std::string& url,
                     const std::map<std::string, std::string>& headers = {});

} // namespace MCAuth
