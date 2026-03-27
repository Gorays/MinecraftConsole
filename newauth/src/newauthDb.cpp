#define _CRT_SECURE_NO_WARNINGS
#include "newauthDb.h"
#include "newauthInternal.h"
#include "../include/newauth.h"
#include "sqlite3.h"
#include <cstdio>
#include <fstream>
#include <sstream>

#ifdef _WIN32
#include <Windows.h>
#endif

static void DbLog(const char* fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
#ifdef _WIN32
    OutputDebugStringA(buf);
#endif
}
#define DB_LOG(msg, ...) DbLog("[authdb] " msg "\n", ##__VA_ARGS__)

namespace newauth {

AuthDb& AuthDb::Get() {
    static AuthDb instance;
    return instance;
}

AuthDb::AuthDb() = default;

AuthDb::~AuthDb() {
    Close();
}

bool AuthDb::Open(const char* dbPath) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_db) return true;

    int rc = sqlite3_open(dbPath, &m_db);
    if (rc != SQLITE_OK) {
        DB_LOG("sqlite3_open('%s') failed: %s", dbPath, sqlite3_errmsg(m_db));
        sqlite3_close(m_db);
        m_db = nullptr;
        return false;
    }

    sqlite3_exec(m_db, "PRAGMA journal_mode=WAL;", nullptr, nullptr, nullptr);

    if (!EnsureTables()) {
        DB_LOG("EnsureTables failed");
        sqlite3_close(m_db);
        m_db = nullptr;
        return false;
    }

    DB_LOG("opened '%s'", dbPath);
    return true;
}

void AuthDb::Close() {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_db) {
        sqlite3_close(m_db);
        m_db = nullptr;
    }
}

bool AuthDb::EnsureTables() {
    const char* sql =
        "CREATE TABLE IF NOT EXISTS accounts ("
        "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  username TEXT NOT NULL,"
        "  uuid TEXT NOT NULL,"
        "  token_key TEXT,"
        "  is_offline INTEGER DEFAULT 0,"
        "  auth_provider TEXT DEFAULT 'mojang'"
        ");"
        "CREATE TABLE IF NOT EXISTS config ("
        "  key TEXT PRIMARY KEY,"
        "  value TEXT"
        ");"
        "CREATE TABLE IF NOT EXISTS tokens ("
        "  key TEXT PRIMARY KEY,"
        "  blob TEXT NOT NULL"
        ");";

    char* err = nullptr;
    int rc = sqlite3_exec(m_db, sql, nullptr, nullptr, &err);
    if (rc != SQLITE_OK) {
        DB_LOG("EnsureTables error: %s", err ? err : "unknown");
        sqlite3_free(err);
        return false;
    }
    return true;
}

bool AuthDb::LoadAccounts(int& activeIndex, std::vector<AccountRow>& accounts) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_db) return false;

    accounts.clear();
    activeIndex = -1;

    {
        sqlite3_stmt* stmt = nullptr;
        int rc = sqlite3_prepare_v2(m_db,
            "SELECT value FROM config WHERE key='activeIndex'", -1, &stmt, nullptr);
        if (rc == SQLITE_OK && sqlite3_step(stmt) == SQLITE_ROW) {
            const char* v = (const char*)sqlite3_column_text(stmt, 0);
            if (v) activeIndex = atoi(v);
        }
        sqlite3_finalize(stmt);
    }

    {
        sqlite3_stmt* stmt = nullptr;
        int rc = sqlite3_prepare_v2(m_db,
            "SELECT id, username, uuid, token_key, is_offline, auth_provider "
            "FROM accounts ORDER BY id", -1, &stmt, nullptr);
        if (rc != SQLITE_OK) {
            DB_LOG("LoadAccounts prepare failed: %s", sqlite3_errmsg(m_db));
            return false;
        }
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            AccountRow row;
            row.id           = sqlite3_column_int(stmt, 0);
            row.username     = (const char*)sqlite3_column_text(stmt, 1);
            row.uuid         = (const char*)sqlite3_column_text(stmt, 2);
            const char* tk   = (const char*)sqlite3_column_text(stmt, 3);
            row.tokenKey     = tk ? tk : "";
            row.isOffline    = sqlite3_column_int(stmt, 4) != 0;
            const char* ap   = (const char*)sqlite3_column_text(stmt, 5);
            row.authProvider = ap ? ap : "mojang";
            accounts.push_back(std::move(row));
        }
        sqlite3_finalize(stmt);
    }

    DB_LOG("LoadAccounts: %d accounts, activeIndex=%d", (int)accounts.size(), activeIndex);
    return true;
}

bool AuthDb::SaveAccounts(int activeIndex, const std::vector<AccountRow>& accounts) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_db) return false;

    char* err = nullptr;
    sqlite3_exec(m_db, "BEGIN TRANSACTION;", nullptr, nullptr, nullptr);

    sqlite3_exec(m_db, "DELETE FROM accounts;", nullptr, nullptr, nullptr);

    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(m_db,
        "INSERT INTO accounts (username, uuid, token_key, is_offline, auth_provider) "
        "VALUES (?, ?, ?, ?, ?)", -1, &stmt, nullptr);
    if (rc != SQLITE_OK) {
        DB_LOG("SaveAccounts prepare failed: %s", sqlite3_errmsg(m_db));
        sqlite3_exec(m_db, "ROLLBACK;", nullptr, nullptr, nullptr);
        return false;
    }

    for (auto& a : accounts) {
        sqlite3_reset(stmt);
        sqlite3_bind_text(stmt, 1, a.username.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, a.uuid.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, a.tokenKey.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt, 4, a.isOffline ? 1 : 0);
        sqlite3_bind_text(stmt, 5, a.authProvider.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(stmt);
    }
    sqlite3_finalize(stmt);

    rc = sqlite3_prepare_v2(m_db,
        "INSERT OR REPLACE INTO config (key, value) VALUES ('activeIndex', ?)",
        -1, &stmt, nullptr);
    if (rc == SQLITE_OK) {
        char buf[32];
        snprintf(buf, sizeof(buf), "%d", activeIndex);
        sqlite3_bind_text(stmt, 1, buf, -1, SQLITE_TRANSIENT);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }

    sqlite3_exec(m_db, "COMMIT;", nullptr, nullptr, &err);
    if (err) { DB_LOG("SaveAccounts commit: %s", err); sqlite3_free(err); return false; }

    DB_LOG("SaveAccounts: saved %d accounts, activeIndex=%d", (int)accounts.size(), activeIndex);
    return true;
}

bool AuthDb::SaveTokenBlob(const std::string& key, const std::string& blob) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_db) return false;

    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(m_db,
        "INSERT OR REPLACE INTO tokens (key, blob) VALUES (?, ?)",
        -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return false;

    sqlite3_bind_text(stmt, 1, key.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, blob.c_str(), -1, SQLITE_TRANSIENT);
    rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return rc == SQLITE_DONE;
}

std::string AuthDb::LoadTokenBlob(const std::string& key) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_db) return "";

    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(m_db,
        "SELECT blob FROM tokens WHERE key=?", -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return "";

    sqlite3_bind_text(stmt, 1, key.c_str(), -1, SQLITE_TRANSIENT);
    std::string result;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        const char* v = (const char*)sqlite3_column_text(stmt, 0);
        if (v) result = v;
    }
    sqlite3_finalize(stmt);
    return result;
}

bool AuthDb::DeleteTokenBlob(const std::string& key) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_db) return false;

    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(m_db,
        "DELETE FROM tokens WHERE key=?", -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return false;

    sqlite3_bind_text(stmt, 1, key.c_str(), -1, SQLITE_TRANSIENT);
    rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return rc == SQLITE_DONE;
}

bool AuthDb::MigrateFromJson(const char* jsonPath) {
    std::ifstream f(jsonPath);
    if (!f) return false;

    DB_LOG("MigrateFromJson: found '%s', importing...", jsonPath);

    std::string content((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
    f.close();

    int activeIndex = (int)JsonGetInt(content, "activeIndex");

    std::vector<AccountRow> accounts;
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
        AccountRow row;
        row.username     = JsonGetString(obj, "username");
        row.uuid         = JsonGetString(obj, "uuid");
        row.tokenKey     = JsonGetString(obj, "tokenFile");
        row.isOffline    = (JsonRawValue(obj, "isOffline") == "true");
        row.authProvider = JsonGetString(obj, "authProvider");
        if (row.authProvider.empty())
            row.authProvider = row.isOffline ? "offline" : "mojang";
        if (!row.tokenKey.empty() || row.isOffline)
            accounts.push_back(std::move(row));
    }

    if (!SaveAccounts(activeIndex, accounts)) {
        DB_LOG("MigrateFromJson: SaveAccounts failed");
        return false;
    }

    for (auto& acct : accounts) {
        if (acct.tokenKey.empty() || acct.isOffline) continue;
        std::ifstream tf(acct.tokenKey);
        if (!tf) continue;
        std::string tokenContent((std::istreambuf_iterator<char>(tf)),
                                  std::istreambuf_iterator<char>());
        tf.close();
        if (!tokenContent.empty()) {
            SaveTokenBlob(acct.tokenKey, tokenContent);
            DB_LOG("MigrateFromJson: imported token '%s'", acct.tokenKey.c_str());
        }
    }

    std::string backupPath = std::string(jsonPath) + ".migrated";
    std::rename(jsonPath, backupPath.c_str());
    DB_LOG("MigrateFromJson: done, renamed '%s' -> '%s'", jsonPath, backupPath.c_str());

    return true;
}

}
