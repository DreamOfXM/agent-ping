#include "google_desktop.h"
#include "jsonl.h"

#include <cmath>
#include <cstdlib>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <string>

namespace {

int checks = 0;
int failures = 0;

void check(bool ok, const char* name) {
    ++checks;
    if (!ok) { ++failures; std::cerr << "FAIL " << name << '\n'; }
}

bool near(double a, double b) { return std::abs(a - b) < 0.00001; }

std::string gemini(const std::string& action, const std::string& stamp = "20261218-100000.125") {
    return "[" + stamp + "] [AppFlow] agentModeTask: " + action;
}

std::string quota_body(const std::string& models) {
    return "{\"userStatus\":{\"cascadeModelConfigData\":{\"clientModelConfigs\":[" + models + "]}}}";
}

void quota_tests() {
    ap::Quota q;
    const double seen = 1797588000;
    check(ap::parse_antigravity_quota(quota_body(
        "{\"label\":\"Zero\",\"quotaInfo\":{\"remainingFraction\":0,\"resetTime\":\"2026-12-19T00:00:00.125Z\"}},"
        "{\"label\":\"Full\",\"quotaInfo\":{\"remainingFraction\":1}},"
        "{\"label\":\"Partial\",\"quotaInfo\":{\"remainingFraction\":0.25}},"
        "{\"label\":\"Missing\",\"quotaInfo\":{}},"
        "{\"label\":\"NoInfo\"},"
        "{\"label\":\"Below\",\"quotaInfo\":{\"remainingFraction\":-0.01}},"
        "{\"label\":\"Above\",\"quotaInfo\":{\"remainingFraction\":1.01}},"
        "{\"label\":\"WrongType\",\"quotaInfo\":{\"remainingFraction\":\"0\"}},"
        "{\"modelId\":42,\"quotaInfo\":{\"remainingFraction\":0.5,\"resetTime\":\"2026-02-30T00:00:00Z\"}}"),seen,q),
        "quota schema");
    check(q.model_windows.size() == 9,"quota models remain separate");
    if (q.model_windows.size() == 9) {
        check(q.model_windows[0].window.known && near(q.model_windows[0].window.used,1),"explicit zero remaining");
        check(q.model_windows[1].window.known && near(q.model_windows[1].window.used,0),"full remaining");
        check(near(q.model_windows[2].window.used,0.75),"fraction conversion");
        for (int i = 3; i <= 7; ++i) check(!q.model_windows[i].window.known,"missing invalid fraction unknown");
        ap::Json reset;
        reset.kind = ap::Json::STR; reset.str = "2026-12-19T00:00:00.125Z";
        check(near(q.model_windows[0].window.resets_at,ap::json_date(reset)),"ISO UTC reset");
        check(q.model_windows[0].window.seen_at == seen,"actual quota observation time");
        check(q.model_windows[8].window.resets_at == 0,"invalid calendar reset unknown");
    }
    check(!q.balance.known && !q.credits_known && q.plan.empty() && !q.five.known && !q.week.known,
          "no invented balance plan or shared window");
    for (const std::string& body : {
        std::string("{"), std::string("{}"), std::string("{\"userStatus\":null}"),
        quota_body("{\"label\":\"Bad\",\"quotaInfo\":{\"remainingFraction\":nan}}"),
        quota_body("{\"label\":\"Bad\",\"quotaInfo\":{\"remainingFraction\":+0}}"),
        quota_body("{\"label\":\"Bad\",\"quotaInfo\":{\"remainingFraction\":01}}"),
        quota_body("{\"label\":\"Bad\",\"quotaInfo\":{\"remainingFraction\":.5}}"),
        quota_body("{\"label\":\"Bad\",\"quotaInfo\":{\"remainingFraction\":0,\"remainingFraction\":1}}"),
        quota_body("") + " junk", quota_body("") + " {}"}) {
        check(!ap::parse_antigravity_quota(body,seen,q),"malformed quota rejected");
        check(q.model_windows.empty(),"malformed quota clears output");
    }
    check(ap::parse_antigravity_quota(quota_body(
        "{\"label\":\"Overflow\",\"quotaInfo\":{\"remainingFraction\":1e999}}"),seen,q) &&
        q.model_windows.size() == 1 && !q.model_windows[0].window.known,"overflow fraction unknown");
    check(ap::parse_antigravity_quota(quota_body(""),seen,q) && !q.known,"empty quota valid unknown");
    std::string nineteen;
    for (int i = 0; i < 19; ++i) {
        if (i) nineteen += ',';
        nineteen += "{\"label\":\"Model " + std::to_string(i) + "\",\"quotaInfo\":{\"remainingFraction\":0.4}}";
    }
    check(ap::parse_antigravity_quota(quota_body(nineteen),seen,q) && q.model_windows.size() == 19,
          "identical readings do not prove shared pool");
    check(!ap::parse_antigravity_quota(quota_body(""),0,q),"invalid observation rejected");
}

std::string status_body(const std::string& configs, const std::string& groups) {
    return "{\"userStatus\":{\"cascadeModelConfigData\":{\"clientModelConfigs\":[" + configs + "]" +
           (groups.empty() ? "" : "," + groups) + "}}}";
}

/// 端点给的目录形状：groupedModels 说哪些后缀是推理档位，modelId 前缀说是不是第一方
/// Gemini。界面按这两条归组显示，读数一致与否决定拆不拆行（12-18 用户实拍 19 条重复）。
void group_tests() {
    const double seen = 1797588000;
    const std::string catalog =
        "\"groupedModels\":{"
        "\"gemini-4-neon\":{\"displayName\":\"Gemini 4 Neon\",\"supportedThinkingLevels\":["
        "{\"thinkingSuffix\":\"low\",\"thinkingDisplayName\":\"Low\"},"
        "{\"thinkingSuffix\":\"high\",\"thinkingDisplayName\":\"High\"}]},"
        "\"claude-opus-5-5\":{\"displayName\":\"Claude Opus 5.5\",\"supportedThinkingLevels\":["
        "{\"thinkingSuffix\":\"high\",\"thinkingDisplayName\":\"High\"}]},"
        "\"bare-model\":{\"supportedThinkingLevels\":[]}}";
    const std::string configs =
        "{\"label\":\"Gemini 4 Neon (High)\",\"modelId\":\"gemini-4-neon-high\","
            "\"quotaInfo\":{\"remainingFraction\":0.5,\"resetTime\":\"2026-12-19T00:00:00Z\"}},"
        "{\"label\":\"Gemini 4 Neon (Low)\",\"modelId\":\"gemini-4-neon-low\","
            "\"quotaInfo\":{\"remainingFraction\":0.5,\"resetTime\":\"2026-12-19T00:00:00Z\"}},"
        "{\"label\":\"Orchestrator (Neon)\",\"modelId\":\"gemini-pro-orchestrator-neon\","
            "\"quotaInfo\":{\"remainingFraction\":0.5,\"resetTime\":\"2026-12-19T00:00:00Z\"}},"
        "{\"label\":\"Claude Opus 5.5 (High)\",\"modelId\":\"claude-opus-5-5-high\","
            "\"quotaInfo\":{\"remainingFraction\":1}},"
        "{\"label\":\"Claude Opus 5.5 (Medium)\",\"modelId\":\"claude-opus-5-5-medium\","
            "\"quotaInfo\":{\"remainingFraction\":1}},"
        "{\"label\":\"Bare\",\"modelId\":\"bare-model\",\"quotaInfo\":{\"remainingFraction\":0.25}},"
        "{\"label\":\"Mistral Big\",\"modelId\":\"mistral-large-high\",\"quotaInfo\":{}},"
        "{\"label\":\"NoId\",\"quotaInfo\":{\"remainingFraction\":0.5}}";
    ap::Quota q;
    check(ap::parse_antigravity_quota(status_body(configs, catalog), seen, q) &&
          q.model_windows.size() == 8, "grouped quota keeps every config");
    if (q.model_windows.size() != 8) return;
    check(q.model_windows[0].family == "Gemini 4 Neon" && q.model_windows[0].tier == "High" &&
          q.model_windows[0].pool == "gemini", "modelId splits into family and tier");
    check(q.model_windows[2].pool == "gemini" && q.model_windows[2].family.empty() &&
          q.model_windows[2].tier.empty(), "orchestrator shares the gemini pool but is not a tier");
    check(q.model_windows[3].family == "Claude Opus 5.5" && q.model_windows[3].pool.empty(),
          "third-party model keeps its own family and joins no pool");
    check(q.model_windows[4].family.empty() && q.model_windows[4].tier.empty(),
          "suffix absent from supportedThinkingLevels is not a tier");
    check(q.model_windows[5].family == "bare-model" && q.model_windows[5].tier.empty(),
          "missing displayName falls back to the group key");
    check(q.model_windows[6].pool.empty() && q.model_windows[6].family.empty(),
          "unknown vendor model joins nothing");
    std::vector<ap::QuotaRow> rows = ap::quota_display_rows(q);
    check(rows.size() == 6, "one row per pool, family or lone config");
    if (rows.size() != 6) return;
    check(rows[0].gid == "pool:gemini" && rows[0].members.size() == 3 && rows[0].distinct == 1,
          "shared gemini quota shows once");
    check(rows[1].gid == "fam:Claude Opus 5.5" && rows[1].members.size() == 1,
          "listed tier collapses onto its base model");
    check(rows[2].gid == "cfg:Claude Opus 5.5 (Medium)" && rows[2].members.size() == 1,
          "unlisted tier stays its own row");
    check(rows[4].gid == "cfg:Mistral Big" && !rows[4].known, "group without a reading stays unknown");
    check(rows[5].gid == "cfg:NoId", "config without modelId is not merged by equal reading");
    int drawn = 0;
    for (const ap::QuotaRow& r : rows) if (r.known) ++drawn;
    check(drawn == 5, "rows without a reading draw nothing");

    // 同一池里读数不一致：拆成几行，各自带整组明细，绝不取平均。
    ap::Quota split;
    check(ap::parse_antigravity_quota(status_body(
        "{\"label\":\"A\",\"modelId\":\"gemini-4-neon-high\",\"quotaInfo\":{\"remainingFraction\":0.9}},"
        "{\"label\":\"B\",\"modelId\":\"gemini-4-neon-low\",\"quotaInfo\":{\"remainingFraction\":0.4}}",
        catalog), seen, split), "split quota parsed");
    std::vector<ap::QuotaRow> srows = ap::quota_display_rows(split);
    check(srows.size() == 2 && srows[0].gid == "pool:gemini" && srows[1].gid == "pool:gemini" &&
          srows[0].distinct == 2 && srows[1].distinct == 2 && srows[0].group.size() == 2,
          "conflicting readings stay separate rows with the full group");
    check(!srows[0].members.empty() && std::abs(srows[0].used - 0.1) < 1e-9 &&
          std::abs(srows[1].used - 0.6) < 1e-9, "split rows keep their own readings");

    // 没有 groupedModels（老版本或换了形状）：只按文档口径并 Gemini 池，其余逐条。
    ap::Quota plain;
    check(ap::parse_antigravity_quota(status_body(configs, ""), seen, plain) &&
          plain.model_windows.size() == 8, "quota without catalog still parses");
    std::vector<ap::QuotaRow> prows = ap::quota_display_rows(plain);
    check(prows.size() == 6 && prows[0].gid == "pool:gemini" && prows[0].members.size() == 3 &&
          prows[1].gid == "cfg:Claude Opus 5.5 (High)", "no catalog means no tier merging");

    // 实测过的真实响应：13 条第一方 Gemini（含 orchestrator 配对）共用一个读数，
    // 6 条 Claude 分成两个基模型。曾经的界面把它铺成 19 行，看着像 19 份独立余额。
    std::string real_configs, real_groups = "\"groupedModels\":{";
    const char* gemini_ids[] = {"gemini-4-neon-high","gemini-4-neon-xhigh","gemini-4-neon-medium",
        "gemini-4-neon-low","gemini-4-carbon-medium","gemini-4-carbon-high","gemini-4-carbon-low",
        "gemini-4-hydrogen-high","gemini-4-hydrogen-xhigh","gemini-4-hydrogen-medium",
        "gemini-4-hydrogen-low","gemini-pro-orchestrator-neon","gemini-pro-orchestrator"};
    for (std::size_t i = 0; i < sizeof(gemini_ids) / sizeof(*gemini_ids); ++i) {
        if (i) real_configs += ',';
        real_configs += "{\"label\":\"" + std::string(gemini_ids[i]) + "\",\"modelId\":\"" +
            gemini_ids[i] + "\",\"quotaInfo\":{\"remainingFraction\":0.988867,"
            "\"resetTime\":\"2026-12-18T05:41:26Z\"}}";
    }
    const char* claude_ids[] = {"claude-opus-5-5-low","claude-opus-5-5-medium","claude-opus-5-5-high",
        "claude-sonnet-5-5-low","claude-sonnet-5-5-medium","claude-sonnet-5-5-high"};
    for (std::size_t i = 0; i < sizeof(claude_ids) / sizeof(*claude_ids); ++i) {
        real_configs += ",{\"label\":\"" + std::string(claude_ids[i]) + "\",\"modelId\":\"" +
            claude_ids[i] + "\",\"quotaInfo\":{\"remainingFraction\":1,"
            "\"resetTime\":\"2026-12-18T08:16:40Z\"}}";
    }
    real_groups += "\"gemini-4-neon\":{\"displayName\":\"Gemini 4 Neon\",\"supportedThinkingLevels\":["
        "{\"thinkingSuffix\":\"low\",\"thinkingDisplayName\":\"Low\"},"
        "{\"thinkingSuffix\":\"medium\",\"thinkingDisplayName\":\"Medium\"},"
        "{\"thinkingSuffix\":\"high\",\"thinkingDisplayName\":\"High\"},"
        "{\"thinkingSuffix\":\"xhigh\",\"thinkingDisplayName\":\"Extra High\"}]},"
        "\"gemini-4-carbon\":{\"displayName\":\"Gemini 4 Carbon\",\"supportedThinkingLevels\":["
        "{\"thinkingSuffix\":\"low\",\"thinkingDisplayName\":\"Low\"}]},"
        "\"gemini-4-hydrogen\":{\"displayName\":\"Gemini 4 Hydrogen\",\"supportedThinkingLevels\":["
        "{\"thinkingSuffix\":\"low\",\"thinkingDisplayName\":\"Low\"}]},"
        "\"claude-opus-5-5\":{\"displayName\":\"Claude Opus 5.5\",\"supportedThinkingLevels\":["
        "{\"thinkingSuffix\":\"low\",\"thinkingDisplayName\":\"Low\"},"
        "{\"thinkingSuffix\":\"medium\",\"thinkingDisplayName\":\"Medium\"},"
        "{\"thinkingSuffix\":\"high\",\"thinkingDisplayName\":\"High\"}]},"
        "\"claude-sonnet-5-5\":{\"displayName\":\"Claude Sonnet 5.5\",\"supportedThinkingLevels\":["
        "{\"thinkingSuffix\":\"low\",\"thinkingDisplayName\":\"Low\"},"
        "{\"thinkingSuffix\":\"medium\",\"thinkingDisplayName\":\"Medium\"},"
        "{\"thinkingSuffix\":\"high\",\"thinkingDisplayName\":\"High\"}]}}";
    ap::Quota real;
    check(ap::parse_antigravity_quota(status_body(real_configs, real_groups), seen, real) &&
          real.model_windows.size() == 19, "real-shaped quota keeps all 19 readings");
    std::vector<ap::QuotaRow> rrows = ap::quota_display_rows(real);
    check(rrows.size() == 3, "19 configs of 3 quota groups show as 3 rows");
    if (rrows.size() == 3) {
        check(rrows[0].gid == "pool:gemini" && rrows[0].group.size() == 13 && rrows[0].distinct == 1,
              "gemini pool covers every first-party config including orchestrator");
        check(rrows[1].gid == "fam:Claude Opus 5.5" && rrows[1].group.size() == 3 &&
              rrows[1].members.size() == 3, "claude opus tiers collapse into its base model");
        check(rrows[2].gid == "fam:Claude Sonnet 5.5" && rrows[2].group.size() == 3,
              "claude sonnet stays separate from opus");
        check(std::abs(rrows[0].used - rrows[1].used) > 1e-9,
              "equal readings were never the reason for the split");
    }

    // 周额度只在 RetrieveUserQuotaSummary 里，GetUserStatus 的逐条 quotaInfo 只有 5 小时窗。
    // 12-18 那台机器实测：5 小时窗剩 98.9%，周窗只剩 45.3%——只读前者就会把「这周快用完了」
    // 显示成一屏「98.9%」，而这正是用户点名要修的那一格。
    const std::string summary =
        "{\"response\":{\"groups\":["
        "{\"displayName\":\"Gemini Models\",\"description\":\"Models within this group: "
            "Gemini 4 Neon, Gemini 4 Carbon, Gemini 4 Hydrogen, Orchestrator (Neon), Orchestrator (Carbon)\","
            "\"buckets\":["
            "{\"bucketId\":\"gemini-weekly\",\"displayName\":\"Weekly Limit Remaining\",\"window\":\"weekly\","
                "\"remainingFraction\":0.45278904,\"resetTime\":\"2026-12-22T03:25:03Z\"},"
            "{\"bucketId\":\"gemini-5h\",\"displayName\":\"Five Hour Limit Remaining\",\"window\":\"5h\","
                "\"remainingFraction\":0.9888673,\"resetTime\":\"2026-12-18T05:41:26Z\"}]},"
        "{\"displayName\":\"Claude and GPT models\",\"description\":\"Models within this group: "
            "Claude Opus 5.5, Claude Sonnet 5.5\","
            "\"buckets\":["
            "{\"bucketId\":\"3p-weekly\",\"displayName\":\"Weekly Limit Remaining\",\"window\":\"weekly\","
                "\"remainingFraction\":0.59915626,\"resetTime\":\"2026-12-22T11:56:56Z\"},"
            "{\"bucketId\":\"3p-5h\",\"displayName\":\"Five Hour Limit Remaining\",\"window\":\"5h\","
                "\"remainingFraction\":1},"
            "{\"bucketId\":\"out-of-range\",\"window\":\"5h\",\"remainingFraction\":2},"
            "{\"bucketId\":\"no-fraction\",\"window\":\"5h\"}]}]}}";
    ap::Quota sum = real;
    check(ap::parse_antigravity_summary(summary, seen, sum), "summary response parsed");
    check(sum.pool_windows.size() == 4, "fraction out of range and missing fraction are dropped");
    if (sum.pool_windows.size() == 4) {
        const ap::Quota::PoolWindow& wk = sum.pool_windows[0];
        check(wk.group == "Gemini Models" && wk.window == "weekly" && wk.bucket == "gemini-weekly" &&
              wk.reading.known && std::abs(wk.reading.used - (1 - 0.45278904)) < 1e-9 &&
              wk.reading.window_min == 7 * 1440, "weekly window kept verbatim, not merged with the 5h one");
        check(wk.reading.resets_at > sum.pool_windows[1].reading.resets_at,
              "each window carries its own reset time");
        const ap::Quota::PoolWindow& free = sum.pool_windows[3];   // 3p-5h：实测没有 resetTime
        check(free.reading.known && free.reading.used == 0 && free.reading.resets_at == 0,
              "a window without resetTime reports remaining and invents no deadline");
        check(sum.five.known && sum.week.known && sum.week.used > sum.five.used,
              "the pill takes the binding window: weekly is tighter than 5h here");
        // 明细只挂在 5 小时行：逐条配置的 quotaInfo 没有周窗，挂到周行上就是拿 5 小时的数冒充。
        check(ap::pool_window_configs(sum, 0).empty() && ap::pool_window_configs(sum, 2).empty(),
              "weekly rows get no per-config detail");
        // 周行不给逐条读数，但得说清这一格管哪些模型；成员名与时间窗无关，所以两行都给得出。
        check(ap::pool_models(sum, 0).size() == 5 && ap::pool_models(sum, 0) == ap::pool_models(sum, 1),
              "the weekly row can name its own pool: membership is window-independent");
        const std::vector<std::string> wk3p = ap::pool_models(sum, 2);
        check(wk3p.size() == 2 && wk3p[0].find("Gemini") == std::string::npos &&
              wk3p[1].find("Gemini") == std::string::npos,
              "the third-party pool holds no Gemini model: two pools, not one");
    }
    // 成员只认端点自己那句引导语。组名写着 "Claude and GPT models"，而它自己列的清单里一个
    // GPT 都没有——照组名念就是替端点编成员，所以认不出引导语时宁可留空。
    ap::Quota scope;
    check(ap::parse_antigravity_summary(
        "{\"response\":{\"groups\":["
        "{\"displayName\":\"Claude and GPT models\",\"description\":\"Models within this group: "
            "Claude Opus 5.5, Claude Sonnet 5.5\",\"buckets\":["
            "{\"bucketId\":\"3p-weekly\",\"window\":\"weekly\",\"remainingFraction\":0.6}]},"
        "{\"displayName\":\"Mystery\",\"description\":\"Nothing is listed here\",\"buckets\":["
            "{\"bucketId\":\"mx-weekly\",\"window\":\"weekly\",\"remainingFraction\":0.5}]}]}}",
        seen, scope), "scope sample parsed");
    const std::vector<std::string> named = ap::pool_models(scope, 0);
    check(named.size() == 2 && named[0] == "Claude Opus 5.5" && named[1] == "Claude Sonnet 5.5",
          "pool members are copied verbatim from the endpoint's description");
    check(ap::pool_models(scope, 1).empty(), "an unrecognized description invents no members");
    check(!ap::parse_antigravity_summary("not json", seen, sum) &&
          !ap::parse_antigravity_summary("{\"response\":{}}", seen, sum),
          "malformed or shapeless summary is refused, not silently empty");
    check(!ap::parse_antigravity_summary(summary, 0, sum), "summary without a reading time is refused");

    // 配置归到哪个池，只认端点自己在组描述里写的模型名；名字对不上就不挂（宁缺勿错）。
    const std::string att_catalog =
        "\"groupedModels\":{"
        "\"gemini-4-neon\":{\"displayName\":\"Gemini 4 Neon\",\"supportedThinkingLevels\":["
        "{\"thinkingSuffix\":\"high\",\"thinkingDisplayName\":\"High\"}]},"
        "\"gemini-4-carbon\":{\"displayName\":\"Gemini 4 Carbon\",\"supportedThinkingLevels\":["
        "{\"thinkingSuffix\":\"low\",\"thinkingDisplayName\":\"Low\"}]},"
        "\"claude-opus-5-5\":{\"displayName\":\"Claude Opus 5.5\",\"supportedThinkingLevels\":["
        "{\"thinkingSuffix\":\"high\",\"thinkingDisplayName\":\"High\"}]},"
        "\"claude-sonnet-5-5\":{\"displayName\":\"Claude Sonnet 5.5\",\"supportedThinkingLevels\":["
        "{\"thinkingSuffix\":\"high\",\"thinkingDisplayName\":\"High\"}]}}";
    ap::Quota att;
    check(ap::parse_antigravity_quota(status_body(
        "{\"label\":\"Gemini 4 Neon (High)\",\"modelId\":\"gemini-4-neon-high\","
            "\"quotaInfo\":{\"remainingFraction\":0.9888673,\"resetTime\":\"2026-12-18T05:41:26Z\"}},"
        "{\"label\":\"Gemini 4 Carbon (Low)\",\"modelId\":\"gemini-4-carbon-low\","
            "\"quotaInfo\":{\"remainingFraction\":0.9888673,\"resetTime\":\"2026-12-18T05:41:26Z\"}},"
        "{\"label\":\"Orchestrator (Neon)\",\"modelId\":\"gemini-pro-orchestrator-neon\","
            "\"quotaInfo\":{\"remainingFraction\":0.9888673,\"resetTime\":\"2026-12-18T05:41:26Z\"}},"
        "{\"label\":\"Claude Opus 5.5 (High)\",\"modelId\":\"claude-opus-5-5-high\","
            "\"quotaInfo\":{\"remainingFraction\":1}},"
        "{\"label\":\"Claude Sonnet 5.5 (High)\",\"modelId\":\"claude-sonnet-5-5-high\","
            "\"quotaInfo\":{\"remainingFraction\":1}},"
        "{\"label\":\"GPT 5.2 (High)\",\"modelId\":\"gpt-5-2-high\","
            "\"quotaInfo\":{\"remainingFraction\":1}}",
        att_catalog), seen, att) && ap::parse_antigravity_summary(summary, seen, att),
        "attribution sample parsed");
    if (att.pool_windows.size() == 4) {
        const std::vector<size_t> g = ap::pool_window_configs(att, 1);
        check(g.size() == 3 && att.model_windows[g[0]].model == "Gemini 4 Neon (High)" &&
              att.model_windows[g[2]].model == "Orchestrator (Neon)",
              "5h row lists the configs its own group names, tiers and orchestrator alike");
        const std::vector<size_t> p = ap::pool_window_configs(att, 3);
        check(p.size() == 2 && att.model_windows[p[0]].model == "Claude Opus 5.5 (High)",
              "third-party 5h row covers only the models its group lists");
        bool gpt_claimed = false;
        for (size_t pi = 0; pi < att.pool_windows.size(); ++pi)
            for (size_t i : ap::pool_window_configs(att, pi))
                if (att.model_windows[i].model == "GPT 5.2 (High)") gpt_claimed = true;
        check(!gpt_claimed, "a model the group description omits is not forced into a pool");
    }
}

void trajectory_tests() {
    const double now = 1797588000;
    std::vector<ap::Session> sessions;
    for (const auto& entry : {
        std::pair<const char*,ap::State>{"\"CASCADE_RUN_STATUS_IDLE\"",ap::ST_RESTING},
        {"\"CASCADE_RUN_STATUS_RUNNING\"",ap::ST_WORKING},
        {"\"CASCADE_RUN_STATUS_CANCELING\"",ap::ST_WORKING},
        {"\"CASCADE_RUN_STATUS_BUSY\"",ap::ST_WORKING},
        {"\"RUNNING\"",ap::ST_WORKING}, {"\"CANCELING\"",ap::ST_WORKING},
        {"\"BUSY\"",ap::ST_WORKING}, {"1",ap::ST_RESTING}, {"2",ap::ST_WORKING},
        {"3",ap::ST_WORKING}, {"4",ap::ST_WORKING}}) {
        std::string body = "{\"trajectorySummaries\":{\"real-fixture-id\":{\"trajectoryId\":\"real-fixture-id\","
            "\"status\":" + std::string(entry.first) + ",\"summary\":\"private fixture title\","
            "\"createdTime\":\"2026-12-16T00:00:00Z\",\"lastModifiedTime\":\"2026-12-17T00:00:00Z\"}}}";
        check(ap::parse_antigravity_trajectories(body,now,sessions) && sessions.size() == 1,"trajectory status schema");
        if (sessions.size() != 1) continue;
        check(sessions[0].state == entry.second,"string numeric native status");
        check(sessions[0].id == "real-fixture-id" && sessions[0].client == "IDE","real id IDE identity");
        check(sessions[0].tokens == 0 && sessions[0].turns == 0 && sessions[0].credits == 0,"no fabricated usage");
        if (entry.second == ap::ST_WORKING) check(sessions[0].last_activity == now,"cross midnight running remains live");
        else check(sessions[0].last_activity < now && !sessions[0].inferred_wait,"idle not needs user");
    }
    for (const char* evidence : {"\"notFullyIdle\":true", "\"hasRunningSubagents\":true", "\"backgroundTaskCount\":2"}) {
        std::string body = "{\"trajectorySummaries\":{\"fixture\":{\"status\":1," + std::string(evidence) + "}}}";
        check(ap::parse_antigravity_trajectories(body,now,sessions) && sessions.size() == 1 &&
              sessions[0].state == ap::ST_WORKING,"background positive run evidence");
    }
    check(ap::parse_antigravity_trajectories(
        "{\"trajectorySummaries\":{\"fixture\":{\"status\":2,\"killed\":true,\"backgroundTaskCount\":3}}}",now,sessions) &&
        sessions.size() == 1 && sessions[0].state == ap::ST_RESTING,"killed suppresses working");
    check(ap::parse_antigravity_trajectories(
        "{\"trajectorySummaries\":{\"fixture\":{\"status\":1,\"notFullyIdle\":false,\"hasRunningSubagents\":false,\"backgroundTaskCount\":0}}}",
        now,sessions) && sessions.size() == 1 && sessions[0].state == ap::ST_RESTING,"explicit idle background zero");
    check(ap::parse_antigravity_trajectories(
        "{\"trajectorySummaries\":{\"fixture\":{\"status\":1,\"workspaces\":[{\"unknownNativeThing\":\"/not-guessed\"}]}}}",
        now,sessions) && sessions.size() == 1 && sessions[0].cwd.empty(),"unknown workspace schema not guessed");
    check(ap::parse_antigravity_trajectories(
        "{\"trajectorySummaries\":{\"fixture\":{\"status\":1,\"workspaces\":[{\"uri\":\"file:///tmp/fixture%20project\"}]}}}",
        now,sessions) && sessions.size() == 1 && sessions[0].cwd == "/tmp/fixture project","known workspace URI");
    check(ap::parse_antigravity_trajectories(
        "{\"trajectorySummaries\":{\"fixture\":{\"status\":1,\"workspaces\":[\"file://remote/tmp/no\"]}}}",
        now,sessions) && sessions.size() == 1 && sessions[0].cwd.empty(),"remote workspace URI rejected");
    for (const char* status : {"0", "5", "2.5", "\"UNKNOWN\"", "null", "true"}) {
        std::string body = "{\"trajectorySummaries\":{\"fixture\":{\"status\":" + std::string(status) + "}}}";
        check(ap::parse_antigravity_trajectories(body,now,sessions) && sessions.empty(),"unknown status not fabricated");
    }
    check(ap::parse_antigravity_trajectories("{\"trajectorySummaries\":{\"fixture\":{}}}",now,sessions) &&
          sessions.empty(),"missing status not fabricated");
    check(!ap::parse_antigravity_trajectories("{\"trajectorySummaries\":[]}",now,sessions) && sessions.empty(),
          "malformed tasks clears live state");
    check(ap::parse_antigravity_trajectories("{\"trajectorySummaries\":{}}",now,sessions) && sessions.empty(),"empty tasks successful");
}

void gemini_tests() {
    ap::GeminiLogEvent e;
    for (const char* action : {"started", "planReceived", "succeeded", "ended (success=true)", "ended (success=false)"})
        check(ap::parse_gemini_desktop_line(gemini(action),e),"exact Gemini task event");
    for (const std::string& line : {
        std::string("[20261218-100000.125] [Voice] started"),
        std::string("[20261218-100000.125] [S3speech] ended (success=true)"),
        std::string("[20261218-100000.125] [RemoteControl] started"),
        gemini("started another task"), gemini("ended"), gemini("ended (success=maybe)"),
        gemini("started","20260230-100000.125"), std::string("[AppFlow] agentModeTask: started")})
        check(!ap::parse_gemini_desktop_line(line,e),"unrelated invalid Gemini event rejected");
    ap::GeminiLogState state;
    ap::Session session;
    std::string start = gemini("started");
    ap::parse_gemini_desktop_line(start,e);
    const double timestamp = e.timestamp;
    check(timestamp > 0,"Gemini local timestamp");
    ap::consume_gemini_desktop_bytes(state,start.substr(0,25),true);
    check(!state.state_known,"partial line not prematurely parsed");
    ap::consume_gemini_desktop_bytes(state,start.substr(25));
    check(!state.state_known,"complete bytes without newline remain partial");
    ap::consume_gemini_desktop_bytes(state,"\n");
    check(state.state_known && state.state == ap::ST_WORKING,"incremental partial completed");
    check(ap::gemini_desktop_session(state,true,timestamp-1,timestamp+1,session) &&
          session.id == "gemini-app" && session.client == "App" && session.state == ap::ST_WORKING,
          "single app aggregate identity");
    check(!ap::gemini_desktop_session(state,false,0,timestamp+1,session),"shutdown suppresses ongoing");
    check(!ap::gemini_desktop_session(state,true,timestamp+20,timestamp+21,session),"restart rejects previous app run");
    check(!ap::gemini_desktop_session(state,true,0,timestamp+ap::gemini_desktop_stale_seconds+1,session),"stale suppresses ongoing");
    ap::consume_gemini_desktop_bytes(state,"[20261218-100001.125] [RemoteControl] ended\n");
    check(state.state == ap::ST_WORKING,"unrelated end cannot terminate task");
    ap::consume_gemini_desktop_bytes(state,gemini("planReceived","20261218-100002.125")+"\n");
    check(state.state == ap::ST_WORKING,"plan received aggregate running");
    ap::consume_gemini_desktop_bytes(state,gemini("succeeded","20261218-100003.125")+"\n");
    check(state.state == ap::ST_RESTING,"succeeded terminal");
    ap::consume_gemini_desktop_bytes(state,gemini("ended (success=false)","20261218-100004.125")+"\n");
    check(state.state == ap::ST_FAILED,"failed end terminal");
    ap::consume_gemini_desktop_bytes(state,gemini("ended (success=true)","20261218-100005.125")+"\n");
    check(state.state == ap::ST_RESTING,"successful end terminal");
    ap::consume_gemini_desktop_bytes(state,"[20261218-100006.125] Quota info updated, 0 modes over quota\n");
    const double quota_at = state.quota_at;
    check(state.blocked_modes == 0 && quota_at > timestamp,"Gemini blocked modes zero not percent");
    ap::consume_gemini_desktop_bytes(state,"",true);
    check(!state.state_known,"truncation or rotation invalidates aggregate");
    check(state.quota_at == quota_at && state.blocked_modes == 0,"discontinuity cannot refresh quota time");
    ap::consume_gemini_desktop_bytes(state,start + "\n",true,true);
    check(!state.state_known,"bounded tail cut first line discarded");
    ap::consume_gemini_desktop_bytes(state,gemini("started","20261218-100007.125")+"\n");
    check(state.state_known && state.state == ap::ST_WORKING,"fresh event restores aggregate after gap");
    ap::consume_gemini_desktop_bytes(state,gemini("ended (success=false)")+"\n");
    check(state.state == ap::ST_WORKING,"older events do not overwrite latest aggregate");
    ap::consume_gemini_desktop_bytes(state,std::string(65*1024,'x'));
    check(!state.state_known && state.partial.empty(),"oversized partial bounded unknown");
    ap::consume_gemini_desktop_bytes(state,"\n"+gemini("started","20261218-100008.125")+"\n");
    check(state.state_known,"recovery after oversized line");
    for (const char* count : {"-1", "1.2", "2147483648", "unknown"})
        check(!ap::parse_gemini_desktop_line("[20261218-100000.125] Quota info updated, " +
              std::string(count) + " modes over quota",e),"invalid Gemini count not percentage");
}

void hub_tests() {
    ap::AntigravityHub hub;
    check(ap::parse_antigravity_hub(
        "{\"pid\":123,\"httpPort\":43210,\"httpsPort\":43211,\"lsVersion\":\"fixture\",\"csrfToken\":\"fixture-only\"}",hub) &&
        hub.pid == 123 && hub.http_port == 43210,"dynamic hub fields");
    for (const char* body : {
        "{}", "{\"pid\":123,\"httpPort\":0,\"csrfToken\":\"fixture-only\"}",
        "{\"pid\":123,\"httpPort\":65536,\"csrfToken\":\"fixture-only\"}",
        "{\"pid\":1.5,\"httpPort\":43210,\"csrfToken\":\"fixture-only\"}",
        "{\"pid\":123,\"httpPort\":43210}",
        "{\"pid\":123,\"httpPort\":43210,\"csrfToken\":\"bad\\r\\nheader\"}"})
        check(!ap::parse_antigravity_hub(body,hub) && hub.csrf_token.empty(),"unsafe missing hub rejected");
    check(!ap::parse_antigravity_hub(std::string(65*1024,' '),hub),"hub size cap");
}

int live_safe() {
    const char* home = std::getenv("HOME");
    if (!home) return 2;
    double now = std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
    auto snaps = ap::scan_google_desktop(home,now,0);
    for (const auto& snap : snaps) {
        int working = 0, resting = 0, failed = 0;
        for (const auto& session : snap.sessions) {
            if (session.state == ap::ST_WORKING) ++working;
            if (session.state == ap::ST_RESTING) ++resting;
            if (session.state == ap::ST_FAILED) ++failed;
        }
        std::cout << snap.name << " available=" << snap.available << " sessions=" << snap.sessions.size()
                  << " working=" << working << " resting=" << resting << " failed=" << failed << '\n';
        if (snap.id == "gemini") {
            std::cout << "  aggregate_only=true numeric_remaining=unsupported";
            if (snap.quota.blocked_models >= 0) std::cout << " blocked_modes=" << snap.quota.blocked_models;
            std::cout << '\n';
        }
        auto safe = [](const std::string& s) {
            std::string out;
            for (unsigned char c : s) if (c >= 32 && c != 127) out += static_cast<char>(c);
            return out;
        };
        for (const auto& model : snap.quota.model_windows) {
            std::cout << "  model=" << safe(model.model) << " quota_known=" << model.window.known;
            if (model.window.known) std::cout << " used_fraction=" << model.window.used
                                              << " resets_at=" << (long long)model.window.resets_at;
            if (!model.pool.empty()) std::cout << " pool=" << safe(model.pool);
            if (!model.family.empty()) std::cout << " family=" << safe(model.family);
            if (!model.tier.empty()) std::cout << " tier=" << safe(model.tier);
            std::cout << '\n';
        }
        const std::vector<ap::QuotaRow> rows = ap::quota_display_rows(snap.quota);
        int drawn = 0;
        for (const ap::QuotaRow& r : rows) if (r.known) ++drawn;
        std::cout << "  quota_configs=" << snap.quota.model_windows.size() << " quota_rows=" << drawn << '\n';
        for (const ap::Quota::PoolWindow& pw : snap.quota.pool_windows)
            std::cout << "  pool=" << pw.group << " window=" << pw.window << " bucket=" << pw.bucket
                      << " remaining=" << std::fixed << std::setprecision(4)
                      << (1 - pw.reading.used) * 100 << "% resets_at=" << (long long)pw.reading.resets_at
                      << " configs=" << ap::pool_window_configs(snap.quota,
                              &pw - snap.quota.pool_windows.data()).size() << '\n';
        for (const ap::Quota::PoolWindow& pw : snap.quota.pool_windows) {
            std::cout << "  members[" << pw.bucket << "]";
            for (const std::string& n : ap::pool_models(snap.quota,
                     &pw - snap.quota.pool_windows.data())) std::cout << " |" << safe(n);
            std::cout << '\n';
        }
        for (const ap::QuotaRow& r : rows) {
            if (!r.known) continue;
            std::cout << "    row=" << safe(r.gid) << " configs=" << r.members.size()
                      << " group=" << r.group.size() << " readings=" << r.distinct
                      << " resets=" << r.resets;
            for (size_t i : r.members) std::cout << " |" << safe(snap.quota.model_windows[i].model);
            std::cout << '\n';
        }
    }
    return 0;
}

}

int main(int argc, char** argv) {
    if (argc == 2 && std::string(argv[1]) == "--live-safe") return live_safe();
    if (argc != 1) { std::cerr << "usage: google_desktop_probe [--live-safe]\n"; return 2; }
    quota_tests(); group_tests(); trajectory_tests(); gemini_tests(); hub_tests();
    std::cout << "Google desktop fixtures: " << checks << " checks, " << failures << " failures\n";
    return failures ? 1 : 0;
}
