#pragma once
#include <string>
#include <vector>
#include <map>
#include <cstdint>
#include <chrono>
#include <ctime>
#include <cstdio>
#include <cctype>

namespace mcauth {

inline std::string JsonRawValue(const std::string& json, const std::string& key) {
    std::string search = "\"" + key + "\"";
    size_t pos = 0;
    while ((pos = json.find(search, pos)) != std::string::npos) {
        size_t colon = json.find_first_not_of(" \t\r\n", pos + search.size());
        if (colon == std::string::npos || json[colon] != ':') { pos++; continue; }
        size_t vstart = json.find_first_not_of(" \t\r\n", colon + 1);
        if (vstart == std::string::npos) return "";
        char c = json[vstart];
        if (c == '"') {
            size_t end = vstart + 1;
            while (end < json.size()) {
                if (json[end] == '\\') { end += 2; continue; }
                if (json[end] == '"')  { end++;    break;    }
                end++;
            }
            return json.substr(vstart, end - vstart);
        } else if (c == '{' || c == '[') {
            char open = c, close = (c == '{') ? '}' : ']';
            int depth = 1;
            size_t end = vstart + 1;
            while (end < json.size() && depth > 0) {
                if      (json[end] == open)  depth++;
                else if (json[end] == close) depth--;
                else if (json[end] == '"') {
                    end++;
                    while (end < json.size() && json[end] != '"') {
                        if (json[end] == '\\') end++;
                        end++;
                    }
                }
                end++;
            }
            return json.substr(vstart, end - vstart);
        } else {
            size_t end = json.find_first_of(",}\r\n", vstart);
            if (end == std::string::npos) end = json.size();
            std::string v = json.substr(vstart, end - vstart);
            while (!v.empty() && isspace((unsigned char)v.back())) v.pop_back();
            return v;
        }
    }
    return "";
}

inline std::string JsonUnquote(const std::string& s) {
    if (s.size() >= 2 && s.front() == '"' && s.back() == '"')
        return s.substr(1, s.size() - 2);
    return s;
}

inline std::string JsonGetString(const std::string& json, const std::string& key) {
    return JsonUnquote(JsonRawValue(json, key));
}

inline int64_t JsonGetInt(const std::string& json, const std::string& key) {
    auto s = JsonUnquote(JsonRawValue(json, key));
    if (s.empty()) return 0;
    try { return std::stoll(s); } catch (...) { return 0; }
}

inline std::string JsonFirstArrayObject(const std::string& arrStr) {
    size_t pos = arrStr.find('[');
    if (pos == std::string::npos) return "";
    pos = arrStr.find_first_not_of(" \t\r\n", pos + 1);
    if (pos == std::string::npos || arrStr[pos] == ']') return "";
    if (arrStr[pos] != '{') return "";
    int depth = 1;
    size_t end = pos + 1;
    while (end < arrStr.size() && depth > 0) {
        if      (arrStr[end] == '{') depth++;
        else if (arrStr[end] == '}') depth--;
        else if (arrStr[end] == '"') {
            end++;
            while (end < arrStr.size() && arrStr[end] != '"') {
                if (arrStr[end] == '\\') end++;
                end++;
            }
        }
        end++;
    }
    return arrStr.substr(pos, end - pos);
}

inline std::string JsonNthArrayString(const std::string& arrStr, int n) {
    size_t pos = arrStr.find('[');
    if (pos == std::string::npos) return "";
    pos++;
    int idx = 0;
    while (pos < arrStr.size()) {
        pos = arrStr.find_first_not_of(" \t\r\n,", pos);
        if (pos == std::string::npos || arrStr[pos] == ']') break;
        if (arrStr[pos] == '"') {
            size_t end = pos + 1;
            while (end < arrStr.size()) {
                if (arrStr[end] == '\\') { end += 2; continue; }
                if (arrStr[end] == '"')  { end++;    break;    }
                end++;
            }
            if (idx == n) return arrStr.substr(pos + 1, end - pos - 2);
            pos = end;
            idx++;
        } else {
            pos++;
        }
    }
    return "";
}

inline std::vector<std::string> JsonArrayObjects(const std::string& json) {
    std::vector<std::string> result;
    size_t pos = json.find('[');
    if (pos == std::string::npos) return result;
    ++pos;
    while (pos < json.size()) {
        pos = json.find('{', pos);
        if (pos == std::string::npos) break;
        int depth = 0;
        size_t start = pos;
        for (; pos < json.size(); ++pos) {
            if (json[pos] == '{') ++depth;
            else if (json[pos] == '}') { --depth; if (depth == 0) { ++pos; break; } }
        }
        result.push_back(json.substr(start, pos - start));
    }
    return result;
}

inline std::string UrlEncode(const std::string& s) {
    std::string out;
    out.reserve(s.size() * 3);
    for (unsigned char c : s) {
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out += c;
        } else {
            char buf[4];
            snprintf(buf, sizeof(buf), "%%%02X", c);
            out += buf;
        }
    }
    return out;
}

inline int64_t NowMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

inline std::string BuildFormBody(const std::map<std::string, std::string>& params) {
    std::string body;
    for (auto& kv : params) {
        if (!body.empty()) body += '&';
        body += UrlEncode(kv.first) + '=' + UrlEncode(kv.second);
    }
    return body;
}

inline std::string JsonEscape(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '"')       out += "\\\"";
        else if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else                out += c;
    }
    return out;
}

inline std::string JsonStr(const std::string& s) {
    return "\"" + JsonEscape(s) + "\"";
}

inline int64_t ParseIso8601Ms(const std::string& s) {
    int Y=0, M=0, D=0, h=0, m=0;
    double sec=0.0;
    if (sscanf_s(s.c_str(), "%d-%d-%dT%d:%d:%lf", &Y, &M, &D, &h, &m, &sec) < 6)
        return 0;
    struct tm t = {};
    t.tm_year = Y - 1900;
    t.tm_mon  = M - 1;
    t.tm_mday = D;
    t.tm_hour = h;
    t.tm_min  = m;
    t.tm_sec  = (int)sec;
    t.tm_isdst = 0;
    time_t epoch = _mkgmtime(&t);
    if (epoch == (time_t)-1) return 0;
    int ms = (int)((sec - (int)sec) * 1000.0);
    return (int64_t)epoch * 1000LL + ms;
}

} // namespace mcauth
