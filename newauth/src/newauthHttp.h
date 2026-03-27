#pragma once
#include <string>
#include <map>

namespace newauth {

struct HttpResponse {
    int         statusCode;
    std::string body;
};

HttpResponse HttpPost(const std::string& url,
                      const std::string& body,
                      const std::string& contentType,
                      const std::map<std::string, std::string>& headers = {});

HttpResponse HttpGet(const std::string& url,
                     const std::map<std::string, std::string>& headers = {});

}
