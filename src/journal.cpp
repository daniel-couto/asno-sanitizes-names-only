#include "asno.hpp"
#include <sqlite3.h>

namespace asno {
namespace {
class Statement {
    sqlite3* db_;

  public:
    sqlite3_stmt* value = nullptr;
    Statement(sqlite3* db, const char* sql) : db_(db) {
        if (sqlite3_prepare_v2(db, sql, -1, &value, nullptr) != SQLITE_OK)
            throw Error("journal_error", sqlite3_errmsg(db));
    }
    ~Statement() {
        sqlite3_finalize(value);
    }
    void bind(int index, const std::string& text) {
        if (sqlite3_bind_text(value, index, text.c_str(), text.size(), SQLITE_TRANSIENT) != SQLITE_OK)
            throw Error("journal_error", sqlite3_errmsg(db_));
    }
    void bind_int(int index, int64_t integer) {
        if (sqlite3_bind_int64(value, index, integer) != SQLITE_OK)
            throw Error("journal_error", sqlite3_errmsg(db_));
    }
    bool row() {
        int code = sqlite3_step(value);
        if (code == SQLITE_ROW)
            return true;
        if (code != SQLITE_DONE)
            throw Error("journal_error", sqlite3_errmsg(db_));
        return false;
    }
    std::string text(int column) {
        auto value_ptr = sqlite3_column_text(value, column);
        return value_ptr ? reinterpret_cast<const char*>(value_ptr) : "";
    }
};
void execute(sqlite3* db, const char* sql) {
    char* error = nullptr;
    if (sqlite3_exec(db, sql, nullptr, nullptr, &error) != SQLITE_OK) {
        std::string message = error ? error : "SQLite error";
        sqlite3_free(error);
        throw Error("journal_error", message);
    }
}
} // namespace
struct Journal::Impl {
    fs::path directory;
    sqlite3* db = nullptr;
    LockedPath pinned;
    ~Impl() {
        if (db)
            sqlite3_close_v2(db);
    }
};
Journal::Journal(fs::path directory) : impl_(std::make_unique<Impl>()) {
    impl_->directory = absolute_path(directory);
    private_directory(impl_->directory);
    require_local_ntfs(impl_->directory);
    impl_->pinned = lock_path(impl_->directory);
    auto filename = path_text(impl_->directory / L"journal.sqlite3");
    if (sqlite3_open_v2(filename.c_str(), &impl_->db,
                        SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX,
                        nullptr) != SQLITE_OK)
        throw Error("journal_error", "Nao foi possivel abrir diario SQLite.");
    sqlite3_busy_timeout(impl_->db, 3000);
    {
        Statement version(impl_->db, "PRAGMA user_version");
        if (version.row() && sqlite3_column_int(version.value, 0) > 1)
            throw Error("unsupported_schema", "Diario criado por versao futura; downgrade bloqueado.");
    }
    execute(impl_->db, "PRAGMA foreign_keys=ON; PRAGMA trusted_schema=OFF; PRAGMA journal_mode=DELETE; "
                       "PRAGMA synchronous=FULL;");
    execute(impl_->db, "CREATE TABLE IF NOT EXISTS plans(id TEXT PRIMARY KEY,digest TEXT NOT NULL,payload "
                       "TEXT NOT NULL,state TEXT NOT NULL,created TEXT NOT NULL);"
                       "CREATE TABLE IF NOT EXISTS steps(seq INTEGER PRIMARY KEY AUTOINCREMENT,plan_id TEXT "
                       "NOT NULL REFERENCES plans(id),source TEXT NOT NULL,destination TEXT NOT "
                       "NULL,identity TEXT NOT NULL,kind TEXT NOT NULL,state TEXT NOT NULL);"
                       "CREATE TABLE IF NOT EXISTS events(seq INTEGER PRIMARY KEY AUTOINCREMENT,plan_id TEXT "
                       "NOT NULL REFERENCES plans(id),payload TEXT NOT NULL);"
                       "CREATE TABLE IF NOT EXISTS artifacts(identity TEXT PRIMARY KEY,path TEXT NOT NULL);"
                       "CREATE TABLE IF NOT EXISTS profiles(id TEXT NOT NULL,revision INTEGER NOT "
                       "NULL,payload TEXT NOT NULL,PRIMARY KEY(id,revision));"
                       "CREATE TABLE IF NOT EXISTS preferences(key TEXT PRIMARY KEY,payload TEXT NOT NULL); "
                       "PRAGMA user_version=1;");
}
Journal::~Journal() = default;
fs::path Journal::directory() const {
    return impl_->directory;
}
void Journal::store_plan(const Json& plan) {
    Statement statement(impl_->db,
                        "INSERT INTO plans(id,digest,payload,state,created) VALUES(?,?,?,'planned',?)");
    statement.bind(1, plan.at("id"));
    statement.bind(2, plan.at("digest"));
    statement.bind(3, plan.dump());
    statement.bind(4, timestamp());
    statement.row();
}
Json Journal::trusted_plan(const std::string& id, const std::string& digest) {
    Statement statement(impl_->db, "SELECT payload,digest FROM plans WHERE id=?");
    statement.bind(1, id);
    if (!statement.row() || statement.text(1) != digest)
        throw Error("untrusted_plan", "Plano nao registrado neste diario ou digest divergente.");
    auto plan = Json::parse(statement.text(0));
    auto material = plan;
    material.erase("digest");
    if (sha256(material.dump()) != digest)
        throw Error("untrusted_plan", "Integridade do plano interno invalida.");
    return plan;
}
Json Journal::registered_plan(const std::string& id) {
    Statement s(impl_->db, "SELECT digest FROM plans WHERE id=?");
    s.bind(1, id);
    if (!s.row())
        throw Error("unknown_operation", "Operacao nao encontrada.");
    return trusted_plan(id, s.text(0));
}
std::string Journal::plan_state(const std::string& id) {
    Statement s(impl_->db, "SELECT state FROM plans WHERE id=?");
    s.bind(1, id);
    if (!s.row())
        throw Error("unknown_operation", "Operacao nao encontrada.");
    return s.text(0);
}
void Journal::state(const std::string& id, const std::string& state) {
    Statement s(impl_->db, "UPDATE plans SET state=? WHERE id=?");
    s.bind(1, state);
    s.bind(2, id);
    s.row();
}
void Journal::event(const std::string& id, const Json& event) {
    auto payload = event;
    payload["timestamp"] = timestamp();
    Statement s(impl_->db, "INSERT INTO events(plan_id,payload)VALUES(?,?)");
    s.bind(1, id);
    s.bind(2, payload.dump());
    s.row();
}
int64_t Journal::intention(const std::string& id, const fs::path& from, const fs::path& to,
                           const Identity& identity, const std::string& kind) {
    Statement s(
        impl_->db,
        "INSERT INTO steps(plan_id,source,destination,identity,kind,state)VALUES(?,?,?,?,?,'intended')");
    s.bind(1, id);
    s.bind(2, path_text(from));
    s.bind(3, path_text(to));
    s.bind(4, identity.json().dump());
    s.bind(5, kind);
    s.row();
    return sqlite3_last_insert_rowid(impl_->db);
}
void Journal::step_state(int64_t seq, const std::string& state) {
    Statement s(impl_->db, "UPDATE steps SET state=? WHERE seq=?");
    s.bind(1, state);
    s.bind_int(2, seq);
    s.row();
}
Json Journal::steps(const std::string& id) {
    Statement s(
        impl_->db,
        "SELECT seq,source,destination,identity,kind,state FROM steps WHERE plan_id=? ORDER BY seq DESC");
    s.bind(1, id);
    Json result = Json::array();
    while (s.row())
        result.push_back({{"seq", sqlite3_column_int64(s.value, 0)},
                          {"source", s.text(1)},
                          {"destination", s.text(2)},
                          {"identity", Json::parse(s.text(3))},
                          {"kind", s.text(4)},
                          {"state", s.text(5)}});
    return result;
}
Json Journal::history() {
    Statement s(impl_->db, "SELECT id,state,created,digest FROM plans ORDER BY created DESC LIMIT 200");
    Json result = Json::array();
    while (s.row())
        result.push_back(
            {{"id", s.text(0)}, {"state", s.text(1)}, {"created", s.text(2)}, {"digest", s.text(3)}});
    return result;
}
Json Journal::events(const std::string& id) {
    Statement s(impl_->db, "SELECT payload FROM events WHERE plan_id=? ORDER BY seq");
    s.bind(1, id);
    Json result = Json::array();
    while (s.row())
        result.push_back(Json::parse(s.text(0)));
    return result;
}
void Journal::artifact(const fs::path& path) {
    auto locked = lock_path(path);
    Statement s(impl_->db, "INSERT OR REPLACE INTO artifacts(identity,path)VALUES(?,?)");
    s.bind(1, identify(locked.item.value).key);
    s.bind(2, path_text(path));
    s.row();
}
bool Journal::is_artifact(const std::string& identity) {
    Statement s(impl_->db, "SELECT 1 FROM artifacts WHERE identity=?");
    s.bind(1, identity);
    return s.row();
}
void Journal::save_profile(const Json& profile) {
    validate_profile(profile);
    Statement check(impl_->db, "SELECT payload FROM profiles WHERE id=? AND revision=?");
    check.bind(1, profile.at("id"));
    check.bind_int(2, profile.at("revision"));
    if (check.row()) {
        if (Json::parse(check.text(0)) != profile)
            throw Error("profile_revision_conflict",
                        "A revisao ja existe com outro conteudo; incremente revision.");
        return;
    }
    Statement s(impl_->db, "INSERT INTO profiles(id,revision,payload)VALUES(?,?,?)");
    s.bind(1, profile.at("id"));
    s.bind_int(2, profile.at("revision"));
    s.bind(3, profile.dump());
    s.row();
}
Json Journal::profiles() {
    Statement s(impl_->db, "SELECT payload FROM profiles ORDER BY id,revision DESC LIMIT 1000");
    Json result = Json::array();
    while (s.row())
        result.push_back(Json::parse(s.text(0)));
    return result;
}
bool Journal::unresolved(const std::string& excluding) {
    Statement statement(impl_->db,
                        "SELECT 1 FROM plans WHERE id<>? AND state IN "
                        "('executing','recovery_required','reconciling','partially_recovered') LIMIT 1");
    statement.bind(1, excluding);
    return statement.row();
}
Json Journal::preference(const std::string& key, const Json& fallback) {
    Statement s(impl_->db, "SELECT payload FROM preferences WHERE key=?");
    s.bind(1, key);
    if (!s.row())
        return fallback;
    return Json::parse(s.text(0));
}
void Journal::set_preference(const std::string& key, const Json& value) {
    if (value.dump().size() > 32768)
        throw Error("invalid_preference", "Preferencia excede limite.");
    Statement s(impl_->db, "INSERT OR REPLACE INTO preferences(key,payload)VALUES(?,?)");
    s.bind(1, key);
    s.bind(2, value.dump());
    s.row();
}
} // namespace asno
