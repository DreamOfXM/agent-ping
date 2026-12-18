#pragma once

#include "scan.h"
#include <cstdint>
#include <string>
#include <vector>

namespace ap {

constexpr std::size_t google_desktop_max_bytes = 2 * 1024 * 1024;
/// 逐条轨迹 steps 的响应上限：实测一条 494 步的轨迹约 2.4MB，留余量但不开放无界。
constexpr std::size_t google_desktop_steps_max_bytes = 8 * 1024 * 1024;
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

/// 设置→「用量限额」这一页的读数（Gemini 桌面 App 自己的界面文字，经 Accessibility 读，
/// 不截屏、不读凭据）。区块标题（当前用量/每周限额/使用 AI 点数）是服务器下发的文案、
/// 不在 App 本地化文件里，所以只按出现顺序关联：第 1 个「已使用 N%」是 5 小时窗，
/// 第 2 个是周窗；每个百分比之后出现的第一个「重置时间」归它。读不出就留 unknown，
/// 绝不拿 token 用量推余额。
struct GeminiUsageReading {
    bool ok = false;
    bool five_known = false;
    double five_used = 0;       // 0..1
    double five_resets_at = 0;  // epoch；0 ＝ 没有或解析不出
    bool week_known = false;
    double week_used = 0;       // 0..1
    double week_resets_at = 0;
    bool points_known = false;
    double points = 0;          // 「使用 AI 点数」区块的剩余点数
    bool age_known = false;     // 页面自报的「更新时间」
    double age_seconds = 0;     // 这份快照已经旧了多少秒
};
bool parse_gemini_usage_text(const std::vector<std::string>& lines, double now,
                             GeminiUsageReading& out);
/// 设置页侧栏「用量限额」那一项的页名（Gemini App 各语言文案）：平台层靠它找行切页。
std::vector<std::string> gemini_usage_page_labels();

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
/// GetCascadeTrajectorySteps 的已用 tokens：每步 metadata.modelUsage 的
/// inputTokens/outputTokens/cacheReadTokens 加总。proto3 JSON 的 int64 是字符串，两种都认；
/// outputTokens 已含 thinking/response 两档不叠加；inputTokens 不含 cacheRead。
/// 同一 messageId 只记一次。body 不是 steps 响应返回 false；steps 里没有 modelUsage
/// 时 out 清零并返回 true。只读数值字段，不碰步骤正文。
bool parse_antigravity_step_usage(const std::string& body, UsageParts& out);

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
    bool gemini_usage_attempted = false;
    bool gemini_usage_ok = false;
    bool gemini_usage_busy = false;  // Gemini 在前台：不抢它的窗口，稍后再试
    bool gemini_usage_refresh = false;  // 这次读数配了刷新动作（开窗/切到用量页/切行重进）
    double gemini_usage_seen_at = 0;
    std::string gemini_usage_text;   // 用量页的 AXStaticText，一行一条（有上限）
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
    struct TrajectorySteps {
        std::string id;     // cascadeId
        std::string body;   // GetCascadeTrajectorySteps 的原始 JSON，只在内存里解析
        double seen_at = 0;
    };
    std::vector<TrajectorySteps> trajectory_steps;
};

GoogleDesktopPlatformResult google_desktop_platform(const std::string& home,
                                                   const std::string& cached_endpoint,
                                                   double quota_refresh_after,
                                                   double gemini_usage_refresh_after,
                                                   const std::vector<std::string>& trajectory_ids);
/// 读 Gemini 用量页时会 AXPress 它的「设置…」：那 1–2 秒里 Gemini 被激活成前台 App。
/// 面板的「失焦自动收」认这段是自家流程，不是用户切走了。
bool google_desktop_auto_refresh_active();
std::vector<AgentSnap> scan_google_desktop(const std::string& home, double now,
                                         double window_start);

}
