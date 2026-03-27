#include "../include/newauth.h"
#include "newauthCrypto.h"
#include "newauthHttp.h"
#include "newauthInternal.h"

#include <fstream>
#include <sstream>

namespace newauth {

using namespace newauth;

bool ElybyLogin(const std::string& username, const std::string& password,
                ElybyTokens& outTokens, std::string& error)
{
    std::string clientToken = outTokens.clientToken;
    if (clientToken.empty())
        clientToken = GenerateUUID();

    std::string body = "{\"agent\":{\"name\":\"Minecraft\",\"version\":1}"
                       ",\"username\":" + JsonStr(username) +
                       ",\"password\":" + JsonStr(password) +
                       ",\"clientToken\":" + JsonStr(clientToken) + "}";

    try {
        auto resp = HttpPost("https://authserver.ely.by/auth/authenticate",
                             body, "application/json");

        if (resp.statusCode == 200 && !resp.body.empty()) {
            outTokens.accessToken = JsonGetString(resp.body, "accessToken");
            outTokens.clientToken = JsonGetString(resp.body, "clientToken");

            std::string profile = JsonRawValue(resp.body, "selectedProfile");
            if (!profile.empty()) {
                outTokens.uuid     = JsonGetString(profile, "id");
                outTokens.username = JsonGetString(profile, "name");
            }

            if (outTokens.accessToken.empty()) {
                error = "ElybyLogin: empty accessToken in response";
                return false;
            }
            return true;
        }

        if (resp.statusCode == 401) {
            std::string errMsg = JsonGetString(resp.body, "errorMessage");
            if (errMsg.find("two factor auth") != std::string::npos ||
                errMsg.find("Account protected with two factor auth") != std::string::npos) {
                error = "elyby_2fa_required";
                return false;
            }
            error = "ElybyLogin: invalid credentials";
            if (!errMsg.empty()) error += " (" + errMsg + ")";
            return false;
        }

        error = "ElybyLogin HTTP " + std::to_string(resp.statusCode);
        if (!resp.body.empty()) {
            std::string msg = JsonGetString(resp.body, "errorMessage");
            if (!msg.empty()) error += ": " + msg;
        }
    } catch (const std::exception& e) {
        error = std::string("ElybyLogin network error: ") + e.what();
    }
    return false;
}

bool ElybyRefresh(ElybyTokens& tokens, std::string& error)
{
    std::string body = "{\"accessToken\":" + JsonStr(tokens.accessToken) +
                       ",\"clientToken\":" + JsonStr(tokens.clientToken) + "}";

    try {
        auto resp = HttpPost("https://authserver.ely.by/auth/refresh",
                             body, "application/json");

        if (resp.statusCode == 200 && !resp.body.empty()) {
            tokens.accessToken = JsonGetString(resp.body, "accessToken");
            tokens.clientToken = JsonGetString(resp.body, "clientToken");

            std::string profile = JsonRawValue(resp.body, "selectedProfile");
            if (!profile.empty()) {
                tokens.uuid     = JsonGetString(profile, "id");
                tokens.username = JsonGetString(profile, "name");
            }
            return true;
        }

        error = "ElybyRefresh HTTP " + std::to_string(resp.statusCode);
        if (!resp.body.empty()) {
            std::string msg = JsonGetString(resp.body, "errorMessage");
            if (!msg.empty()) error += ": " + msg;
        }
    } catch (const std::exception& e) {
        error = std::string("ElybyRefresh network error: ") + e.what();
    }
    return false;
}

bool ElybyValidate(const std::string& accessToken, std::string& error)
{
    std::string body = "{\"accessToken\":" + JsonStr(accessToken) + "}";

    try {
        auto resp = HttpPost("https://authserver.ely.by/auth/validate",
                             body, "application/json");
        return (resp.statusCode == 204 || resp.statusCode == 200);
    } catch (const std::exception& e) {
        error = std::string("ElybyValidate network error: ") + e.what();
    }
    return false;
}

bool ElybyLoadTokens(const std::string& path, ElybyTokens& out)
{
    std::ifstream f(path);
    if (!f) return false;
    std::string content((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
    if (content.empty()) return false;

    out.accessToken = JsonGetString(content, "accessToken");
    out.clientToken = JsonGetString(content, "clientToken");
    out.uuid        = JsonGetString(content, "uuid");
    out.username    = JsonGetString(content, "username");
    return !out.accessToken.empty();
}

bool ElybySaveTokens(const std::string& path, const ElybyTokens& tokens)
{
    std::ofstream f(path);
    if (!f) return false;
    f << ElybySerializeTokens(tokens);
    return f.good();
}

std::string ElybySerializeTokens(const ElybyTokens& tokens)
{
    std::ostringstream o;
    o << "{\n";
    o << "\"accessToken\":" << JsonStr(tokens.accessToken) << ",\n";
    o << "\"clientToken\":" << JsonStr(tokens.clientToken) << ",\n";
    o << "\"uuid\":"        << JsonStr(tokens.uuid) << ",\n";
    o << "\"username\":"    << JsonStr(tokens.username) << "\n";
    o << "}";
    return o.str();
}

bool ElybyDeserializeTokens(const std::string& json, ElybyTokens& out)
{
    if (json.empty()) return false;
    out.accessToken = JsonGetString(json, "accessToken");
    out.clientToken = JsonGetString(json, "clientToken");
    out.uuid        = JsonGetString(json, "uuid");
    out.username    = JsonGetString(json, "username");
    return !out.accessToken.empty();
}

}
