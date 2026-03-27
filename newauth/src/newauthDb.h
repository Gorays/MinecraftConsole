#pragma once

#include <string>
#include <vector>
#include <mutex>

struct sqlite3;

namespace newauth {

struct AccountRow {
    int         id = 0;
    std::string username;
    std::string uuid;
    std::string tokenKey;
    bool        isOffline = false;
    std::string authProvider;
};

class AuthDb {
public:
    static AuthDb& Get();

    AuthDb(const AuthDb&) = delete;
    AuthDb& operator=(const AuthDb&) = delete;

    bool Open(const char* dbPath = "newauth.db");
    void Close();

    bool LoadAccounts(int& activeIndex, std::vector<AccountRow>& accounts);
    bool SaveAccounts(int activeIndex, const std::vector<AccountRow>& accounts);

    bool        SaveTokenBlob(const std::string& key, const std::string& blob);
    std::string LoadTokenBlob(const std::string& key);
    bool        DeleteTokenBlob(const std::string& key);

    bool MigrateFromJson(const char* jsonPath = "java_accounts.json");

private:
    AuthDb();
    ~AuthDb();

    bool EnsureTables();

    sqlite3*   m_db = nullptr;
    std::mutex m_mutex;
};

}
