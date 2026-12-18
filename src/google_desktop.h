#pragma once

#include "scan.h"
#include <cstdint>
#include <string>
#include <vector>

namespace ap {

constexpr std::size_t google_desktop_max_bytes = 2 * 1024 * 1024;
constexpr double gemini_desktop_stale_seconds = 120;

struct GeminiLogEvent {
    enum Kind { NONE, STARTED, PLAN_RECEIVED, SUCCEEDED, ENDED_OK, ENDED_FAILED, QUOTA };
    Kind kind = NONE;
    double timestamp = 0;
    int blocked_modes = -1;
};

bool parse_gemini_desktop_line(const std::string& line, GeminiLogEvent& event);

struct GeminiLogState {
    std::string partial;
    bool dropping_line = false;
    bool state_known = false;
    State state = ST_RESTING;
    double event_at = 0;
    double last_log_at = 0;
    int blocked_modes = -1;
    double quota_at = 0;
};

void consume_gemini_desktop_bytes(GeminiLogState& state, const std::string& bytes,
                                 bool discontinuity = false, bool cut_first_line = false);
bool gemini_desktop_session(const GeminiLogState& state, bool app_running,
                            double launched_at, double now, Session& session);

struct AntigravityHub {
    int pid = 0;
    int http_port = 0;
    int https_port = 0;
    std::string version;
    std::string csrf_token;
};

bool parse_antigravity_hub(const std::string& body, AntigravityHub& hub);
bool parse_antigravity_quota(const std::string& body, double seen_at, Quota& quota);
/// RetrieveUserQuotaSummary：端点自己按「额度池 × 时间窗」汇总的读数，周窗只在这里给。
/// 与 GetUserStatus 同一条本机回环、同一套 pid/端口核对。追加进 quota，不清已有解析结果。
bool parse_antigravity_summary(const std::string& body, double seen_at, Quota& quota);
/// 某一池行下面该展开出哪些逐条配置读数：只按端点自己在组描述里列出的模型名判定，
/// 名字对不上就不挂（宁缺勿错，不拿读数相等当归属证据）。返回 model_windows 的下标。
/// 逐条读数只有 5 小时窗，因此非 "5h" 的窗（含周窗）一律返回空——别拿 5 小时的明细当周明细。
std::vector<size_t> pool_window_configs(const Quota& quota, size_t pool_index);
/// 某一池到底管哪些模型：抄端点写在这一组描述里的模型名，与时间窗无关，所以周行也答得出
/// 「这格 45% 管的是谁」。描述里认不出那句引导语就返回空——组名是粗标签，不能当成员清单。
std::vector<std::string> pool_models(const Quota& quota, size_t pool_index);
bool parse_antigravity_trajectories(const std::string& body, double observed_at,
                                  std::vector<Session>& sessions);

struct QuotaRow {
    std::string gid;                 // pool:<池> / fam:<基模型> / cfg:<原文 label>
    std::string pool, family, model; // 建组那一条给的归组依据
    bool known = false;              // 这一行有没有读数（没读数不画数字）
    double used = 0;
    long long resets = 0;
    std::vector<size_t> members;     // 本行成员：同组同读数
    std::vector<size_t> group;       // 整组成员：含别的读数与无读数，按原序
    int distinct = 1;                // 整组里有几种读数
};

/// 一份额度被逐条配置重复报数时该显示几行。分组只影响显示，model_windows 的原始
/// 读数一条不少；同组内读数不一致就分行，不取平均。
std::vector<QuotaRow> quota_display_rows(const Quota& quota);

struct GoogleDesktopPlatformResult {
    bool gemini_available = false;
    bool gemini_running = false;
    int gemini_pid = 0;
    double gemini_launched_at = 0;
    bool antigravity_available = false;
    bool tasks_ok = false;
    bool quota_attempted = false;
    bool quota_ok = false;
    bool summary_ok = false;
    double tasks_seen_at = 0;
    double quota_seen_at = 0;
    double summary_seen_at = 0;
    std::string endpoint_key;
    std::string tasks_json;
    std::string quota_json;
    std::string summary_json;
    std::string antigravity_error;
};

GoogleDesktopPlatformResult google_desktop_platform(const std::string& home,
                                                   const std::string& cached_endpoint,
                                                   double quota_refresh_after);
std::vector<AgentSnap> scan_google_desktop(const std::string& home, double now,
                                         double window_start);

}
