#include "google_desktop.h"
#include "jsonl.h"

#include <algorithm>
#include <cmath>
#include <climits>
#include <ctime>
#include <filesystem>
#include <fcntl.h>
#include <mutex>
#include <sys/stat.h>
#include <unistd.h>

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

#if !defined(__APPLE__) || defined(AP_GOOGLE_DESKTOP_PURE_PROBE)
GoogleDesktopPlatformResult google_desktop_platform(const std::string&, const std::string&, double) {
    return {};
}
#endif

std::vector<AgentSnap> scan_google_desktop(const std::string& home, double now, double window_start) {
    struct Cache {
        std::string home;
        LogCursor log;
        int app_pid = 0;
        std::string endpoint;
        Quota quota;
        double quota_refresh_after = 0;
    };
    static Cache cache;
    static std::mutex mutex;
    std::lock_guard<std::mutex> lock(mutex);
    if (cache.home != home) { cache = {}; cache.home = home; }
    auto platform = google_desktop_platform(home,cache.endpoint,cache.quota_refresh_after);
    AgentSnap gemini;
    gemini.id = "gemini"; gemini.name = "Gemini"; gemini.client = "App";
    gemini.available = platform.gemini_available;
    const std::string logs = home + "/Library/Caches/com.google.GeminiMacOS/Logs";
    bool log_source = false;
    if (cache.app_pid != platform.gemini_pid) forget_task(cache.log.state);
    cache.app_pid = platform.gemini_pid;
    const bool log_ok = read_gemini_log(logs,cache.log,log_source);
    if (!log_ok) {
        if (gemini.available || log_source) gemini.scan_error = "Gemini diagnostic log unavailable";
    }
    gemini.available = gemini.available || log_source;
    Session aggregate;
    if (gemini_desktop_session(cache.log.state,platform.gemini_running,
                               platform.gemini_launched_at,now,aggregate)) {
        if (aggregate.state == ST_WORKING || aggregate.last_activity >= window_start)
            gemini.sessions.push_back(std::move(aggregate));
    } else if (platform.gemini_running && gemini.scan_error.empty()) {
        gemini.scan_error = "Gemini aggregate task state unknown or stale";
    }
    if (cache.log.state.blocked_modes >= 0 && cache.log.state.quota_at > 0 &&
        cache.log.state.quota_at <= now + 5) {
        // The source counts blocked modes, not remaining percent, balance, or individual tasks.
        gemini.quota.known = true;
        gemini.quota.blocked_models = cache.log.state.blocked_modes;
        gemini.quota.availability_seen_at = cache.log.state.quota_at;
        gemini.quota.read_failed = !log_ok || !platform.gemini_running;
    }
    AgentSnap antigravity;
    antigravity.id = "antigravity"; antigravity.name = "Antigravity"; antigravity.client = "IDE";
    antigravity.available = platform.antigravity_available;
    antigravity.scan_error = platform.antigravity_error;
    if (!platform.endpoint_key.empty() && platform.endpoint_key != cache.endpoint) {
        cache.endpoint = platform.endpoint_key; cache.quota = {}; cache.quota_refresh_after = 0;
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
        if (!parse_antigravity_trajectories(platform.tasks_json,platform.tasks_seen_at,antigravity.sessions))
            antigravity.scan_error = "Antigravity task response malformed";
    }
    return {std::move(gemini),std::move(antigravity)};
}

}
