#include "google_desktop.h"
#include "jsonl.h"

#include <algorithm>
#include <cmath>
#include <climits>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fcntl.h>
#include <map>
#include <mutex>
#include <sys/stat.h>
#include <unordered_set>
#include <unistd.h>
#ifdef AP_HAVE_SQLITE
#include <sqlite3.h>
#endif

namespace ap {
namespace {

class JsonSyntax {
    const std::string& text;
    std::size_t pos = 0;
    void space() {
        while (pos < text.size() && (text[pos] == ' ' || text[pos] == '\t' ||
               text[pos] == '\r' || text[pos] == '\n')) ++pos;
    }
    bool take(char c) {
        space();
        if (pos == text.size() || text[pos] != c) return false;
        ++pos;
        return true;
    }
    bool digit() const { return pos < text.size() && text[pos] >= '0' && text[pos] <= '9'; }
    bool string() {
        if (!take('"')) return false;
        while (pos < text.size()) {
            unsigned char c = text[pos++];
            if (c == '"') return true;
            if (c < 32) return false;
            if (c != '\\') continue;
            if (pos == text.size()) return false;
            char escape = text[pos++];
            if (escape == 'u') {
                for (int i = 0; i < 4; ++i) {
                    if (pos == text.size()) return false;
                    char h = text[pos++];
                    if (!((h >= '0' && h <= '9') || (h >= 'a' && h <= 'f') ||
                          (h >= 'A' && h <= 'F'))) return false;
                }
            } else if (std::string("\"\\/bfnrt").find(escape) == std::string::npos) return false;
        }
        return false;
    }
    bool value(int depth) {
        if (depth > 64) return false;
        space();
        if (pos == text.size()) return false;
        char c = text[pos];
        if (c == '"') return string();
        if (c == '{' || c == '[') {
            ++pos;
            const char close = c == '{' ? '}' : ']';
            if (take(close)) return true;
            for (;;) {
                if (c == '{' && (!string() || !take(':'))) return false;
                if (!value(depth + 1)) return false;
                if (take(close)) return true;
                if (!take(',')) return false;
            }
        }
        for (const char* literal : {"true", "false", "null"}) {
            const std::string word(literal);
            if (text.compare(pos, word.size(), word) == 0) { pos += word.size(); return true; }
        }
        if (c == '-') ++pos;
        if (!digit()) return false;
        if (text[pos] == '0') ++pos;
        else while (digit()) ++pos;
        if (pos < text.size() && text[pos] == '.') {
            ++pos;
            if (!digit()) return false;
            while (digit()) ++pos;
        }
        if (pos < text.size() && (text[pos] == 'e' || text[pos] == 'E')) {
            ++pos;
            if (pos < text.size() && (text[pos] == '+' || text[pos] == '-')) ++pos;
            if (!digit()) return false;
            while (digit()) ++pos;
        }
        return true;
    }
public:
    explicit JsonSyntax(const std::string& s) : text(s) {}
    bool valid() { if (!value(0)) return false; space(); return pos == text.size(); }
};

bool unique_keys(const Json& j) {
    if (j.kind == Json::OBJ) {
        std::vector<std::string> keys;
        for (const auto& kv : j.obj) {
            keys.push_back(kv.first);
            if (!unique_keys(kv.second)) return false;
        }
        std::sort(keys.begin(), keys.end());
        if (std::adjacent_find(keys.begin(), keys.end()) != keys.end()) return false;
    } else if (j.kind == Json::ARR) {
        for (const auto& child : j.arr) if (!unique_keys(child)) return false;
    }
    return true;
}

bool document(const std::string& body, Json& j) {
    // jsonl's general-purpose parser accepts trailing bytes and non-JSON strtod forms.
    return body.size() <= google_desktop_max_bytes && JsonSyntax(body).valid() &&
           json_parse(body.c_str(), body.size(), j) && j.kind == Json::OBJ && unique_keys(j);
}

bool integer(const Json* j, int low, int high, int& out) {
    if (!j || j->kind != Json::NUM || !std::isfinite(j->num) ||
        j->num < low || j->num > high || std::floor(j->num) != j->num) return false;
    out = static_cast<int>(j->num);
    return true;
}

bool boolean(const Json& j, const char* key) {
    const Json* v = j.at(key);
    return v && v->kind == Json::BOOL && v->boolean;
}

int digits(const std::string& s, std::size_t start, std::size_t n) {
    if (start + n > s.size()) return -1;
    int result = 0;
    for (std::size_t i = start; i < start + n; ++i) {
        if (s[i] < '0' || s[i] > '9') return -1;
        result = result * 10 + s[i] - '0';
    }
    return result;
}

bool calendar(int y, int m, int d, int h, int min, int sec) {
    if (y < 1970 || y > 9999 || m < 1 || m > 12 || d < 1 || h < 0 || h > 23 ||
        min < 0 || min > 59 || sec < 0 || sec > 59) return false;
    const int days[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    const bool leap = y % 4 == 0 && (y % 100 != 0 || y % 400 == 0);
    return d <= days[m - 1] + (m == 2 && leap ? 1 : 0);
}

double local_log_time(const std::string& s) {
    for (std::size_t p = 0; p + 19 <= s.size() && p < 64; ++p) {
        if (s[p + 8] != '-' || s[p + 15] != '.') continue;
        if (p && s[p - 1] >= '0' && s[p - 1] <= '9') continue;
        int y = digits(s,p,4), m = digits(s,p+4,2), d = digits(s,p+6,2);
        int h = digits(s,p+9,2), min = digits(s,p+11,2), sec = digits(s,p+13,2);
        int millis = digits(s,p+16,3);
        if (millis < 0 || !calendar(y,m,d,h,min,sec)) continue;
        if (p + 19 < s.size() && s[p + 19] >= '0' && s[p + 19] <= '9') continue;
        std::tm t{};
        t.tm_year = y - 1900; t.tm_mon = m - 1; t.tm_mday = d;
        t.tm_hour = h; t.tm_min = min; t.tm_sec = sec; t.tm_isdst = -1;
        std::time_t epoch = std::mktime(&t);
        if (epoch <= 0 || t.tm_year != y - 1900 || t.tm_mon != m - 1 || t.tm_mday != d ||
            t.tm_hour != h || t.tm_min != min || t.tm_sec != sec) continue;
        return static_cast<double>(epoch) + millis / 1000.0;
    }
    return 0;
}

double utc_reset(const Json* j) {
    if (!j || j->kind != Json::STR) return 0;
    const auto& s = j->str;
    if (s.size() < 20 || s[4] != '-' || s[7] != '-' || s[10] != 'T' ||
        s[13] != ':' || s[16] != ':' || s.back() != 'Z') return 0;
    if (!calendar(digits(s,0,4),digits(s,5,2),digits(s,8,2),digits(s,11,2),
                  digits(s,14,2),digits(s,17,2))) return 0;
    if (s.size() != 20) {
        if (s.size() < 22 || s[19] != '.') return 0;
        for (std::size_t i = 20; i + 1 < s.size(); ++i)
            if (s[i] < '0' || s[i] > '9') return 0;
    }
    return json_date(*j);
}

std::string trim_end(std::string s) {
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.pop_back();
    return s;
}

void forget_task(GeminiLogState& state) {
    state.partial.clear(); state.dropping_line = false;
    state.state_known = false; state.event_at = 0; state.last_log_at = 0;
}

void gemini_line(GeminiLogState& state, const std::string& line) {
    state.last_log_at = std::max(state.last_log_at, local_log_time(line));
    GeminiLogEvent e;
    if (!parse_gemini_desktop_line(line, e)) return;
    if (e.kind == GeminiLogEvent::QUOTA) {
        if (e.timestamp >= state.quota_at) {
            state.blocked_modes = e.blocked_modes; state.quota_at = e.timestamp;
        }
        return;
    }
    if (e.timestamp < state.event_at) return;
    state.event_at = e.timestamp;
    state.state_known = true;
    switch (e.kind) {
        case GeminiLogEvent::STARTED:
        case GeminiLogEvent::PLAN_RECEIVED: state.state = ST_WORKING; break;
        case GeminiLogEvent::ENDED_FAILED: state.state = ST_FAILED; break;
        default: state.state = ST_RESTING; break;
    }
}

std::string workspace_path(const Json& j) {
    const std::string* value = j.kind == Json::STR ? &j.str : j.str_at("path");
    if (!value) value = j.str_at("uri");
    if (!value || value->size() > 4096) return {};
    std::string path = *value;
    bool uri = false;
    if (path.compare(0, 7, "file://") == 0) {
        uri = true;
        path.erase(0, 7);
        if (path.compare(0, 10, "localhost/") == 0) path.erase(0, 9);
    }
    if (path.empty() || path.front() != '/') return {};
    if (uri) {
        std::string decoded;
        auto hex = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            return -1;
        };
        for (std::size_t i = 0; i < path.size(); ++i) {
            if (path[i] == '%' && i + 2 < path.size()) {
                int a = hex(path[i+1]), b = hex(path[i+2]);
                if (a < 0 || b < 0) return {};
                decoded += static_cast<char>(a * 16 + b); i += 2;
            } else if (path[i] == '%') return {};
            else decoded += path[i];
        }
        path = std::move(decoded);
    }
    for (unsigned char c : path) if (c < 32 || c == 127) return {};
    return path;
}

double activity(const Json& j, const char* key) {
    double ts = json_date_at(j,key);
    return std::isfinite(ts) && ts > 0 ? ts : 0;
}

struct LogCursor {
    std::string path;
    dev_t device = 0;
    ino_t inode = 0;
    off_t offset = 0;
    std::string anchor;
    GeminiLogState state;
};

bool newest_log(const std::string& root, std::string& path) {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::directory_iterator it(root, ec), end;
    if (ec) return false;
    timespec latest{};
    std::size_t inspected = 0;
    for (; it != end && !ec && inspected < 4096; it.increment(ec), ++inspected) {
        std::string name = it->path().filename().string();
        if (name.compare(0,10,"diagnostic") != 0 || name.size() < 14 ||
            name.compare(name.size()-4,4,".log") != 0) continue;
        struct stat st{};
        const std::string candidate = it->path().string();
        if (lstat(candidate.c_str(),&st) || !S_ISREG(st.st_mode) || st.st_uid != getuid()) continue;
#if defined(__APPLE__)
        timespec modified = st.st_mtimespec;
#else
        timespec modified = st.st_mtim;
#endif
        if (path.empty() || modified.tv_sec > latest.tv_sec ||
            (modified.tv_sec == latest.tv_sec && modified.tv_nsec > latest.tv_nsec) ||
            (modified.tv_sec == latest.tv_sec && modified.tv_nsec == latest.tv_nsec && candidate > path)) {
            path = candidate; latest = modified;
        }
    }
    return !ec && inspected < 4096;
}

bool read_gemini_log(const std::string& root, LogCursor& cursor, bool& source) {
    std::string path;
    if (!newest_log(root,path)) { forget_task(cursor.state); return false; }
    source = !path.empty();
    if (path.empty()) { forget_task(cursor.state); cursor.path.clear(); return true; }
    int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) { forget_task(cursor.state); return false; }
    struct Close { int fd; ~Close() { close(fd); } } close_fd{fd};
    struct stat st{};
    if (fstat(fd,&st) || !S_ISREG(st.st_mode) || st.st_uid != getuid() || st.st_size < 0) {
        forget_task(cursor.state); return false;
    }
    bool reset = path != cursor.path || st.st_dev != cursor.device || st.st_ino != cursor.inode ||
                 st.st_size < cursor.offset;
    if (!reset && !cursor.anchor.empty()) {
        std::string anchor(cursor.anchor.size(),'\0');
        ssize_t n = pread(fd,&anchor[0],anchor.size(),cursor.offset - static_cast<off_t>(anchor.size()));
        if (n != static_cast<ssize_t>(anchor.size()) || anchor != cursor.anchor) reset = true;
    }
    off_t begin = reset ? 0 : cursor.offset;
    if (st.st_size - begin > static_cast<off_t>(google_desktop_max_bytes)) {
        begin = st.st_size - static_cast<off_t>(google_desktop_max_bytes); reset = true;
    }
    std::string bytes(static_cast<std::size_t>(st.st_size - begin),'\0');
    std::size_t got = 0;
    while (got < bytes.size()) {
        ssize_t n = pread(fd,&bytes[got],bytes.size()-got,begin+static_cast<off_t>(got));
        if (n <= 0) { forget_task(cursor.state); cursor.path.clear(); return false; }
        got += static_cast<std::size_t>(n);
    }
    struct stat after{};
    if (fstat(fd,&after) || after.st_size < st.st_size) {
        forget_task(cursor.state); cursor.path.clear(); return false;
    }
    consume_gemini_desktop_bytes(cursor.state,bytes,reset,reset && begin > 0);
    cursor.path = path; cursor.device = st.st_dev; cursor.inode = st.st_ino; cursor.offset = st.st_size;
    cursor.anchor.assign(static_cast<std::size_t>(std::min<off_t>(64,cursor.offset)),'\0');
    if (!cursor.anchor.empty() && pread(fd,&cursor.anchor[0],cursor.anchor.size(),
        cursor.offset-static_cast<off_t>(cursor.anchor.size())) != static_cast<ssize_t>(cursor.anchor.size())) {
        forget_task(cursor.state); cursor.path.clear(); return false;
    }
    return true;
}

}

bool parse_gemini_desktop_line(const std::string& line, GeminiLogEvent& event) {
    event = {};
    if (line.size() > 64 * 1024) return false;
    double timestamp = local_log_time(line);
    if (!timestamp) return false;
    const std::string marker = "[AppFlow] agentModeTask: ";
    std::size_t at = line.find(marker);
    if (at != std::string::npos) {
        const std::string action = trim_end(line.substr(at + marker.size()));
        if (action == "started") event.kind = GeminiLogEvent::STARTED;
        else if (action == "planReceived") event.kind = GeminiLogEvent::PLAN_RECEIVED;
        else if (action == "succeeded") event.kind = GeminiLogEvent::SUCCEEDED;
        else if (action == "ended (success=true)") event.kind = GeminiLogEvent::ENDED_OK;
        else if (action == "ended (success=false)") event.kind = GeminiLogEvent::ENDED_FAILED;
        else return false;
    } else {
        const std::string prefix = "Quota info updated, ";
        at = line.find(prefix);
        if (at == std::string::npos) return false;
        const std::string tail = trim_end(line.substr(at + prefix.size()));
        std::size_t p = 0;
        int count = 0;
        while (p < tail.size() && tail[p] >= '0' && tail[p] <= '9') {
            int digit = tail[p++] - '0';
            if (count > (INT_MAX - digit) / 10) return false;
            count = count * 10 + digit;
        }
        if (!p || tail.substr(p) != " modes over quota") return false;
        event.kind = GeminiLogEvent::QUOTA; event.blocked_modes = count;
    }
    event.timestamp = timestamp;
    return true;
}

void consume_gemini_desktop_bytes(GeminiLogState& state, const std::string& bytes,
                                 bool discontinuity, bool cut_first_line) {
    if (discontinuity) forget_task(state);
    if (cut_first_line) { state.partial.clear(); state.dropping_line = true; }
    if (bytes.size() > google_desktop_max_bytes) { forget_task(state); return; }
    std::size_t begin = 0;
    while (begin < bytes.size()) {
        std::size_t newline = bytes.find('\n',begin);
        std::size_t end = newline == std::string::npos ? bytes.size() : newline;
        if (!state.dropping_line) {
            if (state.partial.size() + end - begin <= 64 * 1024) state.partial.append(bytes,begin,end-begin);
            else { forget_task(state); state.dropping_line = true; }
        }
        if (newline == std::string::npos) break;
        if (!state.dropping_line) gemini_line(state,state.partial);
        state.partial.clear(); state.dropping_line = false;
        begin = newline + 1;
    }
}

#ifdef AP_HAVE_SQLITE
/// Gemini 桌面 App 自己的会话目录：Core Data 库
/// `~/Library/Caches/com.google.GeminiMacOS/Gemini/<账号>/ChatInfo2.store`。
/// 明文列只有会话 id、时间、以及一条消息是不是你发的；标题与正文都在
/// ZENCRYPTEDPROTOBYTES 里——那是 2EBAFECA 魔数的密文，密钥锁在它自己的私有
/// 钥匙串组（Gemini Safe Storage / Gemini Keys）。本面板一列都不读那一列、不解密，
/// 所以行上给的是 id 尾号而不是会话标题（读标题要么弹系统授权、要么碰私聊内容）。
struct GeminiChatRow {
    std::string uuid;
    double updated = 0;
    int messages = 0;
    int turns = 0;
    double first = 0;
};

/// Core Data 的时间戳是「自 2001-01-01 起的秒」，不是 unix 秒。
static const double kCoreDataEpoch = 978307200.0;

/// 行上的短标签：去掉 `c_` 前缀取前 8 位，够让人认出是哪一条，也不带任何内容。
std::string gemini_chat_label(const std::string& uuid) {
    std::string t = uuid.compare(0, 2, "c_") == 0 ? uuid.substr(2) : uuid;
    if (t.size() > 8) t = t.substr(0, 8);
    return t;
}

/// 至多每 20 秒真读一次库：扫描是 3 秒一轮，每轮开库跑三个子查询纯白烧。
bool gemini_chat_rows(const std::string& home, double now, std::vector<GeminiChatRow>& out) {
    static std::mutex cm;
    static std::vector<GeminiChatRow> cached;
    static std::string cached_path;
    static std::time_t cached_mtime = 0;
    static double cached_at = 0;
    std::lock_guard<std::mutex> lock(cm);
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path root(home + "/Library/Caches/com.google.GeminiMacOS/Gemini");
    std::string best;
    std::time_t best_mtime = 0;
    if (!fs::is_directory(root, ec)) return false;
    for (const fs::directory_entry& acc : fs::directory_iterator(root, ec)) {
        if (!acc.is_directory(ec)) continue;
        const std::string cand = (acc.path() / "ChatInfo2.store").string();
        struct stat st{};
        if (stat(cand.c_str(), &st) || !S_ISREG(st.st_mode) || st.st_uid != getuid()) continue;
        if (st.st_mtime > best_mtime) { best_mtime = st.st_mtime; best = cand; }
    }
    if (best.empty()) return false;
    if (best == cached_path && best_mtime == cached_mtime && now - cached_at < 20.0) {
        out = cached;
        return !out.empty();
    }
    std::vector<GeminiChatRow> rows;
    sqlite3* db = nullptr;
    if (sqlite3_open_v2(best.c_str(), &db, SQLITE_OPEN_READONLY | SQLITE_OPEN_FULLMUTEX,
                        nullptr) != SQLITE_OK) {
        if (db) sqlite3_close(db);
        return false;
    }
    sqlite3_busy_timeout(db, 250);
    sqlite3_exec(db, "PRAGMA query_only=1;", nullptr, nullptr, nullptr);
    // 库是 WAL：只读打开靠得着现成的 -shm。取不到（比如刚被回收）就整路退化成
    // 「没有会话级信息」，不拿旧缓存冒充新读数。
    const char* sql =
        "select i.ZCHATUUID, i.ZLASTUPDATEDTIME,"
        " (select count(*) from ZCHATMESSAGESTOREDMODEL m where m.ZCHATUUID=i.ZCHATUUID),"
        " (select coalesce(sum(m.ZISUSERTURN),0) from ZCHATMESSAGESTOREDMODEL m where m.ZCHATUUID=i.ZCHATUUID),"
        " (select min(m.ZCREATEDTIME) from ZCHATMESSAGESTOREDMODEL m where m.ZCHATUUID=i.ZCHATUUID)"
        " from ZCHATINFOSTOREDMODEL i order by i.ZLASTUPDATEDTIME desc limit 60;";
    sqlite3_stmt* st = nullptr;
    const bool ok = sqlite3_prepare_v2(db, sql, -1, &st, nullptr) == SQLITE_OK;
    while (ok && sqlite3_step(st) == SQLITE_ROW) {
        GeminiChatRow r;
        const unsigned char* u = sqlite3_column_text(st, 0);
        if (u) r.uuid = reinterpret_cast<const char*>(u);
        r.updated = sqlite3_column_double(st, 1) + kCoreDataEpoch;
        r.messages = (int)sqlite3_column_int64(st, 2);
        r.turns = (int)sqlite3_column_int64(st, 3);
        r.first = sqlite3_column_double(st, 4) + kCoreDataEpoch;
        if (!r.uuid.empty() && r.updated > 0) rows.push_back(std::move(r));
    }
    if (st) sqlite3_finalize(st);
    sqlite3_close(db);
    if (rows.empty()) return false;
    cached = rows;
    cached_path = best;
    cached_mtime = best_mtime;
    cached_at = now;
    out = cached;
    return true;
}
#endif  // AP_HAVE_SQLITE

bool gemini_desktop_session(const GeminiLogState& state, bool app_running,
                            double launched_at, double now, Session& session) {
    session = {};
    if (!app_running || !state.state_known || !std::isfinite(now) || state.event_at > now + 5 ||
        state.last_log_at > now + 5 || state.last_log_at <= 0 ||
        now - state.last_log_at > gemini_desktop_stale_seconds ||
        (launched_at > 0 && state.event_at + 1 < launched_at)) return false;
    session.id = "gemini-app"; session.title = "Gemini App"; session.client = "App";
    session.state = state.state;
    // There are no chat/task IDs: this is the latest aggregate app event, never a task count.
    session.last_activity = state.state == ST_WORKING ? now : state.event_at;
    return true;
}

bool parse_antigravity_hub(const std::string& body, AntigravityHub& hub) {
    hub = {};
    Json j;
    if (body.size() > 64 * 1024 || !document(body,j)) return false;
    AntigravityHub parsed;
    if (!integer(j.at("pid"),1,INT_MAX,parsed.pid) ||
        !integer(j.at("httpPort"),1,65535,parsed.http_port)) return false;
    if (j.has("httpsPort") && !integer(j.at("httpsPort"),0,65535,parsed.https_port)) return false;
    const std::string* token = j.str_at("csrfToken");
    if (!token || token->empty() || token->size() > 4096) return false;
    for (unsigned char c : *token) if (c < 33 || c > 126) return false;
    parsed.csrf_token = *token;
    if (const auto* version = j.str_at("lsVersion")) {
        if (version->size() > 256) return false;
        parsed.version = *version;
    }
    hub = std::move(parsed);
    return true;
}

namespace {

struct ModelGroup {
    std::string key, display;
    std::vector<std::pair<std::string, std::string>> levels;
};

/// groupedModels 是端点自己给的「基模型 → 推理档位」目录：`gemini-4-neon` 带
/// low/medium/high/xhigh，配置项则叫 `gemini-4-neon-high`。按这个目录把配置拆回
/// 基模型＋档位，界面才不会把一份额度平铺成十几份独立余额（12-18 用户实拍）。
/// 目录里没有的形状（如 `gemini-pro-orchestrator-neon` 的 Neon/Carbon 配对）不是
/// 推理档位，不并进任何模型行。
void antigravity_group(const std::string& model_id, const std::vector<ModelGroup>& groups,
                       Quota::ModelWindow& out) {
    for (const ModelGroup& g : groups) {
        if (model_id == g.key) { out.family = g.display; return; }
        if (model_id.size() <= g.key.size() + 1 || model_id.compare(0, g.key.size(), g.key) != 0 ||
            model_id[g.key.size()] != '-') continue;
        const std::string suffix = model_id.substr(g.key.size() + 1);
        for (const auto& level : g.levels) {
            if (level.first != suffix) continue;
            out.family = g.display;
            out.tier = level.second;
            return;
        }
    }
}

}  // namespace

bool parse_antigravity_quota(const std::string& body, double seen_at, Quota& quota) {
    quota = {};
    Json j;
    if (!std::isfinite(seen_at) || seen_at <= 0 || !document(body,j)) return false;
    const Json* status = j.at("userStatus");
    const Json* config = status ? status->at("cascadeModelConfigData") : nullptr;
    const Json* models = config ? config->at("clientModelConfigs") : nullptr;
    if (!models || models->kind != Json::ARR || models->arr.size() > 4096) return false;
    std::vector<ModelGroup> groups;
    const Json* grouped = config->at("groupedModels");
    if (grouped && grouped->kind == Json::OBJ && grouped->obj.size() <= 4096) {
        for (const auto& kv : grouped->obj) {
            if (kv.first.empty() || kv.first.size() > 256 || kv.second.kind != Json::OBJ) continue;
            ModelGroup g;
            g.key = kv.first;
            const std::string* display = kv.second.str_at("displayName");
            g.display = display && !display->empty() && display->size() <= 256 ? *display : kv.first;
            const Json* levels = kv.second.at("supportedThinkingLevels");
            if (levels && levels->kind == Json::ARR && levels->arr.size() <= 64) {
                for (const Json& level : levels->arr) {
                    if (level.kind != Json::OBJ) continue;
                    const std::string* suffix = level.str_at("thinkingSuffix");
                    if (!suffix || suffix->empty() || suffix->size() > 64) continue;
                    const std::string* name = level.str_at("thinkingDisplayName");
                    g.levels.push_back({*suffix,
                        name && !name->empty() && name->size() <= 64 ? *name : *suffix});
                }
            }
            groups.push_back(std::move(g));
        }
    }
    for (const Json& model : models->arr) {
        if (model.kind != Json::OBJ) continue;
        std::string name;
        if (const auto* label = model.str_at("label")) name = *label;
        if (name.empty()) {
            if (const auto* id = model.str_at("modelId")) name = *id;
            else {
                int numeric_id = 0;
                if (integer(model.at("modelId"),0,INT_MAX,numeric_id)) name = std::to_string(numeric_id);
            }
        }
        if (name.empty() || name.size() > 256) continue;
        Quota::ModelWindow window;
        window.model = std::move(name);
        const std::string* id = model.str_at("modelId");
        if (id && !id->empty() && id->size() <= 256) {
            antigravity_group(*id, groups, window);
            // https://antigravity.google/docs/plans/ 与 /docs/models/：付费档的第一方
            // Gemini 模型（含 orchestrator 配对）在「shared Gemini quota」里。第三方模型
            // 没有这个说法，读数一样也不并池。
            if (id->size() > 7 && id->compare(0, 7, "gemini-") == 0) window.pool = "gemini";
        }
        const Json* info = model.at("quotaInfo");
        const Json* fraction = info ? info->at("remainingFraction") : nullptr;
        if (fraction && fraction->kind == Json::NUM && std::isfinite(fraction->num) &&
            fraction->num >= 0 && fraction->num <= 1) {
            window.window.known = true; window.window.used = 1 - fraction->num;
            window.window.seen_at = seen_at;
            window.window.resets_at = utc_reset(info->at("resetTime"));
            quota.known = true;
        }
        quota.model_windows.push_back(std::move(window));
    }
    return true;
}

/// RetrieveUserQuotaSummary → 「额度池 × 时间窗」的汇总读数。
/// 为什么要专门读它：GetUserStatus 的逐条 quotaInfo 只有 5 小时窗，周额度压根不在里面。
/// 只读那一头的结果就是 12-18 用户实拍那个形状——周额度只剩 45%、账号其实快用尽，
/// 面板却满屏报「98.9%」。这里连周窗一起拿，界面才判得出「现在还能不能用」。
/// 组名、bucketId、窗口名一律存端点原文，不翻译也不替它重新归组。
bool parse_antigravity_summary(const std::string& body, double seen_at, Quota& quota) {
    Json j;
    if (!std::isfinite(seen_at) || seen_at <= 0 || body.size() > google_desktop_max_bytes ||
        !document(body, j)) return false;
    const Json* response = j.at("response");
    const Json* groups = response ? response->at("groups") : nullptr;
    if (!groups || groups->kind != Json::ARR || groups->arr.size() > 64) return false;
    for (const Json& group : groups->arr) {
        if (group.kind != Json::OBJ) continue;
        Quota::PoolWindow base;
        if (const auto* name = group.str_at("displayName")) {
            if (name->size() > 256) continue;
            base.group = *name;
        }
        if (const auto* desc = group.str_at("description")) {
            if (desc->size() <= 4096) base.model_list = *desc;
        }
        const Json* buckets = group.at("buckets");
        if (!buckets || buckets->kind != Json::ARR || buckets->arr.size() > 32) continue;
        for (const Json& bucket : buckets->arr) {
            if (bucket.kind != Json::OBJ) continue;
            Quota::PoolWindow row = base;
            if (const auto* id = bucket.str_at("bucketId")) {
                if (id->size() > 96) continue;
                row.bucket = *id;
            }
            if (const auto* w = bucket.str_at("window")) {
                if (w->size() > 32) continue;
                row.window = *w;
            }
            if (const auto* d = bucket.str_at("displayName")) {
                if (d->size() > 192) continue;
                row.label = *d;
            }
            const Json* fraction = bucket.at("remainingFraction");
            if (!fraction || fraction->kind != Json::NUM || !std::isfinite(fraction->num) ||
                fraction->num < 0 || fraction->num > 1) continue;   // 这一格没给读数：不画数字
            row.reading.known = true;
            row.reading.used = 1 - fraction->num;
            row.reading.seen_at = seen_at;
            row.reading.resets_at = utc_reset(bucket.at("resetTime"));
            // 窗长只有能认出的那两种才写死；端点将来加档（如 monthly）宁可留 0 也不猜。
            if (row.window == "weekly") row.reading.window_min = 7 * 1440;
            else if (row.window == "5h") row.reading.window_min = 300;
            quota.pool_windows.push_back(std::move(row));
            quota.known = true;
        }
    }
    // 会话卡右上角那两枚胶囊只有 five/week 两格，摆不下逐池。取「各池里最紧的那一份」：
    // 周额度是按池各自结算的，哪一池先用完，哪一池就决定此刻还能不能用。逐池的数字在
    // 额度卡上摊开，胶囊不冒充汇总。
    for (const Quota::PoolWindow& pw : quota.pool_windows) {
        if (!pw.reading.known) continue;
        QuotaWindow* slot = pw.window == "weekly" ? &quota.week
                           : pw.window == "5h" ? &quota.five : nullptr;
        if (!slot) continue;
        if (!slot->known || pw.reading.used > slot->used) *slot = pw.reading;
    }
    return true;
}

std::vector<size_t> pool_window_configs(const Quota& quota, size_t pool_index) {
    std::vector<size_t> out;
    if (pool_index >= quota.pool_windows.size()) return out;
    // 逐条配置的 quotaInfo 只有窗键为 "5h" 的那一份，周窗从来不在里面。所以「这一池由哪些
    // 配置组成」只在 5 小时行上答得出来；挂到周行上就是拿 5 小时的读数冒充周额度。
    if (quota.pool_windows[pool_index].window != "5h") return out;
    const std::string& list = quota.pool_windows[pool_index].model_list;
    if (list.empty()) return out;
    for (size_t i = 0; i < quota.model_windows.size() && out.size() < 64; ++i) {
        const Quota::ModelWindow& m = quota.model_windows[i];
        // 组描述里列的是基模型名（"Gemini 4 Neon"），配置项则是「基模型 (档位)」——
        // 拿族名（没族名就用整条 label）在描述里找，找到就算这一池的成员。
        const std::string& probe = !m.family.empty() ? m.family : m.model;
        if (probe.size() < 3 || list.find(probe) == std::string::npos) continue;
        out.push_back(i);
    }
    return out;
}

std::vector<std::string> pool_models(const Quota& quota, size_t pool_index) {
    std::vector<std::string> out;
    if (pool_index >= quota.pool_windows.size()) return out;
    // 只认「Models within this group:」后面那一串：端点哪天换个说法就返回空，
    // 不拿整段描述或组名猜成员——组名「Claude and GPT models」里有 GPT，而实测这一路
    // 一个 GPT 配置都没有，照组名念就是替端点编成员。
    static const std::string kMarker = "Models within this group:";
    const std::string& d = quota.pool_windows[pool_index].model_list;
    size_t at = d.find(kMarker);
    if (at == std::string::npos) return out;
    at += kMarker.size();
    const size_t end = d.find('\n', at);
    const std::string tail = d.substr(at, end == std::string::npos ? std::string::npos : end - at);
    size_t pos = 0;
    while (pos < tail.size() && out.size() < 32) {
        const size_t comma = tail.find(',', pos);
        const std::string raw = tail.substr(pos, comma == std::string::npos ? std::string::npos : comma - pos);
        pos = comma == std::string::npos ? tail.size() : comma + 1;
        const size_t a = raw.find_first_not_of(" \t.;");
        if (a == std::string::npos) continue;
        const size_t b = raw.find_last_not_of(" \t.;");
        const std::string name = raw.substr(a, b - a + 1);
        if (name.empty() || name.size() > 128) continue;
        out.push_back(name);
    }
    return out;
}

std::vector<QuotaRow> quota_display_rows(const Quota& quota) {
    std::vector<QuotaRow> rows;
    for (size_t i = 0; i < quota.model_windows.size(); ++i) {
        const Quota::ModelWindow& m = quota.model_windows[i];
        const std::string gid = !m.pool.empty() ? "pool:" + m.pool
                            : !m.family.empty() ? "fam:" + m.family : "cfg:" + m.model;
        size_t at = rows.size();
        for (size_t r = 0; r < rows.size(); ++r) {
            if (rows[r].gid != gid || rows[r].known != m.window.known) continue;
            if (m.window.known && (std::abs(rows[r].used - m.window.used) > 1e-9 ||
                                   rows[r].resets != (long long)m.window.resets_at)) continue;
            at = r;
            break;
        }
        if (at == rows.size()) {
            QuotaRow fresh;
            fresh.gid = gid; fresh.pool = m.pool; fresh.family = m.family; fresh.model = m.model;
            fresh.known = m.window.known;
            fresh.used = m.window.used; fresh.resets = (long long)m.window.resets_at;
            rows.push_back(std::move(fresh));
            at = rows.size() - 1;
        }
        rows[at].members.push_back(i);
    }
    for (QuotaRow& row : rows) {
        for (const QuotaRow& other : rows) {
            if (other.gid != row.gid) continue;
            if (other.known && &other != &row) ++row.distinct;
            for (size_t i : other.members)
                if (std::find(row.group.begin(), row.group.end(), i) == row.group.end())
                    row.group.push_back(i);
        }
        std::sort(row.group.begin(), row.group.end());
    }
    return rows;
}

bool parse_antigravity_trajectories(const std::string& body, double observed_at,
                                  std::vector<Session>& sessions) {
    sessions.clear();
    Json j;
    if (!std::isfinite(observed_at) || observed_at <= 0 || !document(body,j)) return false;
    const Json* summaries = j.at("trajectorySummaries");
    if (!summaries || summaries->kind != Json::OBJ || summaries->obj.size() > 16384) return false;
    for (const auto& kv : summaries->obj) {
        const Json& record = kv.second;
        if (kv.first.empty() || kv.first.size() > 512 || record.kind != Json::OBJ) continue;
        int status = 0;
        const Json* native_status = record.at("status");
        if (native_status && native_status->kind == Json::STR) {
            std::string name = native_status->str;
            const std::string prefix = "CASCADE_RUN_STATUS_";
            if (name.compare(0,prefix.size(),prefix) == 0) name.erase(0,prefix.size());
            if (name == "IDLE") status = 1;
            else if (name == "RUNNING") status = 2;
            else if (name == "CANCELING") status = 3;
            else if (name == "BUSY") status = 4;
        } else integer(native_status,1,4,status);
        int background = 0;
        integer(record.at("backgroundTaskCount"),0,INT_MAX,background);
        const bool killed = boolean(record,"killed");
        const bool running = !killed && (status >= 2 || boolean(record,"notFullyIdle") ||
                             boolean(record,"hasRunningSubagents") || background > 0);
        if (!running && status != 1 && !killed) continue;
        Session session;
        session.id = kv.first; session.client = "IDE";
        if (const auto* title = record.str_at("summary")) session.title = title->substr(0,512);
        session.created = activity(record,"createdTime");
        session.last_activity = std::max({activity(record,"lastModifiedTime"),
                                         activity(record,"lastUserInputTime"),session.created});
        if (session.last_activity > observed_at + 5) session.last_activity = 0;
        session.state = running ? ST_WORKING : ST_RESTING;
        if (running) session.last_activity = observed_at;
        const Json* workspaces = record.at("workspaces");
        if (workspaces && workspaces->kind == Json::ARR) {
            for (const auto& workspace : workspaces->arr) {
                session.cwd = workspace_path(workspace);
                if (!session.cwd.empty()) break;
            }
        } else if (workspaces) session.cwd = workspace_path(*workspaces);
        if (!session.cwd.empty()) session.project = basename_last(session.cwd);
        sessions.push_back(std::move(session));
    }
    return true;
}

namespace {

bool usage_count(const Json& obj, const char* key, long& out) {
    const Json* v = obj.at(key);
    if (!v) return false;
    if (v->kind == Json::NUM) {
        if (!std::isfinite(v->num) || v->num < 0 || v->num > 1e15) return false;
        out = static_cast<long>(v->num);
        return true;
    }
    if (v->kind != Json::STR || v->str.empty() || v->str.size() > 15) return false;
    long long x = 0;
    for (char c : v->str) {
        if (c < 48 || c > 57) return false;
        x = x * 10 + (c - 48);
        if (x > 1000000000000000LL) return false;
    }
    out = static_cast<long>(x);
    return true;
}

}  // namespace

bool parse_antigravity_step_usage(const std::string& body, UsageParts& out) {
    out = {};
    if (body.size() > google_desktop_steps_max_bytes) return false;
    Json j;
    if (!document(body, j)) return false;
    const Json* steps = j.at("steps");
    if (!steps || steps->kind != Json::ARR || steps->arr.size() > 65536) return false;
    std::unordered_set<std::string> seen;
    for (const Json& step : steps->arr) {
        if (step.kind != Json::OBJ) continue;
        const Json* metadata = step.at("metadata");
        if (!metadata || metadata->kind != Json::OBJ) continue;
        const Json* usage = metadata->at("modelUsage");
        if (!usage || usage->kind != Json::OBJ) continue;
        if (const std::string* id = usage->str_at("messageId"); id && !id->empty()) {
            if (!seen.insert(*id).second) continue;
        }
        long input = 0, output = 0, cache = 0;
        usage_count(*usage, "inputTokens", input);
        usage_count(*usage, "outputTokens", output);
        usage_count(*usage, "cacheReadTokens", cache);
        if (input > LONG_MAX - out.input || output > LONG_MAX - out.output ||
            cache > LONG_MAX - out.cache_read) return false;
        out.input += input; out.output += output; out.cache_read += cache;
    }
    return true;
}

namespace {

struct UsageAffix { const char* prefix; const char* suffix; };

std::string usage_trim(const std::string& s) {
    std::size_t a = 0, b = s.size();
    while (a < b && s[a] == ' ') ++a;
    while (b > a && s[b - 1] == ' ') --b;
    return s.substr(a, b - a);
}

// NBSP/制表/换行归一成空格并压掉连续空白：德语模板里 %d 与 %% 之间就是 NBSP。
std::string usage_norm(const std::string& in) {
    std::string spaced;
    spaced.reserve(in.size());
    for (std::size_t i = 0; i < in.size(); ++i) {
        const unsigned char c = in[i];
        if (c == 0xC2 && i + 1 < in.size() && static_cast<unsigned char>(in[i + 1]) == 0xA0) {
            spaced += ' ';
            ++i;
        } else if (c == '\t' || c == '\r' || c == '\n') {
            spaced += ' ';
        } else if (c >= 0x20) {
            spaced += static_cast<char>(c);
        }
    }
    std::string out;
    out.reserve(spaced.size());
    bool gap = false;
    for (char c : spaced) {
        if (c == ' ') { gap = true; continue; }
        if (gap && !out.empty()) out += ' ';
        gap = false;
        out += c;
    }
    return out;
}

bool usage_affix(const std::string& line, const UsageAffix& a, std::string& middle) {
    const std::string pre = a.prefix, suf = a.suffix;
    if (line.size() <= pre.size() + suf.size()) return false;
    if (line.compare(0, pre.size(), pre) != 0) return false;
    if (line.compare(line.size() - suf.size(), suf.size(), suf) != 0) return false;
    middle = line.substr(pre.size(), line.size() - pre.size() - suf.size());
    return true;
}

bool usage_uint(const std::string& s, long long& out) {
    if (s.empty() || s.size() > 12) return false;
    long long value = 0;
    for (char c : s) {
        if (c < '0' || c > '9') return false;
        value = value * 10 + (c - '0');
    }
    out = value;
    return true;
}

const UsageAffix kUsagePct[] = {
    {"已使用 ", "%"},               // zh_CN / zh_TW
    {"使用了 ", "%"},               // zh_HK
    {"", "% used"},                 // en
    {"", "% を使用済み"},            // ja
    {"", " % verwendet"},           // de（NBSP 归一后）
    {"Quota utilizzata: ", "%"},    // it
    {"", "% 사용됨"},                // ko
};

const char* const kUsageJustNow[] = {
    "更新时间：刚刚",            // zh_CN
    "更新時間：剛剛",            // zh_TW
    "剛剛更新",                 // zh_HK
    "Updated just now",         // en
    "更新: たった今",            // ja
    "Gerade eben aktualisiert", // de
    "Dati appena aggiornati",   // it
    "방금 업데이트됨",            // ko
};

const UsageAffix kUsageMinAgo[] = {
    {"更新时间：", " 分钟前"},       // zh_CN
    {"更新時間：", " 分鐘前"},       // zh_TW
    {"上次更新時間：", " 分鐘前"},    // zh_HK
    {"Updated ", " min ago"},      // en
    {"更新: ", " 分前"},            // ja
    {"Vor ", " Min. aktualisiert"},// de
    {"Ultimo aggiornamento: ", " min fa"}, // it
    {"", "분 전에 업데이트됨"},       // ko
};

const UsageAffix kUsageCredits[] = {
    {"剩余点数：", ""},              // zh_CN
    {"剩餘點數：", ""},              // zh_TW
    {"尚餘 ", " 點數"},              // zh_HK
    {"", " credits remaining"},     // en
    {"残りのクレジット: ", ""},        // ja
    {"", " verbleibende Guthabenpunkte"}, // de
    {"", " crediti rimanenti"},     // it
    {"", " 크레딧 남음"},             // ko
};

// 长的后缀/前缀排在前面：ja 的「にリセットされます」必须先于「にリセット」。
const UsageAffix kUsageReset[] = {
    {"重置时间：", ""},              // zh_CN
    {"重設時間：", ""},              // zh_TW
    {"將於", "重設"},                // zh_HK（RESETS_AT）
    {"於 ", "重設"},                 // zh_HK（RESETS_DATETIME）
    {"Resets at ", ""},             // en
    {"Resets ", ""},                // en（RESETS_DATETIME）
    {"", "にリセットされます"},        // ja（RESETS_DATETIME）
    {"", "にリセット"},              // ja
    {"Wird am ", " zurückgesetzt"}, // de（RESETS_DATETIME）
    {"Wird um ", " zurückgesetzt"}, // de
    {"Si resetta il giorno ", ""},  // it（RESETS_DATETIME）
    {"Si resetta alle ore ", ""},   // it
    {"", "에 초기화"},               // ko
};

int usage_month_token(const std::string& raw) {
    std::string t;
    t.reserve(raw.size());
    for (unsigned char c : raw) {
        if (c >= 'A' && c <= 'Z') t += static_cast<char>(c - 'A' + 'a');
        else t += static_cast<char>(c);
    }
    struct Name { const char* text; int month; };
    static const Name names[] = {
        {"janv", 1}, {"jan", 1}, {"ene", 1}, {"gen", 1}, {"feb", 2}, {"févr", 2}, {"fevr", 2},
        {"mär", 3}, {"mrz", 3}, {"mar", 3}, {"abr", 4}, {"apr", 4}, {"avr", 4},
        {"mai", 5}, {"may", 5}, {"juin", 6}, {"jun", 6}, {"giu", 6},
        {"juil", 7}, {"jul", 7}, {"lug", 7}, {"ago", 8}, {"aug", 8}, {"août", 8}, {"aout", 8},
        {"sep", 9}, {"set", 9}, {"oct", 10}, {"okt", 10}, {"ott", 10},
        {"nov", 11}, {"déc", 12}, {"dec", 12}, {"dez", 12}, {"dic", 12},
    };
    for (const Name& n : names) {
        const std::size_t len = std::strlen(n.text);
        if (t.size() >= len && t.compare(0, len, n.text) == 0) return n.month;
    }
    return 0;
}

// 「12月24日20:32」/「12월 24일」：返回数字紧邻的 月/日。
bool usage_cjk_date(const std::string& s, const char* month_mark, const char* day_mark,
                    int& month, int& day) {
    const std::string mm = month_mark, dd = day_mark;
    const std::size_t mp = s.find(mm);
    if (mp == std::string::npos || mp == 0) return false;
    std::size_t a = mp;
    while (a > 0 && s[a - 1] == ' ') --a;
    std::size_t b = a;
    while (b > 0 && s[b - 1] >= '0' && s[b - 1] <= '9' && a - b < 2) --b;
    long long m = 0, d = 0;
    if (!usage_uint(s.substr(b, a - b), m)) return false;
    std::size_t p = mp + mm.size();
    while (p < s.size() && s[p] == ' ') ++p;
    std::size_t q = p;
    while (q < s.size() && s[q] >= '0' && s[q] <= '9' && q - p < 2) ++q;
    if (q == p || !usage_uint(s.substr(p, q - p), d)) return false;
    std::size_t after = q;
    while (after < s.size() && s[after] == ' ') ++after;
    if (s.compare(after, dd.size(), dd) != 0) return false;
    if (m < 1 || m > 12 || d < 1 || d > 31) return false;
    month = static_cast<int>(m);
    day = static_cast<int>(d);
    return true;
}

bool usage_clock(const std::string& s, int& hour, int& minute, std::size_t& begin,
                 std::size_t& end) {
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] < '0' || s[i] > '9') continue;
        std::size_t j = i;
        while (j < s.size() && s[j] >= '0' && s[j] <= '9' && j - i < 2) ++j;
        if (j >= s.size() || s[j] != ':') continue;
        const std::size_t k = j + 1;
        if (k + 2 > s.size() || s[k] < '0' || s[k] > '9' || s[k + 1] < '0' || s[k + 1] > '9') {
            i = j;
            continue;
        }
        if (k + 2 < s.size() && s[k + 2] >= '0' && s[k + 2] <= '9') {
            i = k + 1;
            continue;
        }
        int h = 0;
        for (std::size_t p = i; p < j; ++p) h = h * 10 + (s[p] - '0');
        const int m = (s[k] - '0') * 10 + (s[k + 1] - '0');
        if (m > 59) continue;
        std::size_t e = k + 2;
        std::size_t tag = e;
        while (tag < s.size() && s[tag] == ' ') ++tag;
        bool twelve = false, pm = false;
        if (tag + 2 <= s.size()) {
            std::string t;
            for (std::size_t p = tag; p < tag + 2; ++p) {
                char c = s[p];
                if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
                t += c;
            }
            if (t == "am" || t == "pm") { twelve = true; pm = t == "pm"; e = tag + 2; }
        }
        if (twelve) {
            if (h < 1 || h > 12) continue;
            if (h == 12) h = 0;
            if (pm) h += 12;
        } else if (h > 23) {
            continue;
        }
        hour = h;
        minute = m;
        begin = i;
        end = e;
        return true;
    }
    return false;
}

// 把「重置时间」那一格的文字解成绝对时刻。snapshot 是这份快照产生的时刻：
// 只有钟点、没有日期的写法相对 snapshot 归到「今天/下一个该钟点」，这样陈旧快照
// 里已经过去的钟点不会被错挪到明天。
double usage_reset_time(const std::string& content, double snapshot) {
    int hour = 0, minute = 0;
    std::size_t begin = 0, end = 0;
    if (!usage_clock(content, hour, minute, begin, end)) return 0;
    const std::string rest = content.substr(0, begin) + " " + content.substr(end);
    int month = 0, day = 0;
    bool dated = usage_cjk_date(rest, "月", "日", month, day) ||
                 usage_cjk_date(rest, "월", "일", month, day);
    if (!dated) {
        int candidate_month = 0, candidate_day = 0;
        std::vector<long long> numbers;
        std::size_t i = 0;
        while (i < rest.size()) {
            const unsigned char c = rest[i];
            const bool word = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') ||
                              (c >= 'a' && c <= 'z') || c >= 0x80;
            if (!word) { ++i; continue; }
            std::size_t j = i;
            while (j < rest.size()) {
                const unsigned char d = rest[j];
                if (!((d >= '0' && d <= '9') || (d >= 'A' && d <= 'Z') ||
                      (d >= 'a' && d <= 'z') || d >= 0x80)) break;
                ++j;
            }
            const std::string token = rest.substr(i, j - i);
            i = j;
            long long value = 0;
            if (usage_uint(token, value)) {
                if (value >= 1 && value <= 31 && numbers.size() < 4) numbers.push_back(value);
            } else if (!candidate_month) {
                candidate_month = usage_month_token(token);
            }
        }
        if (candidate_month && !numbers.empty()) {
            month = candidate_month;
            day = static_cast<int>(numbers.front());
            dated = true;
        }
    }
    const time_t base_clock = static_cast<time_t>(std::floor(snapshot));
    struct tm base{};
    if (!localtime_r(&base_clock, &base)) return 0;
    if (dated) {
        struct tm t = base;
        t.tm_mon = month - 1;
        t.tm_mday = day;
        t.tm_hour = hour;
        t.tm_min = minute;
        t.tm_sec = 0;
        t.tm_isdst = -1;
        const time_t first = mktime(&t);
        if (first == static_cast<time_t>(-1)) return 0;
        double candidate = static_cast<double>(first);
        // 跨年：写的是月份+日子且已过去大半年，就是明年的那天。
        if (candidate < snapshot - 86400.0 * 183.0) {
            struct tm next = base;
            next.tm_year = base.tm_year + 1;
            next.tm_mon = month - 1;
            next.tm_mday = day;
            next.tm_hour = hour;
            next.tm_min = minute;
            next.tm_sec = 0;
            next.tm_isdst = -1;
            const time_t later = mktime(&next);
            if (later == static_cast<time_t>(-1)) return 0;
            candidate = static_cast<double>(later);
        }
        return candidate;
    }
    struct tm t = base;
    t.tm_hour = hour;
    t.tm_min = minute;
    t.tm_sec = 0;
    t.tm_isdst = -1;
    const time_t first = mktime(&t);
    if (first == static_cast<time_t>(-1)) return 0;
    double candidate = static_cast<double>(first);
    if (candidate <= snapshot - 300.0) {
        struct tm next = base;
        next.tm_mday += 1;
        next.tm_hour = hour;
        next.tm_min = minute;
        next.tm_sec = 0;
        next.tm_isdst = -1;
        const time_t later = mktime(&next);
        if (later == static_cast<time_t>(-1)) return 0;
        candidate = static_cast<double>(later);
    }
    return candidate;
}

}  // namespace

std::vector<std::string> gemini_usage_page_labels() {
    return {"用量限额", "用量限制", "用量上限", "Usage limits", "使用量上限",
            "Nutzungslimits", "Limiti di utilizzo", "사용량 한도"};
}

bool parse_gemini_usage_text(const std::vector<std::string>& lines, double now,
                             GeminiUsageReading& out) {
    out = {};
    if (!std::isfinite(now) || now <= 0 || lines.size() > 256) return false;
    struct Pct { int value = 0; std::size_t line = 0; };
    struct Reset { std::string content; std::size_t line = 0; };
    std::vector<Pct> pcts;
    std::vector<Reset> resets;
    bool age_known = false, points_known = false;
    double age = 0;
    long long points = 0;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const std::string line = usage_norm(lines[i]);
        if (line.empty() || line.size() > 240) continue;
        bool matched = false;
        for (const UsageAffix& a : kUsagePct) {
            std::string middle;
            if (!usage_affix(line, a, middle)) continue;
            matched = true;
            long long value = 0;
            if (usage_uint(usage_trim(middle), value) && value <= 100 && pcts.size() < 4)
                pcts.push_back({static_cast<int>(value), i});
            break;
        }
        if (matched) continue;
        for (const char* just : kUsageJustNow) {
            if (line == just) {
                if (!age_known) { age_known = true; age = 0; }
                matched = true;
                break;
            }
        }
        if (!matched) {
            for (const UsageAffix& a : kUsageMinAgo) {
                std::string middle;
                if (!usage_affix(line, a, middle)) continue;
                matched = true;
                long long value = 0;
                if (usage_uint(usage_trim(middle), value) && value <= 100000 && !age_known) {
                    age_known = true;
                    age = static_cast<double>(value) * 60.0;
                }
                break;
            }
        }
        if (matched) continue;
        for (const UsageAffix& a : kUsageCredits) {
            std::string middle;
            if (!usage_affix(line, a, middle)) continue;
            matched = true;
            long long value = 0;
            if (usage_uint(usage_trim(middle), value) && value <= 1000000000 && !points_known) {
                points_known = true;
                points = value;
            }
            break;
        }
        if (matched) continue;
        for (const UsageAffix& a : kUsageReset) {
            std::string middle;
            if (!usage_affix(line, a, middle)) continue;
            if (resets.size() < 4) resets.push_back({usage_trim(middle), i});
            break;
        }
    }
    if (pcts.empty() && !points_known) return false;
    out.ok = true;
    out.age_known = age_known;
    out.age_seconds = age;
    if (points_known) { out.points_known = true; out.points = static_cast<double>(points); }
    const double snapshot = age_known ? now - age : now;
    std::vector<double> reset_at(resets.size(), 0);
    for (std::size_t r = 0; r < resets.size(); ++r)
        reset_at[r] = usage_reset_time(resets[r].content, snapshot);
    std::vector<bool> claimed(resets.size(), false);
    auto attach = [&](std::size_t pct_line) -> double {
        for (std::size_t r = 0; r < resets.size(); ++r) {
            if (claimed[r] || resets[r].line <= pct_line) continue;
            claimed[r] = true;
            return reset_at[r];
        }
        return 0;
    };
    if (pcts.size() >= 2) {
        out.five_known = true;
        out.five_used = pcts[0].value / 100.0;
        out.five_resets_at = attach(pcts[0].line);
        out.week_known = true;
        out.week_used = pcts[1].value / 100.0;
        out.week_resets_at = attach(pcts[1].line);
    } else if (pcts.size() == 1) {
        const double reset = attach(pcts[0].line);
        // 只有一个百分比时靠重置时刻分辨是哪一窗：跨天的重置只可能是周窗。
        if (reset > 0 && reset - snapshot > 86400.0) {
            out.week_known = true;
            out.week_used = pcts[0].value / 100.0;
            out.week_resets_at = reset;
        } else {
            out.five_known = true;
            out.five_used = pcts[0].value / 100.0;
            out.five_resets_at = reset;
        }
    }
    return true;
}

#if !defined(__APPLE__) || defined(AP_GOOGLE_DESKTOP_PURE_PROBE)
GoogleDesktopPlatformResult google_desktop_platform(const std::string&, const std::string&, double,
                                                   double, const std::vector<std::string>&) {
    return {};
}
bool google_desktop_auto_refresh_active() { return false; }
#endif

std::vector<AgentSnap> scan_google_desktop(const std::string& home, double now, double window_start) {
    struct Cache {
        std::string home;
        LogCursor log;
        int app_pid = 0;
        std::string endpoint;
        Quota quota;
        double quota_refresh_after = 0;
        Quota gemini_quota;
        double gemini_usage_refresh_after = 0;
        struct AgUsage {
            bool known = false;
            UsageParts parts;
            double attempt_at = 0;
            int fail_count = 0;
            double snapshot_activity = 0;
            bool snapshot_running = false;
            bool refreshed = false;
        };
        std::map<std::string, AgUsage> ag_usage;
        std::vector<std::string> ag_want;
    };
    static Cache cache;
    static std::mutex mutex;
    std::lock_guard<std::mutex> lock(mutex);
    if (cache.home != home) { cache = {}; cache.home = home; }
    auto platform = google_desktop_platform(home,cache.endpoint,cache.quota_refresh_after,
                                            cache.gemini_usage_refresh_after,cache.ag_want);
    AgentSnap gemini;
    gemini.id = "gemini"; gemini.name = "Gemini"; gemini.client = "App";
    gemini.available = platform.gemini_available;
    const std::string logs = home + "/Library/Caches/com.google.GeminiMacOS/Logs";
    bool log_source = false;
    if (cache.app_pid != platform.gemini_pid) {
        forget_task(cache.log.state);
        // 换了进程（重启/退出/换账号）：旧进程的用量快照不再作数。
        cache.gemini_quota = {};
        cache.gemini_usage_refresh_after = 0;
    }
    cache.app_pid = platform.gemini_pid;
    const bool log_ok = read_gemini_log(logs,cache.log,log_source);
    if (!log_ok) {
        if (gemini.available || log_source) gemini.scan_error = "Gemini diagnostic log unavailable";
    }
    gemini.available = gemini.available || log_source;
#ifdef AP_HAVE_SQLITE
    std::vector<GeminiChatRow> chats;
    if (gemini_chat_rows(home,now,chats)) {
        const bool app_busy = cache.log.state.state == ST_WORKING;
        for (size_t i = 0; i < chats.size() && gemini.sessions.size() < 40; ++i) {
            const GeminiChatRow& c = chats[i];
            if (c.updated < window_start) continue;             // 窗外：这一屏不摆
            Session s;
            s.id = "gemini-" + c.uuid;
            s.title = "Gemini " + gemini_chat_label(c.uuid);    // id 尾号，不是会话标题
            s.client = "App";
            s.await_src = QS_DB;
            s.last_activity = c.updated;
            s.first_activity = c.first >= window_start ? c.first : 0;
            s.turns = c.turns;                                  // 你打出去的指令条数
            // 忙态只有 App 级证据：日志的 agentModeTask 不带会话 id（会话 id 在日志里
            // 一律写成 [REDACTED]），所以只把「在跑」记到这一刻最新鲜的那条上，且要求
            // 它 120 秒内真的动过；不然整列都留 resting，不拿聚合态冒充单条会话的状态。
            if (i == 0 && app_busy && now - c.updated <= 120.0) s.state = ST_WORKING;
            gemini.sessions.push_back(std::move(s));
        }
    }
    if (gemini.sessions.empty()) {
#endif
    Session aggregate;
    if (gemini_desktop_session(cache.log.state,platform.gemini_running,
                               platform.gemini_launched_at,now,aggregate)) {
        if (aggregate.state == ST_WORKING || aggregate.last_activity >= window_start)
            gemini.sessions.push_back(std::move(aggregate));
    } else if (platform.gemini_running && gemini.scan_error.empty()) {
        gemini.scan_error = "Gemini aggregate task state unknown or stale";
    }
#ifdef AP_HAVE_SQLITE
    }
#endif
    if (platform.gemini_usage_busy) {
        cache.gemini_usage_refresh_after = now + 15.0;
    } else if (platform.gemini_usage_attempted) {
        // 读取节奏：只有真做过刷新动作（开窗/切到「用量限额」/切行重进该页）的那次读
        // 才重置 5 分钟的定时。页面本来就停在用量页时的被动读不动它——否则每 3 秒一轮
        // 的重扫会一直把定时往后推，due 永远到不了，切行刷新就再也不会发生
        //（2026-12-18 实测：设置窗停在用量页，App 每轮回写 now+90，quota 卡在几小时前的快照）。
        const bool refreshed = platform.gemini_usage_refresh;
        if (refreshed) cache.gemini_usage_refresh_after = now + 300.0;
        GeminiUsageReading reading;
        bool accepted = false;
        if (platform.gemini_usage_ok && platform.gemini_usage_seen_at > 0) {
            std::vector<std::string> lines;
            const std::string& text = platform.gemini_usage_text;
            std::size_t begin = 0;
            while (lines.size() < 256) {
                const std::size_t nl = text.find('\n', begin);
                if (nl == std::string::npos) {
                    if (begin < text.size()) lines.push_back(text.substr(begin));
                    break;
                }
                lines.push_back(text.substr(begin, nl - begin));
                begin = nl + 1;
            }
            if (parse_gemini_usage_text(lines, platform.gemini_usage_seen_at, reading) && reading.ok)
                accepted = true;
        }
        Quota& quota = cache.gemini_quota;
        if (accepted) {
            const double snapshot = reading.age_known
                ? std::max(0.0, platform.gemini_usage_seen_at - reading.age_seconds)
                : platform.gemini_usage_seen_at;
            // 「更新时间」是服务器那份用量数据最后一次变动的时刻，不是我们读它的时刻：
            // 没人用的账号会一直显示「N 分钟前」。所以只有真做过刷新动作的那次读，
            // seen_at 才敢记读到的墙钟；被动读只能信页面自报的快照时间，且不许把
            // 已经核实过的 seen_at 往回拨。
            const auto stamp = [&](double old) {
                return refreshed ? platform.gemini_usage_seen_at : std::max(old, snapshot);
            };
            if (reading.five_known) {
                quota.five.known = true;
                quota.five.used = reading.five_used;
                quota.five.resets_at = reading.five_resets_at;
                quota.five.window_min = 300;
                quota.five.seen_at = stamp(quota.five.seen_at);
            }
            if (reading.week_known) {
                quota.week.known = true;
                quota.week.used = reading.week_used;
                quota.week.resets_at = reading.week_resets_at;
                quota.week.window_min = 7 * 1440;
                quota.week.seen_at = stamp(quota.week.seen_at);
            }
            if (reading.points_known) {
                quota.balance.known = true;
                quota.balance.remaining = reading.points;
                quota.balance.total = 0;
                quota.balance.unit = "点数";
                quota.balance.label = "AI 点数";
                quota.balance.period_end = 0;
                quota.balance.seen_at = stamp(quota.balance.seen_at);
            }
            if (quota.five.known || quota.week.known || quota.balance.known) quota.known = true;
            quota.read_failed = false;
        } else if (quota.five.known || quota.week.known || quota.balance.known) {
            quota.read_failed = true;
        }
    }
    gemini.quota = cache.gemini_quota;
    if (cache.log.state.blocked_modes >= 0 && cache.log.state.quota_at > 0 &&
        cache.log.state.quota_at <= now + 5) {
        // The source counts blocked modes, not remaining percent, balance, or individual tasks.
        gemini.quota.known = true;
        gemini.quota.blocked_models = cache.log.state.blocked_modes;
        gemini.quota.availability_seen_at = cache.log.state.quota_at;
        if (!log_ok || !platform.gemini_running) gemini.quota.read_failed = true;
    }
    AgentSnap antigravity;
    antigravity.id = "antigravity"; antigravity.name = "Antigravity"; antigravity.client = "IDE";
    antigravity.available = platform.antigravity_available;
    antigravity.scan_error = platform.antigravity_error;
    if (!platform.endpoint_key.empty() && platform.endpoint_key != cache.endpoint) {
        cache.endpoint = platform.endpoint_key; cache.quota = {}; cache.quota_refresh_after = 0;
        cache.ag_usage.clear(); cache.ag_want.clear();
    }
    if (platform.endpoint_key.empty()) {
        cache.quota.read_failed = true;
        cache.quota_refresh_after = 0;
    }
    if (platform.quota_attempted && !platform.quota_ok) cache.quota.read_failed = true;
    if (platform.quota_ok) {
        Quota parsed;
        if (parse_antigravity_quota(platform.quota_json,platform.quota_seen_at,parsed)) {
            // 周窗来自另一个方法，且是 best-effort：端点没这个接口时就只留 5 小时那一套，
            // 不能因此把整卡判成读失败——那是「少了一格」，不是「数字不可信」。
            if (platform.summary_ok) {
                const double at = platform.summary_seen_at > 0 ? platform.summary_seen_at
                                                               : platform.quota_seen_at;
                parse_antigravity_summary(platform.summary_json,at,parsed);
            }
            cache.quota = std::move(parsed); cache.quota_refresh_after = platform.quota_seen_at + 60;
        } else {
            cache.quota.read_failed = true;
            antigravity.scan_error = "Antigravity quota response malformed";
        }
    }
    antigravity.quota = cache.quota;
    if (platform.tasks_ok) {
        const double ag_now = platform.tasks_seen_at > 0 ? platform.tasks_seen_at : now;
        // 落实上一轮请求的 GetCascadeTrajectorySteps：带回 body 的更新读数；没带回的
        // 记一次失败做退避（已经读到的旧读数保留，不因一次刷新失败就抹掉）。
        std::unordered_set<std::string> returned;
        for (const auto& steps : platform.trajectory_steps) {
            returned.insert(steps.id);
            Cache::AgUsage& slot = cache.ag_usage[steps.id];
            slot.attempt_at = steps.seen_at > 0 ? steps.seen_at : ag_now;
            UsageParts parts;
            if (parse_antigravity_step_usage(steps.body, parts)) {
                slot.known = true; slot.parts = parts; slot.fail_count = 0; slot.refreshed = true;
            } else if (slot.fail_count < 30) ++slot.fail_count;
        }
        for (const auto& id : cache.ag_want) {
            if (!returned.count(id)) {
                Cache::AgUsage& slot = cache.ag_usage[id];
                if (slot.fail_count < 30) ++slot.fail_count;
            }
        }
        cache.ag_want.clear();
        if (!parse_antigravity_trajectories(platform.tasks_json,platform.tasks_seen_at,antigravity.sessions)) {
            antigravity.scan_error = "Antigravity task response malformed";
        } else {
            std::unordered_set<std::string> live;
            for (auto& session : antigravity.sessions) {
                live.insert(session.id);
                Cache::AgUsage& slot = cache.ag_usage[session.id];
                const bool running = session.state == ST_WORKING;
                if (slot.refreshed) {
                    slot.refreshed = false;
                    slot.snapshot_activity = session.last_activity;
                    slot.snapshot_running = running;
                }
                if (slot.known && slot.parts.total() > 0) {
                    session.usage = slot.parts;
                    session.tokens = slot.parts.total();
                }
                // 下一轮要不要重取这条轨迹的 steps：第一次见立刻要；跑着的每 8 秒重取；
                // 没读到过的一分钟一搏；静止后刚停下/活动有变再补一读（均带失败退避）。
                bool need = false;
                if (slot.attempt_at <= 0) need = true;
                else {
                    const double since = ag_now - slot.attempt_at;
                    const double backoff = slot.fail_count > 0
                        ? std::min(300.0, 15.0 * static_cast<double>(slot.fail_count)) : 0.0;
                    if (running) need = since >= std::max(8.0, backoff);
                    else if (!slot.known) need = since >= std::max(60.0, backoff);
                    else if (slot.snapshot_running || session.last_activity != slot.snapshot_activity)
                        need = since >= std::max(15.0, backoff);
                }
                if (need && cache.ag_want.size() < 8) {
                    cache.ag_want.push_back(session.id);
                    slot.attempt_at = ag_now;
                }
            }
            if (cache.ag_usage.size() > 96) {
                for (auto it = cache.ag_usage.begin(); it != cache.ag_usage.end();) {
                    if (!live.count(it->first)) it = cache.ag_usage.erase(it);
                    else ++it;
                }
            }
        }
    }
    return {std::move(gemini),std::move(antigravity)};
}

}
