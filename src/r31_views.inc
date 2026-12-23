// ═══════════════════════════════════════════════════════════════════════════
// r31 版式层：一块 416×850 的浮层，六屏（总览 / 用量 / 账户 / 工具 / 详情 /
// 完成记录）加两处固定脚注。逐条对照 agent-notify/r31 的 app.css / base.css 与
// app.js 里的 render 函数；数字都是稿子的真实声明，不是按 340 版按比例放大的。
//
// 与 r20 的三处硬差别，写在这里，改之前先看：
//  ① 面板背景是半透明磨砂（backdrop-filter:blur(28px)）。这块窗口拿不到背后像素，
//     只能把底色压到接近不透明的竖向渐变 + 内描边/受光/阴影三条线——磨砂那一层
//     在 GLFW/ImGui 里没有等价物。这是唯一一处「看起来比稿子少一层」的地方。
//  ② 内容不是满屏滚动：总览/用量带横向来源导轨与标签条，详情/账户/工具/完成记录
//     各有固定头，脚注（今日完成 / 用量口径 / 主操作）也固定，只有中间那截滚。
//  ③ 每行点击就跳会话；ⓘ 才进详情。稿子把「跳转」和「看详情」分成两颗，这里照抄。
// ═══════════════════════════════════════════════════════════════════════════

// ── 色板：scene.dark 的变量，逐条照抄 ──────────────────────────────────────
// --glass / --spec / --shade 三条不在表里：它们已被 R31Glass 的九层配方取代。
static const ImU32 k31Fg       = IM_COL32(240, 242, 247, 255);  // --fg #F0F2F7
static const ImU32 k31Sec      = IM_COL32(192, 198, 208, 255);  // --secondary #C0C6D0
static const ImU32 k31Muted    = IM_COL32(186, 193, 205, 255);  // --muted 提亮一档（#A8B1BF→#BAC1CD）：灰字发虚一半是对比度
static const ImU32 k31Faint    = IM_COL32(176, 186, 200, 255);  // --faint 提亮（#8995A4→#B0BAC8）：小字太浅看不清（2026-11-12）
static const ImU32 k31Hover    = IM_COL32(235, 243, 255, 20);   // --hover 8%
static const ImU32 k31Sel      = IM_COL32(216, 230, 255, 27);   // --selected 10.5%
static const ImU32 k31Line     = IM_COL32(213, 229, 249, 32);   // --line 12.5%
static const ImU32 k31LineSoft = IM_COL32(213, 229, 249, 17);   // 分隔线的弱一档
static const ImU32 k31Rim      = IM_COL32(231, 241, 255, 64);   // --rim 25%
static const ImU32 k31Badge    = IM_COL32(255, 255, 255, 15);   // --badge 6%
static const ImU32 k31Sweep    = IM_COL32(255, 255, 255, 158);  // --sweep 62%
static const ImU32 k31Blue     = IM_COL32(172, 208, 255, 255);  // --blue #ACD0FF
static const ImU32 k31Red      = IM_COL32(255, 176, 155, 255);  // --red #FFB09B
static const ImU32 k31Green    = IM_COL32(141, 227, 191, 255);  // --green #8DE3BF
static const ImU32 k31Amber    = IM_COL32(255, 209, 143, 255);  // --amber #FFD18F（额度 ≥75%）
static const ImU32 k31Violet   = IM_COL32(201, 184, 255, 255);  // --violet #C9B8FF（周环底色）
// 时间窗的身份色：5 小时＝冷蓝，周＝紫。原先同一张卡里两格共用品牌色 t.hue，
// 除了标签文字没有任何视觉区别（2026-12-19 实拍：用户分辨不出哪格是周额度）。
// 周色比 --violet 更饱和一档，因为胶囊标签只有 9px、卡片标签 11px，淡紫和浅蓝分不开。
static const ImU32 k31Win5h    = IM_COL32(172, 208, 255, 255);  // 同 --blue
static const ImU32 k31WinWeek  = IM_COL32(190, 156, 255, 255);
static const ImU32 k31White    = IM_COL32(255, 255, 255, 255);

// 面板底：稿子是 rgba(28,34,43,.46) 压在一张壁纸上再磨砂。这里没有壁纸也没有模糊，
// 46% 会让桌面上的任何亮色透进来、正文对比度掉到读不动。2026-10-28 定稿压成实色，
// 上下差 17 个亮度点；上半段再由 R31Frame 那层 150pt 白纱提回来。
static const ImU32 k31PanelTop = IM_COL32(24, 31, 42, 255);
static const ImU32 k31PanelBot = IM_COL32(7, 10, 15, 255);
static ImU32 R31PanelAt(float yy, float top, float h) {
    float t = h > 1.0f ? (yy - top) / h : 0.0f;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return MixA(k31PanelTop, k31PanelBot, t);
}

static const float k31HeadH = 54.0f;      // app.css 覆盖 base 的 55：.panel-head{height:54px}
static const float k31TabsH = 34.0f;      // .content-tabs{height:34px}
static const float k31TabsGap = 11.0f;    // .content-tabs{margin:0 17px 11px}
static const float k31PaneR = 23.0f;      // .panel{border-radius:23px}

// ── 24 viewBox 图标：稿子 icon() 里那 19 条 SVG，路径数据逐字搬 ─────────────
// 与 r20 的 16 viewBox 表分开：两套的坐标系不同，混用会把 24 系的图标画小一圈。
enum I31 { I31_SEARCH, I31_BACK, I31_CLOSE, I31_LAYERS, I31_LOCK, I31_QUESTION, I31_CHECK,
           I31_RIGHT, I31_LEFT, I31_COPY, I31_TERM, I31_GRID, I31_INFO, I31_LAUNCH,
           I31_CHART, I31_CARD, I31_CLOCK, I31_DOWN, I31_UP, I31_REFRESH, I31_GEAR, I31_N };
static const RShapeSpec k31Shape[I31_N][4] = {
    /* search  */ {{1, nullptr, 10.5f, 10.5f, 6.2f, 0}, {0, "M15 15 20 20"}},
    /* back    */ {{0, "m13 5-7 7 7 7M6 12h15"}},
    /* close   */ {{0, "m6 6 12 12M6 18 18 6"}},
    /* layers  */ {{0, "m12 3 9 5-9 5-9-5 9-5ZM3 12l9 5 9-5M3 16l9 5 9-5"}},
    /* lock    */ {{2, nullptr, 5, 10, 14, 11, 3}, {0, "M8 10V7a4 4 0 0 1 8 0v3M12 14v3"}},
    /* question*/ {{0, "M8 8a4 4 0 0 1 8 0c0 3-4 2-4 5M12 17h.01"},
                   {1, nullptr, 12, 12, 10, 0}},
    /* check   */ {{0, "m8 12 3 3 5-6"}, {1, nullptr, 12, 12, 9, 0}},
    /* right   */ {{0, "m9 5 7 7-7 7"}},
    /* left    */ {{0, "m15 5-7 7 7 7"}},
    /* copy    */ {{2, nullptr, 8, 8, 12, 13, 2}, {0, "M15 8V3H3v12h5"}},
    /* term    */ {{0, "m5 6 5 6-5 6M12 18h7"}},
    /* grid    */ {{2, nullptr, 3, 3, 7, 7, 1.5f}, {2, nullptr, 14, 3, 7, 7, 1.5f},
                   {2, nullptr, 3, 14, 7, 7, 1.5f}, {2, nullptr, 14, 14, 7, 7, 1.5f}},
    /* info    */ {{1, nullptr, 12, 12, 9, 0}, {0, "M12 11v6M12 7h.01"}},
    /* launch  */ {{0, "M14 3h7v7M21 3l-11 11M10 3H4a1 1 0 0 0-1 1v16a1 1 0 0 0 1 1h16a1 1 0 0 0 1-1v-6"}},
    /* chart   */ {{0, "M4 20h17M6 16v-5M12 16V4M18 16V8"}},
    /* card    */ {{2, nullptr, 3, 5, 18, 14, 3}, {0, "M3 10h18M7 15h4"}},
    /* clock   */ {{1, nullptr, 12, 12, 9, 0}, {0, "M12 6v6l4 2"}},
    /* down    */ {{0, "M12 3v17m-6-6 6 6 6-6"}},
    /* up      */ {{0, "M12 21V4m-6 6 6-6 6 6"}},
    /* refresh */ {{0, "M20 7v5h-5M4 17v-5h5M6 7a7 7 0 0 1 12-1l2 6M4 12l2 6a7 7 0 0 0 12-1"}},
    /* gear    */ {{0, "M12.22 2h-.44a2 2 0 0 0-2 2v.18a2 2 0 0 1-1 1.73l-.43.25a2 2 0 0 1-2 0l-.15-.08a2 2 0 0 0-2.73.73l-.22.38a2 2 0 0 0 .73 2.73l.15.1a2 2 0 0 1 1 1.72v.51a2 2 0 0 1-1 1.74l-.15.09a2 2 0 0 0-.73 2.73l.22.38a2 2 0 0 0 2.73.73l.15-.08a2 2 0 0 1 2 0l.43.25a2 2 0 0 1 1 1.73V20a2 2 0 0 0 2 2h.44a2 2 0 0 0 2-2v-.18a2 2 0 0 1 1-1.73l.43-.25a2 2 0 0 1 2 0l.15.08a2 2 0 0 0 2.73-.73l.22-.39a2 2 0 0 0-.73-2.73l-.15-.08a2 2 0 0 1-1-1.74v-.5a2 2 0 0 1 1-1.74l.15-.09a2 2 0 0 0 .73-2.73l-.22-.38a2 2 0 0 0-2.73-.73l-.15.08a2 2 0 0 1-2 0l-.43-.25a2 2 0 0 1-1-1.73V4a2 2 0 0 0-2-2z"},
                   {1, nullptr, 12, 12, 3, 0}},
};
static std::vector<RIconDef> g_i31;
static void RBuildIcons31() {
    if (!g_i31.empty()) return;
    g_i31.resize(I31_N);
    for (int i = 0; i < I31_N; i++) {
        for (int k = 0; k < 4; k++) {
            const RShapeSpec& s = k31Shape[i][k];
            if (s.kind == 0 && s.d) {
                std::vector<RPoly> ps;
                RParseD(s.d, ps);
                for (auto& p : ps) g_i31[i].polys.push_back(std::move(p));
            } else if (s.kind == 1) {
                RPoly p;
                for (int n = 0; n <= 32; n++) {
                    const float a = -kRPi * 0.5f + 2 * kRPi * (float)n / 32.0f;
                    p.p.push_back(ImVec2(s.a + std::cos(a) * s.c, s.b + std::sin(a) * s.c));
                }
                p.closed = true;
                g_i31[i].polys.push_back(std::move(p));
            } else if (s.kind == 2) {
                RPoly p;
                const float x = s.a, y = s.b, w = s.c, h = s.e, r = s.f;
                const ImVec2 c[4] = {ImVec2(x + w - r, y + r), ImVec2(x + w - r, y + h - r),
                                     ImVec2(x + r, y + h - r), ImVec2(x + r, y + r)};
                const float a0[4] = {-kRPi * 0.5f, 0.0f, kRPi * 0.5f, kRPi};
                for (int k2 = 0; k2 < 4; k2++)
                    for (int n = 0; n <= 8; n++) {
                        const float a = a0[k2] + kRPi * 0.5f * (float)n / 8.0f;
                        p.p.push_back(ImVec2(c[k2].x + std::cos(a) * r, c[k2].y + std::sin(a) * r));
                    }
                p.closed = true;
                g_i31[i].polys.push_back(std::move(p));
            }
        }
    }
}
/// 24 viewBox / stroke 1.6 / 圆头。sw 是「每 24 个单位多少笔宽」，空态那枚要用 1.15。
static void I31Stroke(ImDrawList* dl, int id, float x, float y, float size, ImU32 col,
                      float sw = 1.6f) {
    if (id < 0 || id >= I31_N || size <= 0.0f) return;
    RBuildIcons31();
    const float k = size / 24.0f;
    const float th = sw * k;
    static std::vector<ImVec2> tmp;
    for (const auto& poly : g_i31[id].polys) {
        const int n = (int)poly.p.size();
        if (n < 2) continue;
        tmp.clear();
        tmp.reserve((size_t)n);
        for (const auto& q : poly.p) tmp.push_back(ImVec2(x + q.x * k, y + q.y * k));
        dl->AddPolyline(tmp.data(), n, col, poly.closed ? ImDrawFlags_Closed : 0, th);
        if (!poly.closed) {
            dl->AddCircleFilled(tmp.front(), th * 0.5f, col, 8);
            dl->AddCircleFilled(tmp.back(), th * 0.5f, col, 8);
        }
    }
}
static void I31(ImDrawList* dl, int id, float x, float y, float size, ImU32 col) {
    I31Stroke(dl, id, x, y, size, col);
}

// ── 数字：稿子的 Intl.NumberFormat 与 compact ───────────────────────────────
static std::string R31Group(long long n) {
    std::string s = std::to_string(n < 0 ? -n : n);
    for (int i = (int)s.size() - 3; i > 0; i -= 3) s.insert((size_t)i, ",");
    return n < 0 ? "-" + s : s;
}
/// 最多两位小数、去掉尾零，整数千分位。额度百分比、Credits 余额、tokens 都走这一条。
static std::string R31Num(double v) {
    const bool neg = v < 0;
    double a = std::fabs(v);
    long long ip = (long long)std::floor(a + 1e-9);
    int fr = (int)std::lround((a - (double)ip) * 100.0);
    if (fr >= 100) { ip++; fr = 0; }
    std::string s = R31Group(ip);
    if (fr > 0) {
        s += '.';
        s += (char)('0' + fr / 10);
        if (fr % 10) s += (char)('0' + fr % 10);
    }
    return neg ? "-" + s : s;
}
/// 稿子 compact()：≥1M 用 M、≥1K 用 K，其余原样（带千分位）。
/// 当前渲染语言（drawPanel 进入时回填）：R31Compact 的「亿」档按它选写法。
/// zh/ja/ko 有 1e8 专用单位（亿/億/억），欧美语没有——保持 100M 计法，不硬造「0.1B」。
static int g_fmt_loc = 0;
static std::string R31Compact(double v) {
    if (v >= 100000000.0 && (g_fmt_loc == 0 || g_fmt_loc == 4 || g_fmt_loc == 5))
        return R31Num(v / 100000000.0) + (g_fmt_loc == 0 ? "亿" : g_fmt_loc == 4 ? "億" : "억");
    if (v >= 1000000.0) return R31Num(v / 1000000.0) + "M";
    if (v >= 1000.0) return R31Num(v / 1000.0) + "K";
    return R31Num(v);
}

// ── 文本：折行 / 尾部贴合 / 「%d」分段上色 ──────────────────────────────────
static std::vector<std::string> R31Cps(const std::string& s) {
    std::vector<std::string> v;
    const unsigned char* p = (const unsigned char*)s.c_str();
    while (*p) {
        const size_t l = (*p >= 0xF0) ? 4 : (*p >= 0xE0) ? 3 : (*p >= 0xC0) ? 2 : 1;
        v.emplace_back((const char*)p, l);
        p += l;
    }
    return v;
}
static std::string R31Lower(std::string s) {
    for (auto& c : s) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    return s;
}
/// 按宽度贪心折行；\n 是硬换行。超过 maxLines 时把最后一行裁成省略号。
static std::vector<std::string> R31Wrap(const std::string& text, float maxw, int loc, int tier,
                                        int maxLines) {
    std::vector<std::string> out;
    if (maxw <= 4.0f || text.empty()) return out;
    const auto cps = R31Cps(text);
    std::string line;
    bool pendingBreak = false;
    auto flush = [&]() {
        while (!line.empty() && line.back() == ' ') line.pop_back();
        out.push_back(line);
        line.clear();
    };
    for (const auto& c : cps) {
        if (c == "\n") { flush(); pendingBreak = true; continue; }
        if (pendingBreak && c == " ") continue;
        pendingBreak = false;
        if (line.empty() && c == " ") continue;
        if (!line.empty() && TextWidth(line + c, loc, tier) > maxw) {
            // 拉丁文退到最后一个空格断行，不把词拆成两半（overflow-wrap 的浏览器行为）；
            // CJK 行里没有空格，或断点处只剩一个词，才按字符硬断。
            const size_t sp = (c == " ") ? std::string::npos : line.rfind(' ');
            if (sp != std::string::npos && sp > 0) {
                const std::string rest = line.substr(sp + 1);
                line.erase(sp);
                flush();
                line = rest;
            } else {
                flush();
                if (c == " ") continue;
            }
        }
        line += c;
    }
    if (!line.empty() || out.empty()) flush();
    if (maxLines > 0 && (int)out.size() > maxLines) {
        out.resize((size_t)maxLines);
        out.back() = ClipToWidth(out.back(), maxw, loc, tier);
    }
    return out;
}
/// 输入框里的字太长时保尾部（光标永远在最右，用户看的是刚打的字）。
static std::string R31TailFit(const std::string& s, float maxw, int loc, int tier) {
    if (TextWidth(s, loc, tier) <= maxw) return s;
    const auto cps = R31Cps(s);
    std::string out;
    for (int i = (int)cps.size() - 1; i >= 0; i--) {
        const std::string cand = cps[(size_t)i] + out;
        if (TextWidth(cand, loc, tier) > maxw) break;
        out = cand;
    }
    return out;
}
static float R31DrawWrap(ImDrawList* dl, const std::string& s, float x, float y, float maxw,
                         int loc, int tier, float lineH, ImU32 col, int maxLines = 0) {
    const auto lines = R31Wrap(s, maxw, loc, tier, maxLines);
    float cy = y;
    for (const auto& ln : lines) {
        DrawTextRun(dl, x, TextTop(cy, lineH, tier, loc), ln, loc, col, tier);
        cy += lineH;
    }
    return cy;
}
/// 一条带 %d 的文案：数字单独换色/换字重，前后缀走原色。返回总宽。
static float R31FmtN(ImDrawList* dl, float x, float y, const char* fmt, long n, int loc,
                     int tier, ImU32 col, ImU32 numCol, int numTier) {
    const std::string f = fmt;
    const size_t p = f.find("%d");
    if (p == std::string::npos) {
        DrawTextRun(dl, x, y, f, loc, col, tier);
        return TextWidth(f, loc, tier);
    }
    const std::string pre = f.substr(0, p), post = f.substr(p + 2);
    const std::string num = R31Num((double)n);
    float cx = x;
    if (!pre.empty()) cx = DrawTextRun(dl, cx, y, pre, loc, col, tier);
    cx = DrawTextRun(dl, cx, y, num, loc, numCol, numTier);
    if (!post.empty()) cx = DrawTextRun(dl, cx, y, post, loc, col, tier);
    return cx - x;
}

// ── 材质：一块玻璃卡 ────────────────────────────────────────────────────────
// 一块「液态玻璃」在 ImDrawList 里拆成九层，每层都是一个可数的量：
//   ① 底纱 veil     —— 把面板色提亮多少。玻璃主体要尽量透，靠边而不是靠底
//   ② 顶沿受光 spec —— 光从上沿打进来，往下两三成高度衰减
//   ③ 光边 rim      —— 描边一律是光：上沿最亮、两侧次之、下沿最弱（下沿也接光，只是弱）
//   ④ 内阴影 shade  —— 下沿内侧压暗，卡才有厚度。放在光边里侧，不做成暗描边
//   ⑤ 上角镜边 arc  —— 圆角处那一小段更亮，读成透镜边缘
//   ⑥ 外投影 shadow —— 让卡离面板浮起来。面板压成实色后，层级主要靠这层
//   ⑦ 边缘折射带    —— 左右内侧 2~3px 的弱光带，模拟看穿玻璃边缘时被压缩的背景
//   ⑧ 面板光场 field—— 面板内建一盏很弱的聚光，玻璃才有东西可反（仍在面板内部）
//   ⑨ 左上镜面池    —— 窄高光在卡面左上聚成一小滩；液态玻璃读起来「有液体」就靠它
// 拿不到的是真折射：那要采样窗口背后的像素。这里做的是同一套光学线索，不是
// backdrop-filter 的等价物——这一条在 README 里明写。
//
// 两条来自实拍的修正：
//  · 全环「上亮下暗」在第一版被量成 38→62→17 的亮暗夹线，读起来是塑料倒角。
//    改成描边全亮、暗只在内侧，才像玻璃。
//  · 主体均匀提亮会变成一块雾面板：glass 的辨识度在边上，所以清玻把 veil 压到 2%、
//    把 rim/arc/镜面池抬上去（2026-10-28 拍板：所有 UI 组件统一清玻）。
struct RGlass31 {
    float veil;      // ① 底纱（0..1，叠向冷白）
    float tintB;     // 冷色分量：0 中性白，1 偏蓝
    float spec;      // ② 顶沿受光峰值（0..255）
    float specF;     // ② 受光带高（占 h 的比例）
    float rim;       // ③ 上沿光边（0..255）
    float rimS;      // ③ 两侧 = rim × rimS
    float rimB;      // ③ 下沿 = rim × rimB
    float shade;     // ④ 下沿内阴影（0..255）
    float shadowA;   // ⑥ 外投影浓度（0..1）
    float shadowB;   // ⑥ 外投影 blur（pt）
    float shadowDy;  // ⑥ 外投影下移（pt）
    float lens;      // ⑦ 边缘折射带（0..255）
    float gloss;     // ⑨ 左上镜面池（0..255）
    float specR;     // ② 受光带右端 = spec × specR（<1 就是左亮右暗的方向光）
    float lift;      // 额外提亮/压暗（-1..1），烟熏玻璃用负值
    float field;     // ⑧ 面板光场强度（0 关）
};
static const RGlass31 kG31Clear = [] {
    RGlass31 g{};
    g.veil = 0.020f; g.tintB = 0.40f;
    g.spec = 46.0f;  g.specF = 0.09f; g.specR = 0.55f;
    g.rim = 190.0f;  g.rimS = 0.55f;  g.rimB = 0.32f;
    g.shade = 8.0f;
    g.shadowA = 0.22f; g.shadowB = 16.0f; g.shadowDy = 2.0f + 16.0f * 0.22f;
    g.lens = 12.0f;  g.gloss = 10.0f;
    g.lift = 0.00f;  g.field = 0.30f;
    return g;
}();

// 面板几何与当前配色：R31Frame 每帧回填，玻璃按卡中心采样「我背后是什么颜色」。
static float g31PX0 = 0.0f, g31PY0 = 0.0f, g31PW = 416.0f, g31PH = 850.0f;
static ImU32 g31PTop = k31PanelTop, g31PBot = k31PanelBot;
static ImU32 R31PanelNow(float yy) {
    float t = g31PH > 1.0f ? (yy - g31PY0) / g31PH : 0.0f;
    if (t < 0.0f) t = 0.0f; if (t > 1.0f) t = 1.0f;
    return MixA(g31PTop, g31PBot, t);
}
// ⑧ 面板光场：左上偏中一盏很弱的椭圆聚光，归一到 0..1。画与采样用同一条式子。
static const float kFieldCX = 0.30f, kFieldCY = 0.16f;
static const float kFieldSX = 0.24f, kFieldSY = 0.18f;
static float R31FieldAt(float px, float py) {
    const float cx = g31PX0 + g31PW * kFieldCX, cy = g31PY0 + g31PH * kFieldCY;
    const float sx = g31PW * kFieldSX, sy = g31PH * kFieldSY;
    const float dx = (px - cx) / sx, dy = (py - cy) / sy;
    const float d2 = dx * dx + dy * dy;
    return d2 > 9.0f ? 0.0f : std::exp(-0.5f * d2);
}
static ImU32 R31Brighten(ImU32 c, float t) {
    if (t >= 0.0f) return MixA(c, IM_COL32(255, 255, 255, 255), t);
    return MixA(c, IM_COL32(0, 0, 0, 255), -t);
}
static float R31InsetAt(float yy, float top, float h, float r) {
    float rr = r > h * 0.5f ? h * 0.5f : r;
    float d = (yy < top + h * 0.5f) ? (top + rr - yy) : (yy - (top + h - rr));
    if (d <= 0.0f || rr <= 0.0f) return 0.0f;
    if (d >= rr) return rr;
    return rr - std::sqrt(rr * rr - d * d);
}
// 一条贴着圆角内侧的渐隐色带：top=true 从上沿往下衰减，false 从下沿往上。
static void R31Band(ImDrawList* dl, float x, float y, float w, float h, float r,
                    float bandH, ImU32 col, bool top, float power) {
    if (bandH <= 0.5f || ((col >> 24) & 0xFF) == 0) return;
    const int N = 10;
    const int a0 = (int)(col >> 24);
    for (int i = 0; i < N; i++) {
        const float t0 = (float)i / N, t1 = (float)(i + 1) / N;
        const float y0 = top ? y + bandH * t0 : y + h - bandH * t1;
        const float y1 = top ? y + bandH * t1 : y + h - bandH * t0;
        const float ins = std::max(R31InsetAt(y0, y, h, r), R31InsetAt(y1, y, h, r));
        const float f = std::pow(1.0f - 0.5f * (t0 + t1), power);
        const int a = (int)(a0 * f + 0.5f);
        if (a <= 0) continue;
        dl->AddRectFilled(ImVec2(x + ins, y0), ImVec2(x + w - ins, y1),
                          (col & 0x00FFFFFFu) | ((ImU32)a << 24));
    }
}
// 一枚软椭圆光斑：从外到内叠实心椭圆，每层补齐还差的覆盖率，得到平滑的高斯衰减。
static void R31Blob(ImDrawList* dl, ImVec2 c, float rx, float ry, ImU32 col, int N = 18) {
    const float A = (float)(col >> 24) / 255.0f;
    if (A <= 0.002f) return;
    float done = 0.0f;
    for (int i = 0; i < N; i++) {
        const float t = 1.0f - (float)i / N;
        const float a = A * std::exp(-0.5f * std::pow(t * 1.9f, 2.0f));
        if (a <= done) continue;
        const int al = (int)(255.0f * (a - done) / (1.0f - done) + 0.5f);
        if (al <= 0) continue;
        dl->AddEllipseFilled(c, ImVec2(rx * t, ry * t),
                             (col & 0x00FFFFFFu) | ((ImU32)al << 24), 0.0f, 48);
        done += (1.0f - done) * ((float)al / 255.0f);
    }
}
// 圆角光边一笔画完：直边与圆弧共用同一条中心线，alpha 沿轮廓连续插值
// （上沿最亮 → 两侧 → 下沿）。旧版是四条 AddLine + 四个 PathStroke 圆弧，
// 上沿 alpha 190、两侧 104、下沿 61、圆弧 110，每过一个切点亮度就跳一档，
// 2x 上看得见「两截拼起来」的接缝（2026-10-28 实拍角部放大 8 倍）。
// 顶点四层：内 fringe（alpha 0）/ 内沿 / 外沿 / 外 fringe（alpha 0），
// 两侧各扩半个 fringe，圆弧段数随半径走，弦高 < 0.02pt。
static void R31StrokeRound(ImDrawList* dl, float x, float y, float w, float h, float r,
                           int aTop, int aSide, int aBot, float th) {
    if (w <= 1.0f || h <= 1.0f) return;
    float rr = r;
    if (rr < 0.5f) {   // 直角框不参与插值：那种尺寸的框是发丝线，没有角可拼
        dl->AddRect(ImVec2(x, y), ImVec2(x + w, y + h), IM_COL32(255, 255, 255, aTop), 0.0f, 0, th);
        return;
    }
    if (rr > h * 0.5f) rr = h * 0.5f;
    if (rr > w * 0.5f) rr = w * 0.5f;
    const float kPi = 3.14159265358979f;
    struct Node { float x, y, a; };
    std::vector<Node> path;
    auto push = [&](float px, float py, float pa) { path.push_back(Node{px, py, pa}); };
    auto arc = [&](float cx, float cy, float a0, float a1, float aA, float aB) {
        int seg = (int)(rr * 1.2f) + 4;
        if (seg < 6) seg = 6;
        if (seg > 24) seg = 24;
        for (int i = 0; i <= seg; i++) {
            const float t = (float)i / (float)seg;
            const float a = a0 + (a1 - a0) * t;
            push(cx + std::cos(a) * rr, cy + std::sin(a) * rr, aA + (aB - aA) * t);
        }
    };
    const float fT = (float)aTop, fS = (float)aSide, fB = (float)aBot;
    push(x + rr, y, fT);
    push(x + w - rr, y, fT);
    arc(x + w - rr, y + rr, -kPi * 0.5f, 0.0f, fT, fS);
    push(x + w, y + h - rr, fS);
    arc(x + w - rr, y + h - rr, 0.0f, kPi * 0.5f, fS, fB);
    push(x + rr, y + h, fB);
    arc(x + rr, y + h - rr, kPi * 0.5f, kPi, fB, fS);
    push(x, y + rr, fS);
    arc(x + rr, y + rr, kPi, kPi * 1.5f, fS, fT);
    path.pop_back();                    // 尾点与首点重合，去掉
    const int n = (int)path.size();
    if (n < 4) return;

    const float aa = dl->_FringeScale * 0.5f;
    const float half = th * 0.5f;
    dl->PrimReserve(n * 18, n * 4);
    const unsigned int base = dl->_VtxCurrentIdx;
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    for (int i = 0; i < n; i++) {
        const Node& p0 = path[(size_t)((i + n - 1) % n)];
        const Node& p1 = path[(size_t)i];
        const Node& p2 = path[(size_t)((i + 1) % n)];
        float nx = 0.0f, ny = 0.0f;
        for (int k = 0; k < 2; k++) {
            const Node& a = k == 0 ? p0 : p1;
            const Node& b = k == 0 ? p1 : p2;
            const float ex = b.y - a.y, ey = -(b.x - a.x);
            const float d2 = ex * ex + ey * ey;
            if (d2 > 1e-6f) {
                const float inv = 1.0f / std::sqrt(d2);
                nx += ex * inv;
                ny += ey * inv;
            }
        }
        const float d2 = nx * nx + ny * ny;
        const float inv = d2 > 1e-6f ? 1.0f / std::sqrt(d2) : 0.0f;
        nx *= inv;
        ny *= inv;
        const int al = (int)(p1.a + 0.5f);
        const ImU32 ci = IM_COL32(255, 255, 255, al);
        const ImU32 c0 = ci & 0x00FFFFFFu;
        const float inA = half + aa, ouA = half;
        dl->PrimWriteVtx(ImVec2(p1.x + nx * inA, p1.y + ny * inA), uv, c0);
        dl->PrimWriteVtx(ImVec2(p1.x + nx * ouA, p1.y + ny * ouA), uv, ci);
        dl->PrimWriteVtx(ImVec2(p1.x - nx * ouA, p1.y - ny * ouA), uv, ci);
        dl->PrimWriteVtx(ImVec2(p1.x - nx * inA, p1.y - ny * inA), uv, c0);
    }
    for (int i = 0; i < n; i++) {
        const int j = (i + 1) % n;
        const unsigned int a0 = base + (unsigned int)(i * 4);
        const unsigned int b0 = base + (unsigned int)(j * 4);
        for (int s = 0; s < 3; s++) {   // 三条带：外 AA / 实心 / 内 AA
            dl->PrimWriteIdx((ImDrawIdx)(a0 + s));
            dl->PrimWriteIdx((ImDrawIdx)(a0 + s + 1));
            dl->PrimWriteIdx((ImDrawIdx)(b0 + s));
            dl->PrimWriteIdx((ImDrawIdx)(b0 + s));
            dl->PrimWriteIdx((ImDrawIdx)(a0 + s + 1));
            dl->PrimWriteIdx((ImDrawIdx)(b0 + s + 1));
        }
    }
}
static void R31Glass(ImDrawList* dl, float x, float y, float w, float h, float r,
                     float hover = 0.0f, ImU32 border = 0) {
    const RGlass31& g = kG31Clear;
    // 尺寸分档：26pt 以下（小胶囊）只留底纱+光边。
    const bool tiny = h < 26.0f;

    ImU32 pc = R31PanelNow(y + h * 0.5f);
    if (g.field > 0.0f) pc = R31Brighten(pc, g.field * 0.16f * R31FieldAt(x + w * 0.5f, y + h * 0.5f));
    if (g.lift != 0.0f) pc = R31Brighten(pc, g.lift);

    // ⑥ 外投影先画，随后被不透明底纱盖住内部——所以底纱必须算成不透明色。
    if (g.shadowA > 0.001f && !tiny) {
        const float sy = y + g.shadowDy;
        GlowRect(dl, ImVec2(x + 1.0f, sy), ImVec2(x + w - 1.0f, sy + h), r, g.shadowB, 0.0f,
                 IM_COL32(0, 0, 0, (int)(g.shadowA * 255.0f + 0.5f)));
    }

    const ImU32 tintCol = IM_COL32((int)(248.0f - 12.0f * g.tintB), (int)(251.0f - 5.0f * g.tintB),
                                   255, 255);
    float va = g.veil + hover * 0.045f;
    if (va > 0.55f) va = 0.55f;
    // 上亮下暗的竖向渐变：玻璃整体是弯的，不是一个平色块
    GradRound(dl, x, y, w, h, r, MixA(pc, tintCol, va), MixA(pc, tintCol, va * 0.45f), 0);

    // ⑨ 左上镜面池（先于受光带画，受光带压在它上沿）。必须裁到卡形里，否则溢出到面板上。
    if (!tiny && g.gloss > 0.5f) {
        dl->PushClipRect(ImVec2(x + 1.0f, y + 1.0f), ImVec2(x + w - 1.0f, y + h - 1.0f), true);
        R31Blob(dl, ImVec2(x + w * 0.18f, y + h * 0.14f), w * 0.20f, h * 0.20f,
                IM_COL32(255, 255, 255, (int)(g.gloss + 0.5f)));
        dl->PopClipRect();
    }
    // ② 顶沿受光：上沿最亮、指数衰减；左亮右暗＝光从左上方打过来。
    // 分 8 条画而不是一整块四角渐变：四角渐变的竖向是线性的，在带底会留一道看得见的台阶。
    if (!tiny && g.spec > 0.5f) {
        const float spH = std::min(h * g.specF, 20.0f);
        const float ins = std::min(r * 0.72f, w * 0.15f);
        const int N = 8;
        if (w > ins * 2.0f + 2.0f && spH > 1.0f) {
            for (int i = 0; i < N; i++) {
                const float t0 = (float)i / N, t1 = (float)(i + 1) / N;
                const float f0 = std::pow(1.0f - t0, 2.6f), f1 = std::pow(1.0f - t1, 2.6f);
                const int al0 = (int)(g.spec * f0 + 0.5f), ar0 = (int)(g.spec * g.specR * f0 + 0.5f);
                const int al1 = (int)(g.spec * f1 + 0.5f), ar1 = (int)(g.spec * g.specR * f1 + 0.5f);
                if (al0 <= 0 && ar0 <= 0) break;
                dl->AddRectFilledMultiColor(
                    ImVec2(x + ins, y + 1.0f + spH * t0), ImVec2(x + w - ins, y + 1.0f + spH * t1),
                    IM_COL32(255, 255, 255, al0), IM_COL32(255, 255, 255, ar0),
                    IM_COL32(255, 255, 255, ar1), IM_COL32(255, 255, 255, al1));
            }
        }
    }
    // ⑦ 边缘折射带：左右内侧的弱光（不做暗侧，暗只留给内侧阴影）
    if (!tiny && g.lens > 0.5f && h > r * 2.0f) {
        const float lw = std::min(2.5f, w * 0.018f);
        dl->AddRectFilled(ImVec2(x + 1.0f, y + r), ImVec2(x + 1.0f + lw, y + h - r),
                          IM_COL32(255, 255, 255, (int)(g.lens * 0.30f)), 1.0f);
        dl->AddRectFilled(ImVec2(x + w - 1.0f - lw, y + r), ImVec2(x + w - 1.0f, y + h - r),
                          IM_COL32(255, 255, 255, (int)(g.lens * 0.22f)), 1.0f);
    }
    // ④ 下沿内阴影（厚度）：画在光边里侧
    if (!tiny && g.shade > 0.5f)
        R31Band(dl, x, y, w, h, r, std::min(h * 0.12f, 9.0f),
                IM_COL32(0, 0, 0, (int)(g.shade + 0.5f)), false, 2.2f);

    // ③ 光边（一笔画完整圈：上沿最亮 → 两侧 → 下沿，过角时 alpha 连续过渡）
    if (border) {
        dl->AddRect(ImVec2(x + 0.5f, y + 0.5f), ImVec2(x + w - 0.5f, y + h - 0.5f),
                    border, r, 0, 1.0f);
    } else {
        const int aT = (int)(g.rim + 0.5f), aS = (int)(g.rim * g.rimS + 0.5f);
        const int aB = (int)(g.rim * g.rimB + 0.5f);
        R31StrokeRound(dl, x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f,
                       r > 0.5f ? r - 0.5f : 0.0f, aT, aS, aB, 1.1f);
    }
}
static void R31Frame(ImDrawList* dl, float x, float y, float w, float h, double tn = 0.0) {
    g31PX0 = x; g31PY0 = y; g31PW = w; g31PH = h; g31PTop = k31PanelTop; g31PBot = k31PanelBot;
    GradRound(dl, x, y, w, h, k31PaneR, k31PanelTop, k31PanelBot, 0);
    // 上沿 150pt 的一层白纱：面板上半段比下半段透一点，不是一块死色。
    // 必须跟着面板圆角走：方矩形会在弧外的透明区留下一撮白（4% 也看得见方肩）。
    GradRound(dl, x + 1.0f, y + 1.0f, w - 2.0f, 149.0f, k31PaneR,
              IM_COL32(255, 255, 255, 10), IM_COL32(255, 255, 255, 0), 0);
    // ⑧ 面板光场：玻璃在这块底上才「有东西可反」。画在面板内部，桌面再怎么变都不影响。
    {
        const float fs = kG31Clear.field;
        if (fs > 0.001f) {
            const ImVec2 c(x + w * kFieldCX, y + h * kFieldCY);
            const float rx = w * kFieldSX * 3.0f, ry = h * kFieldSY * 3.0f;   // 3σ 外径，与 R31FieldAt 同一条式子
            const float A = 0.16f * fs;
            dl->PushClipRect(ImVec2(x + 1.0f, y + 1.0f), ImVec2(x + w - 1.0f, y + h - 1.0f), true);
            float done = 0.0f;
            for (int i = 0; i < 40; i++) {
                const float t = 1.0f - (float)i / 40.0f;               // 1 → 0.025
                const float a = A * std::exp(-0.5f * std::pow(t * 3.0f, 2.0f));
                if (a <= done) continue;
                const int al = (int)(255.0f * (a - done) / (1.0f - done) + 0.5f);
                if (al <= 0) continue;
                dl->AddEllipseFilled(c, ImVec2(rx * t, ry * t),
                                     IM_COL32(236, 244, 255, al), 0.0f, 64);
                done += (1.0f - done) * ((float)al / 255.0f);
            }
            dl->PopClipRect();
        }
    }
    // ::after 的 inset 0 0 0 .5px var(--rim)
    dl->AddRect(ImVec2(x + 0.5f, y + 0.5f), ImVec2(x + w - 0.5f, y + h - 0.5f),
                k31Rim, k31PaneR, 0, 1.0f);
    dl->AddLine(ImVec2(x + 18.0f, y + 1.4f), ImVec2(x + w - 18.0f, y + 1.4f),
                IM_COL32(255, 255, 255, 54), 1.0f);
    dl->AddLine(ImVec2(x + 18.0f, y + h - 1.4f), ImVec2(x + w - 18.0f, y + h - 1.4f),
                IM_COL32(0, 0, 0, 96), 1.0f);
    // ── 液体玻璃质感（系统 backdrop-blur 拿不到，这是可做的近似）──
    // ① 顶部 18pt 镜面反光：受光渐弱，像一块玻璃上沿
    // 端点收成圆角：这条带从 x+8 起画，而 y=1 处面板弧已经内缩了 16pt，
    // 直角会在透明底上露出 10% 的白角（r=8.5 的弧落在面板弧内侧 0.5pt）。
    GradRound(dl, x + 8.0f, y + 1.0f, w - 16.0f, 18.0f, 8.5f,
              IM_COL32(255, 255, 255, 26), IM_COL32(255, 255, 255, 0), 0);
    // （流光版撤于 2026-10-28 用户拍板：不要流动光晕，只留静态镜面。）
    (void)tn;
}

// ── 工具身份 ────────────────────────────────────────────────────────────────
static const Tool* R31ToolOf(const std::string& id) {
    for (const auto& t : g_pd.tools) if (t.id == id) return &t;
    return nullptr;
}
/// 稿子的 providers 表：面板上念的是产品名，不是采集器文件名。
static std::string R31Agent(const std::string& id, int loc) {
    if (id == "claude") return "Claude Code";
    if (id == "qoder") return "Qoder";
    if (id == "codex") return "Codex";
    if (id == "zcode") return "ZCode";
    if (id == "workbuddy") return "WorkBuddy";
    if (id == "opencode") return "OpenCode";
    if (id == "gemini") return "Gemini";
    if (id == "antigravity") return "Antigravity";
    if (id == "pi") return "Pi";
    if (id == "qwenworkcn") return loc == 0 ? "千问办公" : "QwenWork";
    if (const Tool* t = R31ToolOf(id)) return t->name;
    (void)loc;
    return id;
}
static std::string R31Short(const std::string& id) {
    if (id == "claude") return "Claude";
    if (id == "qoder") return "Qoder";
    if (id == "codex") return "Codex";
    if (id == "zcode") return "ZCode";
    if (id == "workbuddy") return "WorkBuddy";
    if (id == "opencode") return "OpenCode";
    if (id == "gemini") return "Gemini";
    if (id == "antigravity") return "Antigravity";
    if (const Tool* t = R31ToolOf(id)) return t->initial.empty() ? t->name : t->name;
    return id;
}
/// 会话形态（行上那颗小签）的唯一出处。两种形态是来源自己决定的，不按名字猜：
/// ZCode／WorkBuddy 的会话只存在 IDE 侧；Qoder 的桌面 App 与 CLI 共用同一个日志目录，
/// 只能逐条看它有没有被 App 自己的会话库索引到 —— 没索引到不代表它就是 CLI，
/// 那时返回空串，界面那一格不画（2026-10-30 用户：「我们在用的 qoder 其实是 IDE，
/// 但展示的是 CLI，我并没有用 cli」；原来的写法是所有非 zcode/workbuddy 一律 CLI）。
static std::string ClientTagOf(const std::string& id, bool app_indexed) {
    if (id == "gemini") return "App";
    if (id == "zcode" || id == "workbuddy" || id == "qwenworkcn" || id == "antigravity") return "IDE";
    if (id == "qoder") return app_indexed ? "IDE" : std::string();
    return "CLI";
}
static std::string R31Client(const std::string& id) {
    if (const Tool* t = R31ToolOf(id)) return t->client;
    return ClientTagOf(id, false);
}
/// 品牌标：有官方像素的各家贴图；Codex 没有独立 logo，稿子给的就是通用终端块。
/// 名单要和 RAgentTile 里的贴图分支一一对上——漏一家就会掉回「圆角块＋首字母」，
/// dsh 就漏过一轮（2026-11-18 用户看到列表里是个 D）。
static void Brand31(ImDrawList* dl, float x, float y, float s, const std::string& id, int loc) {
    const bool textured = (id == "qoder" || id == "claude" || id == "zcode" ||
                           id == "workbuddy" || id == "opencode" ||
                           id == "qwenworkcn" || id == "pi" || id == "codex" ||
                           id == "dsh" || id == "gemini" || id == "antigravity");
    if (textured) {
        const Tool* t = R31ToolOf(id);
        const ImU32 hue = t ? t->hue : IM_COL32(160, 170, 185, 255);
        const std::string ini = t ? t->initial : std::string("?");
        RAgentTile(dl, x, y, s, s * 0.235f, hue, ini, loc, id);
        return;
    }
    if (id == "codex" || id.empty()) {
        dl->AddRectFilled(ImVec2(x, y), ImVec2(x + s, y + s), k31Sel, s * 0.235f);
        dl->AddRect(ImVec2(x + 0.5f, y + 0.5f), ImVec2(x + s - 0.5f, y + s - 0.5f),
                    k31Line, s * 0.235f, 0, 1.0f);
        const float is = s * 0.68f;
        I31Stroke(dl, I31_TERM, x + (s - is) * 0.5f, y + (s - is) * 0.5f, is, k31Fg, 1.75f);
        return;
    }
    const Tool* t = R31ToolOf(id);
    const ImU32 hue = t ? t->hue : IM_COL32(160, 175, 195, 255);
    const std::string ini = t ? t->initial : std::string("?");
    RAgentTile(dl, x, y, s, s * 0.235f, hue, ini, loc, "");
}
/// `.client-tag`（详情身份那颗）：mono 10/500（实测框高 13，不是声明推的 16）。
/// client 为空＝这一条没有形态正证，整格不画且返回 0，让左边那一截自己收拢。
static float R31ClientTag(ImDrawList* dl, float x, float cy, const std::string& client, int loc) {
    const std::string s = client;
    if (s.empty()) return 0.0f;
    const float tw = TextWidth(s, loc, T_M10B);
    const float w = tw + 6.0f + 2.0f, h = 13.0f;
    dl->AddRect(ImVec2(x + 0.5f, cy - h * 0.5f + 0.5f), ImVec2(x + w - 0.5f, cy + h * 0.5f - 0.5f),
                k31Line, 3.0f, 0, 1.0f);
    DrawTextRun(dl, x + 4.0f, TextTop(cy - h * 0.5f, h, T_M10B, loc), s, loc, k31Muted, T_M10B, 0.3f);
    return w;
}
/// `.agent-name`：12/600 / -.1px。
static float R31AgentName(ImDrawList* dl, float x, float cy, const std::string& id, int loc) {
    return DrawTextRun(dl, x, TextMid(cy, T_S12B, loc), R31Agent(id, loc), loc, k31Fg, T_S12B, -0.1f);
}

// ── 状态 ────────────────────────────────────────────────────────────────────
/// 一行的状态档：0 提问 / 1 授权 / 2 运行 / 3 排队 / 4 失败 / 5 完成。
/// 颜色不新造：稿子的 .ask/.permission 就是 --blue/--red，运行是 --green，
/// 完成与排队走 --muted。图标同稿：question/lock/refresh/clock/close/check。
static int R31KindOf(const UIRow& r) {
    if (GroupOf(r.state) == G_RUN) return 2;
    if (GroupOf(r.state) == G_QUEUE) return 3;
    if (GroupOf(r.state) == G_FAIL) return 4;
    if (GroupOf(r.state) == G_DONE) return 5;
    return RowAsksQuestion(r) ? 0 : 1;
}
static ImU32 R31KindColor(int k) {
    switch (k) {
        case 0: return k31Blue;
        case 1: return k31Red;
        case 2: return k31Green;
        case 4: return k31Red;
        default: return k31Muted;
    }
}
static const char* R31KindWord(int k) {
    switch (k) {
        case 0: return "r_ask_short";
        case 1: return "r_perm_short";
        case 2: return "r_running";
        case 3: return "r_queue_short";
        case 4: return "r_fail_short";
        default: return "r_done_today";
    }
}
static int R31KindIcon(int k) {
    switch (k) {
        case 0: return I31_QUESTION;
        case 1: return I31_LOCK;
        case 2: return I31_REFRESH;
        case 3: return I31_CLOCK;
        case 4: return I31_CLOSE;
        default: return I31_CHECK;
    }
}
/// `.status`：icon 11 + 4 + 11/500，右对齐时由调用方给 x1。
/// 完成但没看过的行在这一格写「待查看」而不是「今日完成」：它在待处理清单里，
/// 用完成的字眼会被读成「已经处理完了，为什么还列在这儿」。
static bool R31UnseenDone(const UIRow& r) {
    return GroupOf(r.state) == G_DONE && r.unseen;
}
/// 只有「90 秒没动静」这一路证据的反推行：照样留在待处理清单里（点得开、详情看得全），
/// 但这一格写「疑似」并走灰——它不许冒充一条「现在就要你动手」（11-02 拍板）。
static bool R31Suspect(const UIRow& r) { return GroupOf(r.state) == G_AWAIT && r.inferred; }
static const char* R31StatusKey(const UIRow& r) {
    if (R31UnseenDone(r)) return "r_unseen_done";
    return R31Suspect(r) ? "r_suspect_short" : R31KindWord(R31KindOf(r));
}
static ImU32 R31StatusColor(const UIRow& r, int k) {
    if (R31UnseenDone(r)) return k31Blue;
    return R31Suspect(r) ? k31Muted : R31KindColor(k);
}
static float R31StatusW(const UIRow& r, int loc) {
    return 11.0f + 4.0f + TextWidth(T(R31StatusKey(r), loc), loc, T_S11B);
}
static void R31StatusRight(ImDrawList* dl, float x1, float cy, const UIRow& r, int loc) {
    const int k = R31KindOf(r);
    const std::string w = T(R31StatusKey(r), loc);
    const float tw = TextWidth(w, loc, T_S11B);
    const ImU32 col = R31StatusColor(r, k);
    I31(dl, R31KindIcon(k), x1 - tw - 4.0f - 11.0f, cy - 5.5f, 11.0f, col);
    DrawTextRun(dl, x1 - tw, TextMid(cy, T_S11B, loc), w, loc, col, T_S11B);
}

/// N1 循环证据 chip「循环 ×N」：右对齐画在 xr，返回占宽；没有证据返回 0，一格不画。
/// 与「疑似」相对：疑似是推断（灰、不催人），循环是日志尾部 ≥3 条相同原文的事实
/// （红、醒目），但同样不响——进告警档得先过 alert_probe，这里只摆证据。
static float R31LoopChip(ImDrawList* dl, float xr, float cy, const UIRow& r, int loc) {
    if (r.loop_count < 3) return 0.0f;
    const std::string lab = RFmt(T("r_loop", loc), r.loop_count);
    const float tw = TextWidth(lab, loc, T_S9B);
    const float x0 = xr - tw - 14.0f;
    dl->AddRectFilled(ImVec2(x0, cy - 9.0f), ImVec2(xr, cy + 9.0f), IM_COL32(255, 176, 155, 30), 5.0f);
    dl->AddRect(ImVec2(x0 + 0.5f, cy - 8.5f), ImVec2(xr - 0.5f, cy + 8.5f),
                IM_COL32(255, 176, 155, 70), 5.0f, 0, 1.0f);
    DrawTextRun(dl, x0 + 7.0f, TextMid(cy, T_S9B, loc), lab, loc, k31Red, T_S9B);
    return tw + 14.0f;
}

/// N7 进程哨兵 chip「进程已死」：回合未收尾但该路 CLI 无同名进程＝事实（灰红，只标不响）。
/// 与循环 chip 同款式但走灰：它说的是「这条路断了」，不是「它在空转烧钱」。
static float R31DeadChip(ImDrawList* dl, float xr, float cy, const UIRow& r, int loc) {
    if (!r.proc_dead) return 0.0f;
    const std::string lab = T("r_procdie", loc);
    const float tw = TextWidth(lab, loc, T_S9B);
    const float x0 = xr - tw - 14.0f;
    dl->AddRectFilled(ImVec2(x0, cy - 9.0f), ImVec2(xr, cy + 9.0f), IM_COL32(255, 176, 155, 22), 5.0f);
    dl->AddRect(ImVec2(x0 + 0.5f, cy - 8.5f), ImVec2(xr - 0.5f, cy + 8.5f),
                IM_COL32(255, 176, 155, 56), 5.0f, 0, 1.0f);
    DrawTextRun(dl, x0 + 7.0f, TextMid(cy, T_S9B, loc), lab, loc, k31Muted, T_S9B);
    return tw + 14.0f;
}

// ── 查询与筛选 ──────────────────────────────────────────────────────────────
static bool R31Match(const UIRow& r, const std::string& q) {
    if (q.empty()) return true;
    const std::string hay = R31Lower(r.project + " " + R31Agent(r.agent_id, 0) + " " +
                                     r.client + " " + r.question + " " +
                                     r.title + " " + r.tool);
    return hay.find(q) != std::string::npos;
}
static std::vector<const UIRow*> R31Rows(const std::string& src, const std::string& query) {
    std::vector<const UIRow*> v;
    const std::string q = R31Lower(query);
    for (const auto& r : g_pd.rows) {
        if (src != "all" && r.agent_id != src) continue;
        if (!R31Match(r, q)) continue;
        v.push_back(&r);
    }
    return v;
}
/// 「待处理」＝两段，先后固定：
///   ① 要你动手的（回答／授权／失败）—— 卡住不动的是它们，排在前；
///      只有反证的那条（90 秒没动静反推出来的授权）也画在这一段里、照样点得开，
///      但状态格写「疑似」、整行降灰、不进这一格的数字（11-02 拍板：推断的不催人）；
///   ② 今天跑完但还没看过的 —— 只等你扫一眼，双击或点 ⓘ 看过就算处理完。
/// 段内各自按「等得最久在前」：RebuildPanel 排的是 age 升序（最新的在前，稿子 done 组就那样），
/// 这一格表头写的是「等待最久优先」，所以两段各自翻过来——右缘预览卡也是这么做的。
/// 段间不混排（信息性的不许插到要动手的前面）。
/// 第二段必须算进面板的条数，但不进菜单栏那串数字：它不催人。
static std::vector<const UIRow*> R31Waits() {
    const std::vector<const UIRow*> all = R31Rows(g_r31_src, g_r31_query);
    std::vector<const UIRow*> waits, unseen;
    for (const auto* r : all) {
        const int g = GroupOf(r->state);
        if (DemandsYou(*r) || R31Suspect(*r)) waits.push_back(r);
        else if (g == G_DONE && r->unseen) unseen.push_back(r);
    }
    std::reverse(waits.begin(), waits.end());
    std::reverse(unseen.begin(), unseen.end());
    waits.insert(waits.end(), unseen.begin(), unseen.end());
    return waits;
}
/// 稿子 present()：今天有行、有账户用量、有余额、或有额度，就占一颗来源。
/// 采集器「本机没有」不占位（它连一条记录都读不出，摆上去就是一格假身份）。
static std::vector<const Tool*> R31PresentTools() {
    static const char* kOrder[] = {"claude", "qoder", "zcode", "codex", "workbuddy", "opencode"};
    std::vector<const Tool*> v;
    for (const char* id : kOrder)
        for (const auto& t : g_pd.tools)
            if (t.id == id && t.present()) { v.push_back(&t); break; }
    for (const auto& t : g_pd.tools) {
        bool seen = false;
        for (const char* id : kOrder) if (t.id == id) { seen = true; break; }
        if (!seen && t.present()) v.push_back(&t);
    }
    return v;
}
static bool R31QuotaAny(const Tool& t) {
    return t.quota.known && (t.quota.five.known || t.quota.week.known ||
                             t.quota.balance.known || t.quota.credits_known ||
                             !t.quota.model_windows.empty() || t.quota.blocked_models >= 0);
}
/// 余额读数的统一视图：ZCode / Qoder 由采集层给 balance；Codex 的 credits.balance
/// 只有余量没有分母，也是同一个渲染形状。三路不各写一套。
static ap::Balance R31BalanceOf(const Tool& t) {
    if (t.quota.balance.known) return t.quota.balance;
    ap::Balance b;
    if (t.quota.credits_known) {
        b.known = true;
        b.remaining = t.quota.credits_balance;
        b.unit = "Credits";
        b.seen_at = std::fmax(t.quota.five.seen_at, t.quota.week.seen_at);
    }
    return b;
}
/// 还剩百分之几；-1 ＝ 这一路没给分母，不编百分比。
static int R31BalancePct(const ap::Balance& b) {
    if (!b.known || b.total <= 0) return -1;
    double rem = b.remaining / b.total * 100.0;
    if (rem < 0) rem = 0;
    if (rem > 100) rem = 100;
    return (int)std::lround(rem);
}
/// 余额读数过期：超过 30 分钟没再写新的，或这一期已经到期。
/// 这比窗口那条 10 分钟宽，是因为余额来源是日志：ZCode 2026-10-31 白天实测两次写盘
/// 间隔 p95 17.7 分钟（p90 14.6），拿 10 分钟判会在正常节奏下常亮红。半小时间隔
/// 仍够抓「App 关了/源没再写」——Qoder 10:26 的读数是四小时后被这条抓到的。
static bool R31BalanceStale(const ap::Balance& b, double now) {
    if (!b.known) return false;
    if (b.seen_at > 0 && now - b.seen_at > 1800.0) return true;
    if (b.period_end > 0 && b.period_end < now) return true;
    return false;
}
/// 到期时刻到「月-日 时:分」：本期余额是跨天/跨周的东西，只给时分会被读成今天。
static std::string R31LimitStamp(double t) {
    std::tm a{};
    const std::time_t ta = (std::time_t)t;
    localtime_r(&ta, &a);
    char sb[24];
    snprintf(sb, sizeof sb, "%02d-%02d %02d:%02d", a.tm_mon + 1, a.tm_mday, a.tm_hour, a.tm_min);
    return sb;
}
static int R31RemainPct(const ap::QuotaWindow& w) {
    double rem = (1.0 - w.used) * 100.0;
    if (rem < 0) rem = 0;
    if (rem > 100) rem = 100;
    return (int)std::lround(rem);
}
/// 读数过期：超过 10 分钟没被重读，或窗口早就该重置了。两种都把数字压灰、写「上次读数」。
static bool R31QuotaStale(const ap::QuotaWindow& w, double now) {
    if (!w.known) return false;
    if (w.seen_at > 0 && now - w.seen_at > 600.0) return true;
    if (w.resets_at > 0 && w.resets_at < now) return true;
    return false;
}

// ── 排版零件 ────────────────────────────────────────────────────────────────
static float R31LH(int tier, float mult) { return kTierPx[tier] * mult; }
/// 在一行中间放一段字。cy 是这一行的竖向中心。
static float R31Mid(ImDrawList* dl, float x, float cy, const std::string& s, int loc, ImU32 col,
                    int tier, float track = 0.0f) {
    return DrawTextRun(dl, x, TextMid(cy, tier, loc), s, loc, col, tier, track);
}
/// 稿子的 .mode-tag：9px / 1px 边 / 圆角 5 / 内边距 2 5 / 行高 18。
static float R31ModeW(const std::string& s, int loc) { return TextWidth(s, loc, T_S9) + 12.0f; }
static void R31Mode(ImDrawList* dl, float x, float cy, const std::string& s, int loc) {
    const float w = R31ModeW(s, loc), h = 18.0f;
    dl->AddRect(ImVec2(x + 0.5f, cy - h * 0.5f + 0.5f), ImVec2(x + w - 0.5f, cy + h * 0.5f - 0.5f),
                k31Line, 5.0f, 0, 1.0f);
    DrawTextRun(dl, x + 6.0f, TextMid(cy, T_S9, loc), s, loc, k31Muted, T_S9);
}
/// 稿子的 .icon-button：29×29 / 圆角 7 / 按下态（aria-pressed）铺 --selected。
static void R31IconBtn(ImDrawList* dl, float cx, float cy, int icon, int isz, bool on, ImU32 col) {
    if (on) dl->AddRectFilled(ImVec2(cx - 14.5f, cy - 14.5f), ImVec2(cx + 14.5f, cy + 14.5f),
                              k31Sel, 7.0f);
    I31(dl, icon, cx - isz * 0.5f, cy - isz * 0.5f, (float)isz, col);
}
static std::string R31ModeText(int loc) {
    return T(getenv("AGENTPING_FIXTURE") ? "r_sample_data" : "r_local_data", loc);
}
/// 子屏左上那颗「← 来处」：稿子写目的地，不写「返回」。
static const char* R31BackLabel(int from, int loc) {
    switch (from) {
        case 5: return T("r_back_history", loc);
        case 6: return T("r_back_usage", loc);
        case 7: return T("r_back_account", loc);
        case 8: return T("r_back_account", loc);
        case 3: return T("r_back_detail", loc);
        default: return T("r_back_sessions", loc);
    }
}

// ── 在跑卡 ──────────────────────────────────────────────────────────────────
/// 转圈那颗：底轨 27% 绿，两段 180° 的弧每 2.6s 转一圈；中心一颗点（inset 6 → 半径 2）。
static void R31Ring(ImDrawList* dl, float x, float y, double tn) {
    const float c = 8.0f;
    const ImU32 track = IM_COL32(141, 227, 191, 69);
    dl->AddCircle(ImVec2(x + c, y + c), c - 0.8f, track, 24, 1.6f);
    const float a = (float)std::fmod(tn / 2.6, 1.0) * 2.0f * kRPi;
    dl->PathArcTo(ImVec2(x + c, y + c), c - 0.8f, a, a + kRPi, 18);
    dl->PathStroke(k31Green, 0, 1.6f);
    dl->AddCircleFilled(ImVec2(x + c, y + c), 2.0f, k31Green, 12);
}
/// 跑马灯：55% 宽的亮带从右往左扫，2.1s 一轮，透明度 .45。
static void R31March(ImDrawList* dl, float x, float y, float w, float h, double tn) {
    const float band = w * 0.55f;
    const float p = (float)std::fmod(tn / 2.1, 1.0);
    const float bx = x + (w + band) * p - band;
    dl->PushClipRect(ImVec2(x, y), ImVec2(x + w, y + h), true);
    const float x0 = std::fmax(x, bx), x1 = std::fmin(x + w, bx + band);
    if (x1 > x0 + 1.0f) {
        const float mid = (x0 + x1) * 0.5f;
        dl->AddRectFilledMultiColor(ImVec2(x0, y), ImVec2(mid, y + h), WithA(k31Sweep, 0),
                                    WithA(k31Sweep, 115), WithA(k31Sweep, 115), WithA(k31Sweep, 0));
        dl->AddRectFilledMultiColor(ImVec2(mid, y), ImVec2(x1, y + h), WithA(k31Sweep, 115),
                                    WithA(k31Sweep, 0), WithA(k31Sweep, 0), WithA(k31Sweep, 115));
    }
    dl->PopClipRect();
}
// ═══════════════════════════════════════════════════════════════════════════
// 六屏绘制层（2026-10-28 按 r31_spec/plan_2026-10-28.md 重写）。
// 版面数字的唯一真源是 r31_spec/geom_1440.json（1440 视口实测、面板原点已减去）；
// css_rules_flat.txt 里带 @media 前缀的降级值一律不用。坐标全部相对面板左上。
// ═══════════════════════════════════════════════════════════════════════════

// ── 表头：根屏＝产品名 + 模式标 + 齿轮 + 搜索；子屏＝← 来处 ──────────────────
static void R31Head(ImDrawList* dl, float x, float y, float w, int loc, int view) {
    const float L = x + 18.0f, R = x + w - 18.0f, cy = y + 27.0f;
    const bool root = (view == 0 || view == 6 || view == 9);
    const std::string mode = R31ModeText(loc);
    const float mw = R31ModeW(mode, loc);
    if (root) {
        BrandMark(dl, L, y + 14.5f, 25.0f);
        DrawTextRun(dl, x + 52.0f, TextMid(cy, T_S14B, loc), "Agent Ping", loc, k31Fg, T_S14B,
                    -0.3f);
        // 与批准稿的唯一有意偏差：生产要留设置入口 → 齿轮插在搜索左边，模式标右界 360→322。
        R31Mode(dl, x + 322.0f - mw, cy, mode, loc);
        const float gx = x + 331.0f, sx = x + 369.0f;
        {
            const float hov = TxPeekNew(Zid(loc, 300, HIT_GEAR, 0), 0.0f);
            if (hov > 0.01f)
                dl->AddRectFilled(ImVec2(gx, cy - 14.5f), ImVec2(gx + 29.0f, cy + 14.5f),
                                  k31Hover, 7.0f);
            I31(dl, I31_GEAR, gx + 5.0f, cy - 9.5f, 19.0f, k31Sec);
            AddHit(g_hits, gx, cy - 14.5f, gx + 29.0f, cy + 14.5f, HIT_GEAR, 300, 0, loc,
                   T("set_title", loc), 0);
        }
        {
            const float hov = TxPeekNew(Zid(loc, 301, HIT_SEARCHTOG, 0), 0.0f);
            if (g_r31_search || hov > 0.01f)
                dl->AddRectFilled(ImVec2(sx, cy - 14.5f), ImVec2(sx + 29.0f, cy + 14.5f),
                                  g_r31_search ? k31Sel : k31Hover, 7.0f);
            I31(dl, I31_SEARCH, sx + 5.0f, cy - 9.5f, 19.0f, k31Sec);
            AddHit(g_hits, sx, cy - 14.5f, sx + 29.0f, cy + 14.5f, HIT_SEARCHTOG, 301, 0, loc,
                   T("r_search", loc), g_r31_search ? 1 : 0);
        }
        return;
    }
    const int from = g_r31_trail.empty() ? g_tab : g_r31_trail.back();
    const std::string back = R31BackLabel(from, loc);
    const float bw = 15.0f + 5.0f + TextWidth(back, loc, T_S11);
    I31(dl, I31_BACK, L, cy - 7.5f, 15.0f, k31Sec);
    DrawTextRun(dl, L + 20.0f, TextMid(cy, T_S11, loc), back, loc, k31Sec, T_S11);
    AddHit(g_hits, L - 6.0f, cy - 15.0f, L + bw + 8.0f, cy + 15.0f, HIT_R31BACK, 302, 0, loc,
           back, 0);
    R31Mode(dl, R - mw, cy, mode, loc);
}

// ── 来源导轨（54..108）：全部 + 横向滑动的六路 + 箭头 + 全部工具 ─────────────
/// g_r31_rail 是像素偏移；这里把越界的值收回真上限，摆不下的 item 直接不画。
static float R31Sources(ImDrawList* dl, float x, float y, float w, int loc) {
    const auto tools = R31PresentTools();
    const float nx = x + 16.0f, nw = w - 32.0f, ny = y + k31HeadH;   // 16..400 / 54..108
    const float navH = 54.0f, iy = ny + 5.0f, ih = 44.0f;
    R31Glass(dl, nx, ny, nw, navH, 13.0f);
    // 「全部」：43×44 r9，竖排 icon17（y+6）+ 标签 9/600（y+25）
    const float ax = nx + 4.0f, allW = 43.0f;
    const bool allOn = (g_r31_src == "all");
    {
        const float hov = TxPeekNew(Zid(loc, 499, HIT_SRC, 0), 0.0f);
        if (allOn)
            dl->AddRectFilled(ImVec2(ax, iy), ImVec2(ax + allW, iy + ih), k31Sel, 9.0f);
        else if (hov > 0.01f)
            dl->AddRectFilled(ImVec2(ax, iy), ImVec2(ax + allW, iy + ih), k31Hover, 9.0f);
        if (allOn)
            dl->AddRectFilled(ImVec2(ax + (allW - 12.0f) * 0.5f, iy + ih - 5.0f),
                              ImVec2(ax + (allW + 12.0f) * 0.5f, iy + ih - 3.0f), k31Sec, 2.0f);
        I31(dl, I31_LAYERS, ax + (allW - 17.0f) * 0.5f, iy + 6.0f, 17.0f, allOn ? k31Fg : k31Sec);
        const std::string all = T("r_all", loc);
        const float tw = TextWidth(all, loc, T_S9B);
        DrawTextRun(dl, ax + (allW - tw) * 0.5f, TextTop(iy + 25.0f, 12.0f, T_S9B, loc), all, loc,
                    allOn ? k31Fg : k31Sec, T_S9B);
        AddHit(g_hits, ax, iy, ax + allW, iy + ih, HIT_SRC, 499, 0, loc, T("r_all_sessions", loc),
               allOn ? 1 : 0);
        g_hits.back().key = "all";
    }

    const float toolR = nx + nw - 4.0f;              // 396
    const float toolsX = toolR - 29.0f;              // 367..396
    const float nextX = toolsX - 1.0f - 26.0f;       // 340..366
    const float railX0 = ax + allW + 3.0f;           // 66
    const float railX1 = nextX;
    const float railW = railX1 - railX0;
    const int n = (int)tools.size();
    // item 宽 = 7 + 23 + 6 + 短名 + 7，下限 76；gap 3
    float totalW = 0.0f;
    std::vector<float> itemW((size_t)n);
    for (int i = 0; i < n; i++) {
        const float tw = TextWidth(R31Short(tools[(size_t)i]->id), loc, T_S105);
        itemW[(size_t)i] = std::fmax(76.0f, 7.0f + 23.0f + 6.0f + tw + 7.0f);
        totalW += itemW[(size_t)i];
    }
    if (n > 1) totalW += (float)(n - 1) * 3.0f;
    const float maxOff = std::fmax(0.0f, totalW - railW);
    if (g_r31_rail < 0) g_r31_rail = 0;
    if ((float)g_r31_rail > maxOff + 0.5f) g_r31_rail = (int)std::lround(maxOff);
    // 选中项要留在导轨里：点靠后的来源时选中的那颗要是滑出视野，签上只剩内容变了、
    // 看不出选的是谁（2026-10-31 拍 WorkBuddy 用量时撞见）。只在「选择变了」那一帧挪，
    // 箭头的手动滚动不跟它打架。
    static std::string railSelSeen;
    static bool railSelInit = false;
    if (!railSelInit || railSelSeen != g_r31_src) {
        if (g_r31_src == "all") {
            railSelSeen = "all";
            railSelInit = true;
            g_r31_rail = 0;
        } else {
            for (int i = 0; i < n; i++) {
                if (tools[(size_t)i]->id != g_r31_src) continue;
                // 数据还没扫完的帧 tools 是空的，这一帧认下选择就会永远不重试：
                // 「认过了」只在真找到那颗签之后才写。
                railSelSeen = g_r31_src;
                railSelInit = true;
                float itemOff = 0.0f;
                for (int j = 0; j < i; j++) itemOff += itemW[(size_t)j] + 3.0f;
                if (itemOff < (float)g_r31_rail ||
                    itemOff + itemW[(size_t)i] > (float)g_r31_rail + railW) {
                    const float want = itemOff + itemW[(size_t)i] * 0.5f - railW * 0.5f;
                    g_r31_rail = (int)std::lround(std::fmax(0.0f, std::fmin(maxOff, want)));
                }
                break;
            }
        }
    }
    const float off = (float)g_r31_rail;

    const size_t h0 = g_hits.size();
    dl->PushClipRect(ImVec2(railX0, iy), ImVec2(railX1, iy + ih), true);
    float ix = railX0 - off;
    for (int i = 0; i < n; i++) {
        const Tool& t = *tools[(size_t)i];
        const float iw = itemW[(size_t)i];
        // 稿子的导轨是可横滚的 overflow:auto：滑到哪儿都照画，半颗由裁剪切掉。
        // 只画「完整的」会让右边渐隐压在一片空玻璃上，像一道黑杠——那正是他截图里问的那类怪边。
        const bool full = ix >= railX0 - 0.5f && ix + iw <= railX1 + 0.5f;
        const bool any = ix + iw > railX0 + 0.5f && ix < railX1 - 0.5f;
        if (any) {
            const bool on = (g_r31_src == t.id);
            const float hov = TxPeekNew(Zid(loc, 500 + i, HIT_SRC, 0), 0.0f);
            if (on)
                dl->AddRectFilled(ImVec2(ix, iy), ImVec2(ix + iw, iy + ih), k31Sel, 9.0f);
            else if (hov > 0.01f)
                dl->AddRectFilled(ImVec2(ix, iy), ImVec2(ix + iw, iy + ih), k31Hover, 9.0f);
            if (on)
                dl->AddRectFilled(ImVec2(ix + (iw - 12.0f) * 0.5f, iy + ih - 5.0f),
                                  ImVec2(ix + (iw + 12.0f) * 0.5f, iy + ih - 3.0f), k31Sec, 2.0f);
            Brand31(dl, ix + 7.0f, iy + 10.5f, 23.0f, t.id, loc);
            const std::string label = R31Short(t.id);
            const float lx = ix + 7.0f + 23.0f + 6.0f;
            DrawTextRun(dl, lx, TextMid(iy + ih * 0.5f, T_S105, loc),
                        ClipToWidth(label, ix + iw - 7.0f - lx, loc, T_S105), loc,
                        on ? k31Fg : k31Sec, T_S105);
            if (full) {
                AddHit(g_hits, ix, iy, ix + iw, iy + ih, HIT_SRC, 500 + i, 0, loc,
                       R31Agent(t.id, loc), on ? 1 : 0);
                g_hits.back().key = t.id;
            }
        }
        ix += iw + 3.0f;
    }
    dl->PopClipRect();
    RCullHits(h0, railX0, iy, railX1, iy + ih);

    // 右端 12px 渐隐：取导轨那一行真会透出来的面板底色
    const bool atEnd = (off >= maxOff - 0.5f);
    if (!atEnd && totalW > railW + 1.0f) {
        const ImU32 bg = R31PanelAt(ny, y, kCanvasH);
        dl->AddRectFilledMultiColor(ImVec2(railX1 - 12.0f, iy), ImVec2(railX1, iy + ih),
                                    WithA(bg, 0), bg, bg, WithA(bg, 0));
    }
    if (totalW > railW + 1.0f) {
        const float bx = nextX + 13.0f, by = ny + navH * 0.5f;
        if (atEnd)
            dl->AddRectFilled(ImVec2(bx - 6.0f, by - 1.0f), ImVec2(bx + 6.0f, by + 1.0f), k31Sec, 1.0f);
        I31(dl, atEnd ? I31_LEFT : I31_RIGHT, bx - 6.5f, by - 6.5f, 13.0f, k31Muted);
        AddHit(g_hits, nextX, by - 17.0f, nextX + 26.0f, by + 17.0f, HIT_RAILNEXT, 502, 0, loc,
               T("r_scroll_more", loc), 0);
    }
    {
        const float hov = TxPeekNew(Zid(loc, 503, HIT_TOOLS31, 0), 0.0f);
        if (hov > 0.01f)
            dl->AddRectFilled(ImVec2(toolsX, iy), ImVec2(toolR, iy + ih), k31Hover, 7.0f);
        I31(dl, I31_GRID, toolsX + 7.0f, iy + ih * 0.5f - 7.5f, 15.0f, k31Sec);
        AddHit(g_hits, toolsX, iy, toolR, iy + ih, HIT_TOOLS31, 503, 0, loc,
               T("r_all_tools_list", loc), 0);
    }
    return ny + navH;
}

// ── 标签条（117..151）：会话 N / 用量与额度 ─────────────────────────────────
static void R31Tabs(ImDrawList* dl, float x, float y, float w, int loc) {
    const float L = x + 17.0f, R = x + w - 17.0f;
    RHair(dl, L, y + 33.0f, R, k31Line);
    const std::vector<const UIRow*> rows = R31Rows(g_r31_src, g_r31_query);
    float tx = L;
    {
        const bool on = (g_view == 0);
        const std::string t0 = T("r_sessions", loc);
        const float tw = TextWidth(t0, loc, T_S12B);
        R31Mid(dl, tx, y + 17.0f, t0, loc, on ? k31Fg : k31Muted, T_S12B);
        if (on) dl->AddRectFilled(ImVec2(tx, y + 32.0f), ImVec2(tx + tw, y + 34.0f), k31Sec);
        char cb[24];
        snprintf(cb, sizeof cb, "%d", (int)rows.size());
        const float bw = TextWidth(cb, loc, T_S10B) + 8.0f;
        dl->AddRectFilled(ImVec2(tx + tw + 3.0f, y + 9.0f), ImVec2(tx + tw + 3.0f + bw, y + 25.0f),
                          k31Badge, 4.0f);
        DrawTextRun(dl, tx + tw + 7.0f, TextMid(y + 17.0f, T_S10B, loc), cb, loc, k31Muted, T_S10B);
        AddHit(g_hits, tx - 2.0f, y, tx + tw + 3.0f + bw + 2.0f, y + 34.0f, HIT_TAB31, 600, 0,
               loc, t0, on ? 1 : 0);
        tx += tw + 3.0f + bw + 18.0f;
    }
    {
        const bool on = (g_view == 6);
        const std::string t1 = T("r_usage_tab", loc);
        const float tw = TextWidth(t1, loc, T_S12B);
        R31Mid(dl, tx, y + 17.0f, t1, loc, on ? k31Fg : k31Muted, T_S12B);
        if (on) dl->AddRectFilled(ImVec2(tx, y + 32.0f), ImVec2(tx + tw, y + 34.0f), k31Sec);
        AddHit(g_hits, tx - 2.0f, y, tx + tw + 2.0f, y + 34.0f, HIT_TAB31, 600, 6, loc, t1,
               on ? 1 : 0);
        tx += tw + 18.0f;
    }
    {
        // 权益：三家里只要有一家在磁盘上写过领取读数，这一格就有点；badge ＝ 真可领的条数，
        // 与下面的卡片同一支过滤（2026-11-03：这一支不再跟来源导轨走——导轨筛掉的那张卡
        // 恰恰是横幅正在催的那张，两处判据必须一致，见 R31Claims 里那条注释）。
        const bool on = (g_view == 9);
        const float x0 = tx;
        const std::string t2 = T("r_claim_tab", loc);
        const float tw = TextWidth(t2, loc, T_S12B);
        R31Mid(dl, tx, y + 17.0f, t2, loc, on ? k31Fg : k31Muted, T_S12B);
        if (on) dl->AddRectFilled(ImVec2(tx, y + 32.0f), ImVec2(tx + tw, y + 34.0f), k31Sec);
        tx += tw;
        int ready = 0;
        for (const ap::Claim& c : g_pd.claims)
            if (c.ready) ready++;
        if (ready > 0) {
            // 2026-10-30 用户：「这个数字也要醒目点，比如颜色啥的」。原来它和左边 tab 名同灰、
            // 底是 6% 白，一整条读起来没有重点。改走权益卡「现在可领」那颗的同一支蓝：
            // 颜色只承担一件事——真有券才亮，没券时这一格根本不出现。
            char cb[24];
            snprintf(cb, sizeof cb, "%d", ready);
            const float bw = TextWidth(cb, loc, T_S10B) + 8.0f;
            dl->AddRectFilled(ImVec2(tx + 3.0f, y + 9.0f), ImVec2(tx + 3.0f + bw, y + 25.0f),
                              WithA(k31Blue, 96), 4.0f);
            DrawTextRun(dl, tx + 7.0f, TextMid(y + 17.0f, T_S10B, loc), cb, loc, k31Fg, T_S10B);
            tx += bw + 3.0f;
        }
        AddHit(g_hits, x0 - 2.0f, y, tx + 2.0f, y + 34.0f, HIT_TAB31, 600, 9, loc, t2, on ? 1 : 0);
    }
}

// ── 空态：整块在 h 内垂直居中（稿子 justify-content:center）──────────────────
/// h 由调用方给：总览整屏空 420，其余屏与队列空态 180。actLabel 传 nullptr 就没有按钮。
static float R31Empty(ImDrawList* dl, float x, float y, float w, float h, const std::string& title,
                      const std::string& hint, const char* actLabel, int act, int loc) {
    const float cx = x + w * 0.5f;
    const auto hintLines = R31Wrap(hint, std::fmin(245.0f, w - 80.0f), loc, T_CHIP, 3);
    const float contentH = 33.0f + 15.0f + 24.0f + 10.0f +
                           (float)hintLines.size() * 19.25f + 16.0f + (actLabel ? 29.0f : 0.0f);
    float ty = y + std::fmax(0.0f, (h - contentH) * 0.5f);
    I31Stroke(dl, I31_TERM, cx - 16.5f, ty, 33.0f, k31Muted, 1.15f);
    ty += 33.0f + 15.0f;
    {
        const float tw = TextWidth(title, loc, T_S16B);
        DrawTextRun(dl, cx - tw * 0.5f, TextMid(ty + 12.0f, T_S16B, loc), title, loc, k31Fg,
                    T_S16B, -0.3f);
        ty += 24.0f + 10.0f;
    }
    for (const auto& ln : hintLines) {
        const float lw = TextWidth(ln, loc, T_CHIP);
        DrawTextRun(dl, cx - lw * 0.5f, TextTop(ty, 19.25f, T_CHIP, loc), ln, loc, k31Sec, T_CHIP);
        ty += 19.25f;
    }
    ty += 16.0f;
    if (actLabel) {
        const std::string al = actLabel;
        const float aw = TextWidth(al, loc, T_CHIP) + 30.0f;
        dl->AddRect(ImVec2(cx - aw * 0.5f + 0.5f, ty + 0.5f), ImVec2(cx + aw * 0.5f - 0.5f, ty + 28.5f),
                    k31Line, 8.0f, 0, 1.0f);
        DrawTextRun(dl, cx - TextWidth(al, loc, T_CHIP) * 0.5f, TextMid(ty + 14.5f, T_CHIP, loc),
                    al, loc, k31Fg, T_CHIP);
        AddHit(g_hits, cx - aw * 0.5f, ty, cx + aw * 0.5f, ty + 29.0f, act, 1201, 0, loc, al, 0);
    }
    return y + h;
}

// ── 总览的一行（等你 / 授权 / 失败）─────────────────────────────────────────
static std::string R31RowName(const UIRow& r) {
    // 标题优先：zcode 的 project 恒为工作区目录名（同一目录十几条全叫「_项目代码」），
    // 分不出谁是谁；标题才是 App 里那条会话的名字（【示例工程】优化升级 这类）。
    // 没有标题的（老采集器只给目录）退回项目名。
    if (!r.title.empty()) return r.title;
    if (!r.project.empty()) return r.project;
    return r.agent;
}
/// 行内 client 标签：mono 9（就近档 T_MICRO）、实测框高 16（line-height 14 + 上下边框）。
/// client 为空＝没有形态正证，整格不画且返回 0。
static float R31RowTag(ImDrawList* dl, float x, float cy, const std::string& client, int loc) {
    const std::string s = client;
    if (s.empty()) return 0.0f;
    const float tw = TextWidth(s, loc, T_MICRO, 0.3f);
    const float w = tw + 6.0f + 2.0f, h = 16.0f;
    dl->AddRect(ImVec2(x + 0.5f, cy - h * 0.5f + 0.5f), ImVec2(x + w - 0.5f, cy + h * 0.5f - 0.5f),
                k31Line, 3.0f, 0, 1.0f);
    DrawTextRun(dl, x + 4.0f, TextMid(cy, T_MICRO, loc), s, loc, k31Muted, T_MICRO, 0.3f);
    return w;
}
/// 子对话的显示标签：库里 title 存的是派单 prompt 原文（「你在 /Users/…（pnpm
/// monorepo）…」这类），整段贴不上界面。剔掉路径（含跟着的全角括号注记）与开场白，
/// 取剩下的第一截。纯字符串规则；空串由调用方兜底。跳转用的检索文本仍是原文。
static std::string R31ChildLabel(const std::string& raw) {
    std::string t = raw;
    const size_t nl = t.find_first_of("\r\n");
    if (nl != std::string::npos) t = t.substr(0, nl);
    for (const char* sep : {"。", "；", "！", "？"}) {
        const size_t q = t.find(sep);
        if (q != std::string::npos && q >= 8) { t = t.substr(0, q); break; }
    }
    size_t i = 0;
    while (i < t.size()) {
        const bool at_tok = (i == 0 || t[i - 1] == ' ');
        const bool path_start =
            t[i] == '/' || (t[i] == '~' && i + 1 < t.size() && t[i + 1] == '/');
        if (!at_tok || !path_start) { i++; continue; }
        // 路径到空格为止；若中途全角括号没闭合（「（pnpm monorepo）」），连括号一起吞到闭合
        size_t end = i;
        for (;;) {
            end = t.find(' ', end);
            if (end == std::string::npos) { end = t.size(); break; }
            int bal = 0;
            for (size_t k = i; k < end;) {
                if (t.compare(k, 6, "\xEF\xBC\x88") == 0) { bal++; k += 3; }
                else if (t.compare(k, 6, "\xEF\xBC\x89") == 0) { bal--; k += 3; }
                else k++;
            }
            if (bal <= 0) break;
            end++;
        }
        t.erase(i, end - i);
        while (i < t.size() && t[i] == ' ') t.erase(i, 1);
    }
    for (const char* pre : {"你在 ", "你在", "你是", "在 ", "帮我 ", "请 "})
        if (t.rfind(pre, 0) == 0) { t = t.substr(strlen(pre)); break; }
    while (!t.empty() && (t.back() == ' ' || t.back() == ',' || t.back() == ','))
        t.pop_back();
    return t;
}
/// 「⌄ N 条子对话」展开芯片：点它在 g_r31_subopen 里进出，跨屏保留。返回占宽。
static float R31SubChip(ImDrawList* dl, float x, float cy, const UIRow& r, int rowbase, int loc) {
    const std::string lab = RFmt(T("r_children", loc), (int)r.children.size());
    const bool open = g_r31_subopen.count(r.key) > 0;
    const float tw = TextWidth(lab, loc, T_S9);
    I31(dl, open ? I31_DOWN : I31_RIGHT, x + 2.0f, cy - 5.0f, 10.0f, k31Muted);
    DrawTextRun(dl, x + 16.0f, TextMid(cy, T_S9, loc), lab, loc, k31Muted, T_S9);
    AddHit(g_hits, x - 4.0f, cy - 11.0f, x + 16.0f + tw + 4.0f, cy + 11.0f, HIT_SUBTOG, rowbase,
           0, loc, lab, open ? 1 : 0);
    g_hits.back().key = r.key;
    return 20.0f + tw;
}
/// 展开后的子对话列表：缩进玻璃卡，一行一个子代理（状态点 + 标题 + 时刻），点行即跳。
static float R31SubList(ImDrawList* dl, float x, float y, float w, const UIRow& r, int rowbase,
                        int loc) {
    const float h = 6.0f + (float)r.children.size() * 24.0f + 6.0f;
    R31Glass(dl, x, y, w, h, 9.0f);
    for (size_t i = 0; i < r.children.size(); i++) {
        const auto& c = r.children[i];
        const float cy = y + 6.0f + (float)i * 24.0f + 12.0f;
        dl->AddCircleFilled(ImVec2(x + 13.0f, cy), 2.5f, c.running ? k31Green : WithA(k31Muted, 120));
        int hh = 0, mm = 0;
        RTimeOfDay(c.updated, &hh, &mm);
        char tb[8];
        snprintf(tb, sizeof tb, "%02d:%02d", hh, mm);
        const float tw = TextWidth(tb, loc, T_S9);
        std::string lab = R31ChildLabel(c.title);
        if (lab.empty()) lab = "(子任务)";
        DrawTextRun(dl, x + 22.0f, TextMid(cy, T_CHIP, loc),
                    ClipToWidth(lab, w - 22.0f - tw - 14.0f - 8.0f, loc, T_CHIP), loc,
                    c.running ? k31Sec : k31Muted, T_CHIP);
        DrawTextRight(dl, x + w - 12.0f, TextMid(cy, T_S9, loc), tb, loc, k31Muted, T_S9);
        AddHit(g_hits, x + 6.0f, y + 6.0f + (float)i * 24.0f, x + w - 6.0f,
               y + 6.0f + (float)(i + 1) * 24.0f, HIT_OPEN, rowbase + (int)i, 0, loc, c.title, 0);
        Hit& h2 = g_hits.back();
        h2.key = r.agent_id + ":" + c.id;
        h2.agent_id = r.agent_id;
        h2.native_id = c.id;
        h2.title = c.title;
    }
    return y + h;
}
/// 一整行：状态色轨 / 品牌 / 工具·客户端·状态 / 项目·等多久 / 请求原文 / 用量 / 等待条 / ⓘ / 跳转。
/// 行高 106（.question 单行钳制，app.css 11.5/17）。
// ── 额度胶囊（定义在下方，待处理行先用到）────────────────────────────────────
static float R31QuotaPill(ImDrawList* dl, float rightX, float cy, const UIRow& r, int loc,
                          double now, float limitL);

static float R31WaitRow(ImDrawList* dl, float x, float y, float w, const UIRow& r, int idx,
                        double maxAge, int loc) {
    const float h = 106.0f;
    const long zid = Zid(loc, 900 + idx, HIT_OPEN, 0);
    const float hov = TxPeekNew(zid, 0.0f);
    R31Glass(dl, x, y, w, h, 12.0f, hov, hov > 0.01f ? k31Rim : k31Line);
    const int kind = R31KindOf(r);
    // 完成未看的行用蓝色（与页脚那颗「有没看过的」小点同色），别和灰色完成行混在一起。
    // 反推那条整行降灰：左轨、图标、字数一起走灰，不然琥珀轨配「疑似」二字是自我矛盾。
    const ImU32 kc = R31StatusColor(r, kind);
    dl->AddRectFilled(ImVec2(x, y + 14.0f), ImVec2(x + 2.0f, y + h - 14.0f), WithA(kc, 199), 2.0f);
    // 整行命中区先注册：芯片/ⓘ 这类行内小按钮后注册，命中判定从后往前扫才能优先命中小件
    AddHit(g_hits, x, y, x + w, y + h, HIT_OPEN, 900 + idx, 0, r, loc, R31RowName(r));

    Brand31(dl, x + 11.0f, y + 12.0f, 23.0f, r.agent_id, loc);
    const float mx = x + 44.0f;                    // 主列：11 + 25 + 8
    const float mainR = x + w - 33.0f;             // 1fr 右缘：w=382 时 366（= 44 + 305）
    const float rightX = x + w - 25.0f;            // 右列 14 宽的起点（w=382 时 374）
    // row-top：y+10..+26
    const float topCy = y + 18.0f;
    float cx = R31AgentName(dl, mx, topCy, r.agent_id, loc);
    cx += 5.0f;
    const float tw1 = R31RowTag(dl, cx, topCy, r.client, loc);
    cx += tw1 + (tw1 > 0.0f ? 5.0f : 0.0f);   // 没画就不留间距
    R31StatusRight(dl, mainR - 2.0f, topCy, r, loc);
    // N1：待处理行（失败/授权）同样挂循环证据 chip，右对齐到状态词左侧。
    R31LoopChip(dl, mainR - 2.0f - R31StatusW(r, loc) - 16.0f, topCy, r, loc);
    // row-title：y+30..+46（有子对话时，项目名给「⌄ N 条子对话」芯片让位）
    {
        const std::string name = R31RowName(r);
        const std::string age = Dur(r.age, loc);
        const float ageW = TextWidth(age, loc, T_S11);
        float reserve = 0.0f;
        if (!r.children.empty()) {       // 芯片右对齐到时长左侧：先量宽再定起点，不然压到「49m」上
            const float cw = 20.0f + TextWidth(RFmt(T("r_children", loc), (int)r.children.size()),
                                               loc, T_S9);
            R31SubChip(dl, mainR - ageW - 8.0f - cw, y + 38.0f, r, 1850 + idx, loc);
            reserve = cw + 8.0f;
        }
        DrawTextRun(dl, mx, TextMid(y + 38.0f, T_S13B, loc),
                    ClipToWidth(name, mainR - mx - ageW - 8.0f - reserve, loc, T_S13B), loc, k31Fg,
                    T_S13B, -0.15f);
        DrawTextRight(dl, mainR, TextMid(y + 38.0f, T_S11, loc), age, loc, k31Muted, T_S11);
    }
    // question：y+50..+67，单行省略
    if (!r.question.empty())
        DrawTextRun(dl, mx, TextTop(y + 50.0f, 17.0f, T_S115, loc),
                    ClipToWidth(r.question, mainR - mx, loc, T_S115), loc, k31Sec, T_S115);
    // row-usage：y+71..+85。这一行念的是「已用多少」，每段都带「已用」前缀——右边胶囊念的
    // 才是「剩多少」；裸写 tokens/Credits 会被读成余额。缺哪格整格不画（has_tokens 与
    // has_credits 各自为政，Qoder 只有 Credits 也照样有一行）。
    float usageR = mx;
    bool usage_drawn = false;
    if (r.has_tokens) {
        usageR = R31Mid(dl, mx, y + 78.0f, RFmt(T("r_used_tokens", loc),
                                                R31Compact((double)r.tokens).c_str()), loc,
                        k31Muted, T_S9);
        usage_drawn = true;
    }
    if (r.has_credits) {
        if (usage_drawn) {
            dl->AddRectFilled(ImVec2(usageR + 3.0f, y + 74.0f),
                              ImVec2(usageR + 4.0f, y + 82.0f), k31Line);
            usageR += 7.0f;
        }
        usageR = R31Mid(dl, usageR, y + 78.0f, RFmt(T("r_used_credits", loc),
                                                    R31Num(r.credits).c_str()), loc,
                        k31Muted, T_S9);
    }
    // 待处理的行也要带额度胶囊。ZCode 这类常常只以「待查看」落在这里，
    // 只在运行中的卡上有胶囊的话，最该看的那两个窗口反而找不到。
    R31QuotaPill(dl, mainR, y + 78.0f, r, loc,
                 g_pd.now > 0 ? g_pd.now : (double)std::time(nullptr), usageR + 8.0f);
    // wait-meter：y+91..+93
    {
        dl->AddRectFilled(ImVec2(mx, y + 91.0f), ImVec2(mainR, y + 93.0f), k31Line, 1.0f);
        if (maxAge > 1.0) {
            float p = (float)(r.age / maxAge);
            if (p < 0.03f) p = 0.03f;
            if (p > 1.0f) p = 1.0f;
            dl->AddRectFilled(ImVec2(mx, y + 91.0f), ImVec2(mx + (mainR - mx) * p, y + 93.0f),
                              WithA(kc, 179), 1.0f);
        }
    }
    I31(dl, I31_LAUNCH, rightX + 1.0f, y + 45.5f, 12.0f, k31Faint);
    {
        const float ibx = x + w - 30.0f, iby = y + 4.0f;    // ⓘ 25×25，右缘距行 5
        const float ihov = TxPeekNew(Zid(loc, 900 + idx, HIT_INFO31, 0), 0.0f);
        if (ihov > 0.01f)
            dl->AddRectFilled(ImVec2(ibx, iby), ImVec2(ibx + 25.0f, iby + 25.0f), k31Sel, 7.0f);
        I31(dl, I31_INFO, ibx + 6.0f, iby + 6.0f, 13.0f, ihov > 0.5f ? k31Fg : k31Faint);
        AddHit(g_hits, ibx, iby, ibx + 25.0f, iby + 25.0f, HIT_INFO31, 900 + idx, 0, r, loc,
               T("r_details", loc));
    }
    return y + h;
}

// ── 会话卡上的额度胶囊 ──────────────────────────────────────────────────────
/// 一张卡就说清「这个 agent 此刻剩多少」：5 小时窗 + 周窗；没有窗口读数就念积分余额。
/// 会话卡会随处理完消失，所以这里给的是「现在还能跑多久」；完整口径留在「用量与额度」页。
/// 右缘 rightX、竖向居中 cy；两窗放不下就只念 5 小时窗，再放不下就不画（返回 0）。
static float R31QuotaPill(ImDrawList* dl, float rightX, float cy, const UIRow& r, int loc,
                          double now, float limitL) {
    const Tool* t = R31ToolOf(r.agent_id);
    if (!t || !t->present()) return 0.0f;
    // 一段＝一个读数：标签压一档颜色，数值提亮加粗，扫一眼先抓到数字。
    struct Seg { std::string lab, val; ImU32 hue = 0; };
    std::vector<Seg> segs;
    bool stale = false;
    const ap::QuotaWindow& five = t->quota.five;
    const ap::QuotaWindow& week = t->quota.week;
    if (five.known) {
        segs.push_back({T("r_5h", loc), std::to_string(R31RemainPct(five)) + "%", k31Win5h});
        stale = stale || R31QuotaStale(five, now);
    }
    if (week.known) {
        segs.push_back({T("r_week_short", loc), std::to_string(R31RemainPct(week)) + "%",
                        k31WinWeek});
        stale = stale || R31QuotaStale(week, now);
    }
    if (segs.empty()) {
        const ap::Balance b = R31BalanceOf(*t);
        // 胶囊说的是「此刻还剩多少」，超过一天就不该占这个位置——那格账留在额度卡上，
        // 那里写着「上次读取 几月几日」，读者知道它旧。
        if (b.known && now - b.seen_at <= 86400.0) {
            // 余额是账，不是估算：能写完整就写完整（3,960 比 3.96K 好读）。
            // token 数天生七八位，仍走紧凑档；完整写法挤到左边栏时也退回紧凑。
            const bool counted = (b.unit == "tokens");
            // 三位数以上的余额，小数位没有意义（3,963.65 积分 → 3,964 积分）；一元以下才留小数。
            const auto norm = [](double v) { return v >= 100.0 ? std::round(v) : v; };
            auto spell = [&](bool full) {
                const auto f = [&](double v) {
                    const double n = norm(v);
                    return (full || counted) ? R31Num(n) : R31Compact(n);
                };
                std::string s = f(b.remaining);
                if (b.total > 0) s += " / " + f(b.total);
                if (!b.unit.empty()) s += " " + b.unit;
                return s;
            };
            std::string s = spell(true);
            if (rightX - (TextWidth(s, loc, T_S10B) + 16.0f) < limitL) s = spell(false);
            segs.push_back({"", s});
            stale = R31BalanceStale(b, now);
        } else if (t->quota.blocked_models >= 0 && !t->quota.read_failed &&
                   t->quota.availability_seen_at > 0 &&
                   now - t->quota.availability_seen_at <= 600.0) {
            // Gemini 桌面 App 的日志里没有数值余额，只有「几个模式被限」这一格真读数。
            // 会话列表不该因为凑不出百分比就连这一格也不说；但读数一过期就不说，
            // 免得把几分钟前的状态当成此刻还能跑。
            segs.push_back({"", t->quota.blocked_models == 0
                                   ? T("r_limit_not_reached", loc)
                                   : RFmt(T("r_modes_limited", loc), t->quota.blocked_models)});
        } else {
            return 0.0f;
        }
    }
    const std::string dot = "·";
    const float dotW = TextWidth(dot, loc, T_S9) + 8.0f;
    auto segW = [&](const Seg& g) {
        return (g.lab.empty() ? 0.0f : TextWidth(g.lab, loc, T_S9) + 3.0f) +
               TextWidth(g.val, loc, T_S10B);
    };
    // 先把两窗都摆出来；挤到工具名上就只念 5 小时窗，还挤就不画。
    for (size_t n = segs.size(); n > 0; n--) {
        float tw = 0.0f;
        for (size_t i = 0; i < n; i++) tw += segW(segs[i]) + (i ? dotW : 0.0f);
        const float pw = tw + 16.0f;
        const float px = rightX - pw;
        if (px < limitL) continue;
        // 旧读数也要读得见：老版本 stale 把底/框/字一起压到 12/26/160 + 灰数，
        // 实拍看起来就是「这行没有额度胶囊」。淡一档表示旧，不等于隐身。
        dl->AddRectFilled(ImVec2(px, cy - 9.0f), ImVec2(px + pw, cy + 9.0f),
                          WithA(k31Blue, stale ? 18 : 24), 9.0f);
        dl->AddRect(ImVec2(px, cy - 9.0f), ImVec2(px + pw, cy + 9.0f),
                    WithA(k31Blue, stale ? 44 : 58), 9.0f, 0, 1.0f);
        float cx = px + 8.0f;
        for (size_t i = 0; i < n; i++) {
            if (i) cx = R31Mid(dl, cx + 4.0f, cy, dot, loc, WithA(k31Muted, 170), T_S9) + 4.0f;
            if (!segs[i].lab.empty())
                cx = R31Mid(dl, cx, cy, segs[i].lab, loc,
                            WithA(segs[i].hue ? segs[i].hue : k31Blue, stale ? 190 : 215),
                            T_S9) + 3.0f;
            cx = R31Mid(dl, cx, cy, segs[i].val, loc, stale ? WithA(k31Fg, 200) : k31Fg, T_S10B);
        }
        AddHit(g_hits, px, cy - 9.0f, px + pw, cy + 9.0f, HIT_TAB31, 1104, 6, loc,
               T("r_account_limits", loc), 0);
        return pw;
    }
    return 0.0f;
}

// ── 在跑卡 ──────────────────────────────────────────────────────────────────
// 与 R31RunCard 同一份高度合成（面板自然高度预算也要用，单独抽出来免得两处公式漂移）。
static float R31RunCardH(float cardW, const UIRow& r, int maxTurns, int loc) {
    const float textW = cardW - 13.0f - 46.0f;   // inR - bodyL = (x+cardW-13)-(x+46)
    int explainLines = 0;
    if (g_r31_explain)
        explainLines = std::fmax(1, (int)R31Wrap(T("r_turn_explain", loc), textW, loc, T_S11, 3).size());
    const bool beyond = (maxTurns > 0 && r.turns > maxTurns);
    float h = 10.0f + 24.0f + 36.0f + (maxTurns > 0 ? 4.0f : 0.0f) + 7.0f + 15.0f;
    if (!r.children.empty()) h += 4.0f + 15.0f;
    if (g_r31_explain) h += 8.0f + (float)explainLines * 17.6f;
    if (beyond) h += 8.0f + 17.6f;
    return h + 11.0f;
}

static float R31RunCard(ImDrawList* dl, float x, float y, float w, const UIRow& r, int idx,
                        int maxTurns, int loc, double tn) {
    const float inL = x + 13.0f;      // 29
    const float inR = x + w - 13.0f;  // 387
    const float bodyL = x + 46.0f;    // 59 = 29 + 30
    const int kind = R31KindOf(r);
    const ImU32 kc = R31KindColor(kind);
    const bool running = (kind == 2);
    const bool hasUsage = r.has_tokens || r.has_credits;
    const bool beyond = (maxTurns > 0 && r.turns > maxTurns);
    const float h = R31RunCardH(w, r, maxTurns, loc);
    R31Glass(dl, x, y, w, h, 14.0f);
    dl->AddRect(ImVec2(x + 0.5f, y + 0.5f), ImVec2(x + w - 0.5f, y + h - 0.5f),
                IM_COL32(141, 227, 191, 56), 14.0f, 0, 1.0f);
    // 整卡命中先注册，芯片（⌄ N 条子对话）后注册、优先命中
    AddHit(g_hits, inL, y, inR, y + h - 8.0f, HIT_OPEN, 700 + idx, 0, r, loc, R31RowName(r));
    // identity：y+10..+34（品牌 24 / 名 12/600 / tag / 刚刚 / ⓘ 22×22 在 x370）
    Brand31(dl, inL, y + 10.0f, 24.0f, r.agent_id, loc);
    float nx = R31AgentName(dl, inL + 24.0f + 6.0f, y + 22.0f, r.agent_id, loc);
    nx += 5.0f;
    const float tw2 = R31ClientTag(dl, nx, y + 22.0f, r.client, loc);
    nx += tw2 + (tw2 > 0.0f ? 6.0f : 0.0f);
    {
        const float ibx = x + 354.0f;   // 370..392
        // 额度胶囊贴着「刚刚」左侧：卡上就能读出这个 agent 还剩多少，点它去「用量与额度」。
        const float justW = TextWidth(T("just_now", loc), loc, T_S10);
        R31QuotaPill(dl, ibx - 6.0f - justW - 8.0f, y + 22.0f, r, loc,
                     g_pd.now > 0 ? g_pd.now : (double)std::time(nullptr), nx);
        DrawTextRight(dl, ibx - 6.0f, TextMid(y + 22.0f, T_S10, loc), T("just_now", loc), loc,
                      k31Muted, T_S10);
        const float ihov = TxPeekNew(Zid(loc, 700 + idx, HIT_INFO31, 0), 0.0f);
        if (ihov > 0.01f)
            dl->AddRectFilled(ImVec2(ibx, y + 11.0f), ImVec2(ibx + 22.0f, y + 33.0f), k31Sel, 6.0f);
        I31(dl, I31_INFO, ibx + 4.5f, y + 16.5f, 13.0f, ihov > 0.5f ? k31Fg : k31Faint);
        AddHit(g_hits, ibx, y + 11.0f, ibx + 22.0f, y + 33.0f, HIT_INFO31, 700 + idx, 0, r, loc,
               T("r_details", loc));
    }
    // run-main：y+34..+70。右端＝[环 16] 状态字 + launch 12，右缘 387。
    {
        const std::string proj = R31RowName(r);
        const std::string state = T(R31KindWord(kind), loc);
        const float launchX = inR - 12.0f;
        float sx = launchX - 6.0f - TextWidth(state, loc, T_S10);
        // N1 循环 chip + N7 哨兵 chip：挂在状态字左侧，环/图标与项目名裁剪都要让位。
        float chipW = R31LoopChip(dl, sx - 10.0f, y + 51.0f, r, loc);
        if (chipW > 0.0f) chipW += 8.0f + R31DeadChip(dl, sx - 10.0f - chipW, y + 51.0f, r, loc);
        else chipW = R31DeadChip(dl, sx - 10.0f, y + 51.0f, r, loc);
        const float loopW = chipW;
        if (running) {
            R31Ring(dl, sx - 6.0f - 16.0f - loopW, y + 43.0f, tn);
        } else {
            I31(dl, R31KindIcon(kind), sx - 6.0f - 11.0f - loopW, y + 45.5f, 11.0f, kc);
        }
        DrawTextRun(dl, sx, TextMid(y + 51.0f, T_S10, loc), state, loc, kc, T_S10);
        I31(dl, I31_LAUNCH, launchX, y + 45.0f, 12.0f, kc);
        DrawTextRun(dl, bodyL, TextMid(y + 51.0f, T_S15B, loc),
                    ClipToWidth(proj, sx - 12.0f - loopW - bodyL, loc, T_S15B), loc, k31Fg, T_S15B, -0.3f);
    }
    // rprog：y+70..+74（x59..387）
    if (maxTurns > 0) {
        const float pw = inR - bodyL;
        dl->AddRectFilled(ImVec2(bodyL, y + 70.0f), ImVec2(inR, y + 74.0f),
                          IM_COL32(140, 162, 184, 26), 4.0f);
        dl->AddRect(ImVec2(bodyL + 0.25f, y + 70.25f), ImVec2(inR - 0.25f, y + 73.75f), k31Line,
                    4.0f, 0, 0.5f);
        float p = (float)r.turns / (float)maxTurns;
        if (p > 1.0f) p = 1.0f;
        // 可见下限：刚起跑的任务（3/331 轮 ≈ 0.9%）填充只有 3pt、流动条也被裁没了，
        // 整条看起来是空的。与 wait-meter 的 3% 下限同一精神：比例失真半格，换来「在跑」读得出。
        if (p > 0.0f && p < 0.03f) p = 0.03f;
        if (p > 0.0f) {
            dl->PushClipRect(ImVec2(bodyL, y + 70.0f), ImVec2(bodyL + pw * p, y + 74.0f), true);
            dl->AddRectFilled(ImVec2(bodyL, y + 70.0f), ImVec2(inR, y + 74.0f),
                              WithA(k31Green, 115), 4.0f);
            R31March(dl, bodyL, y + 70.0f, pw, 4.0f, tn);
            dl->PopClipRect();
        }
    }
    // run-labels：y+(81)。一行放完：左「第 N 轮 · 3.18M tokens」，右「今日最长 M 轮」
    // （整段文字下 1pt 点线）。两行并一行是为了卡高：130 → 107。
    {
        const float ly = y + 70.0f + (maxTurns > 0 ? 4.0f : 0.0f) + 7.0f;
        const float cy = ly + 7.5f;
        // 右侧按钮先摆：左侧用量要按它的左缘收口，不然德语长文案会顶上去。
        float leftLimit = inR;
        if (maxTurns > 0) {
            const std::string lab = RFmt(T("r_longest", loc), maxTurns);
            const float lw = TextWidth(lab, loc, T_S10);
            const float bx = inR - lw;
            DrawTextRun(dl, bx, TextMid(cy, T_S10, loc), lab, loc, k31Muted, T_S10);
            dl->AddLine(ImVec2(bx, ly + 15.0f), ImVec2(inR, ly + 15.0f), WithA(k31Faint, 140), 1.0f);
            AddHit(g_hits, bx - 3.0f, ly - 2.0f, inR + 3.0f, ly + 17.0f, HIT_EXPLAIN, 701, 0, loc,
                   lab, g_r31_explain ? 1 : 0);
            leftLimit = bx - 12.0f;
        }
        float cx = bodyL + R31FmtN(dl, bodyL, TextMid(cy, T_S10, loc), T("r_turn", loc),
                                   (long)r.turns, loc, T_S10, k31Muted, k31Sec, T_S10B);
        if (hasUsage) {
            // 用量接在轮次后面，同一条基线：中间一颗「·」隔开，读起来是一句。
            float ux = R31Mid(dl, cx + 6.0f, cy, "·", loc, WithA(k31Muted, 140), T_S10) + 6.0f;
            std::string u;
            if (r.has_tokens)
                u = RFmt(T("r_used_tokens", loc), R31Compact((double)r.tokens).c_str());
            if (r.has_credits) {
                if (!u.empty()) u += " · ";
                u += RFmt(T("r_used_credits", loc), R31Num(r.credits).c_str());
            }
            DrawTextRun(dl, ux, TextMid(cy, T_S10, loc),
                        ClipToWidth(u, leftLimit - ux, loc, T_S10), loc, k31Sec, T_S10);
        }
    }
    // 「⌄ N 条子对话」芯片行：紧接 run-labels
    if (!r.children.empty())
        R31SubChip(dl, bodyL, y + 70.0f + (maxTurns > 0 ? 4.0f : 0.0f) + 7.0f + 15.0f + 11.5f, r,
                   1840 + idx, loc);
    // run-usage 并入上一行（0.1.22）：用量与轮次同一条基线，不再单独占一行。
    float cy = y + 70.0f + (maxTurns > 0 ? 4.0f : 0.0f) + 7.0f + 15.0f +
               (r.children.empty() ? 0.0f : 19.0f);
    if (g_r31_explain) {
        cy += 8.0f;
        cy = R31DrawWrap(dl, T("r_turn_explain", loc), bodyL, cy, inR - bodyL, loc, T_S11, 17.6f,
                         k31Sec, 3);
    }
    if (beyond) {
        cy += 8.0f;
        cy = R31DrawWrap(dl, T("r_beyond", loc), bodyL, cy, inR - bodyL, loc, T_S11, 17.6f, k31Sec, 1);
    }
    return y + h;
}

// ── 总览页脚（793..850）：今日完成 + 一日时间轴 ─────────────────────────────
static float R31FootRoot(ImDrawList* dl, float x, float y, float w, int loc) {
    const float h = 57.0f;
    RHair(dl, x, y, x + w, k31Line);
    const std::vector<const UIRow*> all = R31Rows(g_r31_src, g_r31_query);
    int doneN = 0;
    for (const auto* r : all) if (GroupOf(r->state) == G_DONE) doneN++;
    float linkEnd = x + 125.0f;    // done-link 右缘（稿子 125；长语会更右，时间轴跟着让）
    {
        const float lx = x + 18.0f, cy = y + 29.0f;      // done-link 810..834
        I31(dl, I31_CHECK, lx, cy - 7.5f, 15.0f, k31Sec);
        int unseenN = 0;
        for (const auto* r : all) if (r->unseen) unseenN++;
        if (unseenN > 0)
            dl->AddCircleFilled(ImVec2(lx + 13.5f, cy - 6.0f), 3.0f, k31Blue);
        float tx = R31Mid(dl, lx + 22.0f, cy, T("r_done_today", loc), loc, k31Sec, T_S11);
        tx = R31Mid(dl, tx + 4.0f, cy, std::to_string(doneN), loc, k31Fg, T_S12B);
        // 箭头在稿子里钉在 x110；长语（de「Heute erledigt」）会把数字顶过 105，
        // 那时跟着数字走，不叠字。命中区照着实际内容收口。
        const float ax = std::fmax(x + 110.0f, tx + 5.0f);
        I31(dl, I31_RIGHT, ax, cy - 7.5f, 15.0f, k31Sec);
        linkEnd = std::fmax(x + 125.0f, ax + 15.0f);
        AddHit(g_hits, lx - 4.0f, y + 17.0f, linkEnd + 2.0f, y + 41.0f,
               HIT_HISTORY31, 1200, 0, loc,
               std::string(T("r_done_today", loc)) + " " + std::to_string(doneN), 0);
    }
    // 右端 Credits（Qoder 一路自记计数，>0 才画）；在就把时间轴右界让出来
    float creditsW = 0.0f;
    if (g_pd.credits > 0.0) {
        const std::string cr = R31Num(g_pd.credits) + " Credits";
        creditsW = TextWidth(cr, loc, T_S10);
        DrawTextRun(dl, x + w - 18.0f - creditsW, TextMid(y + 41.0f, T_S10, loc), cr, loc,
                    k31Muted, T_S10);
    }
    const float dl0 = std::fmax(x + 133.0f, linkEnd + 8.0f);
    const float dl1 = creditsW > 0.0f ? x + w - 18.0f - creditsW - 12.0f : x + 364.0f;
    if (dl1 - dl0 >= 60.0f && !all.empty()) {
        const float trackTop = y + 13.0f, trackH = 20.0f;    // 806..826
        double end = g_pd.now > 0 ? g_pd.now : (double)std::time(nullptr);
        double start = end;
        for (const auto* r : all) {
            const double t = r->at > 0.0 ? r->at : end - r->age;
            if (t < start) start = t;
        }
        if (end - start < 60.0) start = end - 3600.0;
        const float span = (float)(end - start);
        RHair(dl, dl0, trackTop + trackH - 1.0f, dl1, k31Line);
        for (const auto* r : all) {
            const double t = r->at > 0.0 ? r->at : end - r->age;
            float p = (float)((t - start) / (span > 1.0 ? span : 1.0));
            if (p < 0.005f) p = 0.005f;
            if (p > 0.995f) p = 0.995f;
            const int kind = R31KindOf(*r);
            float mh = 7.0f;                      // 完成 / 排队
            ImU32 mc = k31Faint;
            if (kind == 0) { mh = 13.0f; mc = k31Blue; }
            else if (kind == 1 || kind == 4) { mh = 17.0f; mc = k31Red; }
            else if (kind == 2) { mh = 19.0f; mc = k31Green; }
            const float mx = dl0 + p * (dl1 - dl0) - 1.0f;
            dl->AddRectFilled(ImVec2(mx, trackTop + trackH - mh), ImVec2(mx + 2.0f, trackTop + trackH),
                              mc, 1.0f);
        }
        int hh = 0, mm = 0;
        RTimeOfDay(start, &hh, &mm);
        char tb[8];
        snprintf(tb, sizeof tb, "%02d:%02d", hh, mm);
        RTimeOfDay(end, &hh, &mm);
        char te[8];
        snprintf(te, sizeof te, "%02d:%02d", hh, mm);
        DrawTextRun(dl, dl0, y + 36.0f, tb, loc, k31Muted, T_S8);
        const float ew = TextWidth(te, loc, T_S8);
        DrawTextRun(dl, dl1 - ew, y + 36.0f, te, loc, k31Muted, T_S8);
    }
    return y + h;
}

/// 会话的「初见序号」：第一次被面板看到时发一个递增号，之后只查不发。
/// 运行卡按它排（新任务从顶部插入一次），不再按「最后动静」排——3 秒一轮的重扫里
/// 谁有输出谁跳前排，卡的位置就一直在漂，双击的时候点错行（2026-10-28 产品反馈）。
static long R31SeenSeq(const std::string& key) {
    static std::map<std::string, long> seen;
    static long counter = 0;
    auto it = seen.find(key);
    if (it != seen.end()) return it->second;
    if (seen.size() > 8192) seen.clear();     // 天花板：清一次只乱一回，几年也遇不上
    const long v = ++counter;
    seen[key] = v;
    return v;
}

// ── 总览正文：固定搜索框 + 统一滚动的会话流（运行卡 + 待处理）──────────────
static float R31Queue(ImDrawList* dl, float x, float yTop, float w, int loc);
// 会话页顶部固定段：只放搜索框（展开时钉在列表上方，收字时不随滚动跑）。
// 运行卡和待处理队列一律进 R31SessionFlow 走同一个滚动容器——以前运行卡画在固定段，
// 5~7 个在跑会话就会把滚动区（上限 850 锁高）挤成几像素甚至负高度，滚轮整屏失效。
static float R31OverviewFixed(ImDrawList* dl, float x, float y, float w, int loc) {
    float cy = y + 162.0f;
    if (g_r31_search) {
        const float sx = x + 16.0f, sw = w - 32.0f, sh = 36.0f;
        const double tn = ImGui::GetTime();
        R31Glass(dl, sx, cy, sw, sh, 10.0f);
        I31(dl, I31_SEARCH, sx + 10.0f, cy + 10.0f, 16.0f, k31Muted);
        const bool focused = (g_r31_focus == 1);
        if (focused) {
            g_r31_field_rect[0] = sx; g_r31_field_rect[1] = cy;
            g_r31_field_rect[2] = sw; g_r31_field_rect[3] = sh;
            g_r31_field_rect_ok = true;
            g_r31_field_tag = 1;
            g_r31_field_ph = T("r_search_ph", loc);
        }
        const bool native = focused && ap_field_active();
        const float tw = sx + sw - 10.0f - (g_r31_query.empty() ? 0.0f : 26.0f) - (sx + 31.0f);
        if (native) {
            // 文字与光标归原生 NSTextField 画。
        } else if (g_r31_query.empty()) {
            DrawTextRun(dl, sx + 31.0f, TextMid(cy + 18.0f, T_S12, loc), T("r_search_ph", loc), loc,
                        k31Faint, T_S12);
            if (focused && std::fmod(tn, 1.06) < 0.53)
                dl->AddRectFilled(ImVec2(sx + 31.0f, cy + 8.0f), ImVec2(sx + 32.0f, cy + 28.0f),
                                  k31Fg);
        } else {
            const std::string shown = R31TailFit(g_r31_query, tw, loc, T_S12);
            const float drawn = DrawTextRun(dl, sx + 31.0f, TextMid(cy + 18.0f, T_S12, loc), shown,
                                            loc, k31Fg, T_S12);
            if (focused && std::fmod(tn, 1.06) < 0.53)
                dl->AddRectFilled(ImVec2(sx + 31.0f + drawn + 1.0f, cy + 8.0f),
                                  ImVec2(sx + 31.0f + drawn + 2.0f, cy + 28.0f), k31Fg);
        }
        AddHit(g_hits, sx, cy, sx + sw, cy + sh, HIT_SEARCHFIELD, 1301, 1, loc, T("r_search", loc), 0);
        if (!g_r31_query.empty()) {
            const float bx = sx + sw - 26.0f;
            I31(dl, I31_CLOSE, bx + 5.0f, cy + 12.5f, 11.0f, k31Faint);
            AddHit(g_hits, bx - 4.0f, cy + 6.0f, bx + 24.0f, cy + 30.0f, HIT_CLEARQ, 1300, 0, loc,
                   T("r_clear", loc), 0);
        }
        cy += sh + 12.0f;
    }
    return cy;
}

static void R31RunListData(std::vector<const UIRow*>& runs, int& maxTurns) {
    const std::vector<const UIRow*> all = R31Rows(g_r31_src, g_r31_query);
    for (const auto* r : all) {
        const int g = GroupOf(r->state);
        if (g == G_RUN || g == G_QUEUE) runs.push_back(r);
    }
    std::stable_sort(runs.begin(), runs.end(), [](const UIRow* a, const UIRow* b) {
        return R31SeenSeq(a->key) > R31SeenSeq(b->key);
    });
    int liveMax = 0;
    maxTurns = 0;
    for (const auto& row : g_pd.rows) {
        if (row.turns > liveMax) liveMax = row.turns;
        if (GroupOf(row.state) == G_DONE && row.turns > maxTurns) maxTurns = row.turns;
    }
    if (maxTurns <= 0) maxTurns = liveMax;
}

static float R31WaitHeader(ImDrawList* dl, float x, float y, float w, int loc,
                           const std::vector<const UIRow*>& waits) {
    const float hy = y;
    float hx = R31Mid(dl, x + 21.0f, hy + 8.5f, T("r_needs_you", loc), loc, k31Sec, T_S12B);
    if (!waits.empty()) {
        int n = 0;
        for (const auto* r : waits) if (!R31Suspect(*r)) n++;
        char cb[24];
        snprintf(cb, sizeof cb, "%d", n);
        const float cw2 = TextWidth(cb, loc, T_S11);
        const float bw = std::fmax(18.0f, cw2 + 10.0f);
        dl->AddRectFilled(ImVec2(hx + 5.0f, hy + 1.0f), ImVec2(hx + 5.0f + bw, hy + 17.0f),
                          k31Badge, 4.0f);
        DrawTextRun(dl, hx + 5.0f + (bw - cw2) * 0.5f, TextMid(hy + 9.0f, T_S11, loc), cb, loc,
                    k31Muted, T_S11);
    }
    DrawTextRight(dl, x + w - 21.0f, TextMid(hy + 8.5f, T_S10, loc), T("r_longest_first", loc),
                  loc, k31Muted, T_S10);
    return hy + 26.0f;
}

// 会话页滚动内容流（从 yTop 起画，调用方负责 PushClipRect(bodyTop..qBot)）：返回底沿 y。
static float R31SessionFlow(ImDrawList* dl, float x, float yTop, float w, int loc, double tn) {
    const std::vector<const UIRow*> all = R31Rows(g_r31_src, g_r31_query);
    if (all.empty()) {
        if (!g_r31_query.empty())
            return R31Empty(dl, x + 16.0f, yTop, w - 32.0f, 420.0f, T("r_search_none", loc),
                            T("r_search_none_hint", loc), T("r_show_all", loc), HIT_SHOWALL31, loc);
        return R31Empty(dl, x + 16.0f, yTop, w - 32.0f, 420.0f, T("r_no_sessions", loc),
                        T("r_no_sessions_hint", loc), nullptr, 0, loc);
    }
    std::vector<const UIRow*> runs;
    int maxTurns = 0;
    R31RunListData(runs, maxTurns);
    float cy = yTop;
    for (size_t i = 0; i < runs.size(); i++) {
        const UIRow& row = *runs[i];
        cy = R31RunCard(dl, x + 16.0f, cy, w - 32.0f, row, (int)i, maxTurns, loc, tn);
        if (!row.children.empty() && g_r31_subopen.count(row.key))
            cy = R31SubList(dl, x + 46.0f, cy + 2.0f, w - 62.0f, row, 1840 + (int)i, loc);
        cy += 10.0f;
    }
    const std::vector<const UIRow*> waits = R31Waits();
    cy = R31WaitHeader(dl, x, cy, w, loc, waits);
    return R31Queue(dl, x, cy, w, loc);
}

// 与 R31SessionFlow 逐行对应的自然内容高（纯函数，不读窗口当前高度，多语并排拍图也互不串）。
static float R31SessionFlowH(float w, int loc) {
    const std::vector<const UIRow*> all = R31Rows(g_r31_src, g_r31_query);
    if (all.empty()) return 420.0f;
    std::vector<const UIRow*> runs;
    int maxTurns = 0;
    R31RunListData(runs, maxTurns);
    float h = 0.0f;
    for (size_t i = 0; i < runs.size(); i++) {
        const UIRow& r = *runs[i];
        h += R31RunCardH(w - 32.0f, r, maxTurns, loc);
        if (!r.children.empty() && g_r31_subopen.count(r.key))
            h += 2.0f + 6.0f + (float)r.children.size() * 24.0f + 6.0f;
        h += 10.0f;
    }
    h += 26.0f;   // 「待处理」标题
    const std::vector<const UIRow*> waits = R31Waits();
    if (waits.empty()) return h + 1.0f + 180.0f;   // R31Queue cy0=yTop+1，R31Empty 高 180
    const size_t cap = (waits.size() > 8 && !g_r31_queue_all) ? 8 : waits.size();
    h += 1.0f;
    for (size_t i = 0; i < cap; i++) {
        h += 106.0f;
        const UIRow& r = *waits[i];
        if (!r.children.empty() && g_r31_subopen.count(r.key))
            h += 2.0f + 6.0f + (float)r.children.size() * 24.0f + 6.0f;
        h += (i + 1 < cap) ? 7.0f : 0.0f;
    }
    if (cap < waits.size()) h += 6.0f + 30.0f;
    return h + 2.0f;
}

/// 可滚动队列（.queue-list）：行 x17..399、gap 7、pad 1 1 2。
/// 超过 8 行只摆前 8 行 + 一颗「还有 N 条待处理」（点开全量）——首页是扫一眼的
/// 地方，不是清单；误触双击别的行比多滚几屏更伤（2026-10-28 产品反馈）。
/// 开关 g_r31_queue_all 在壳层（与其它 r31 状态同块）。
static float R31Queue(ImDrawList* dl, float x, float yTop, float w, int loc) {
    const std::vector<const UIRow*> all = R31Rows(g_r31_src, g_r31_query);
    if (all.empty()) return yTop + 1.0f;      // 整屏空态已由固定段画过
    const std::vector<const UIRow*> waits = R31Waits();
    double maxAge = 1.0;
    for (const auto* r : waits)
        if (r->age > maxAge) maxAge = r->age;
    float cy = yTop + 1.0f;
    if (waits.empty()) {
        const bool filtered = !g_r31_query.empty() || g_r31_src != "all";
        if (filtered)
            return R31Empty(dl, x + 17.0f, cy, w - 34.0f, 180.0f,
                            T("r_no_match", loc), T("r_try_other", loc),
                            T("r_show_all", loc), HIT_SHOWALL31, loc);
        // 队列空了不该是一块空白：给一个真落点——今天已经完成的那些会话。
        // 零完成时不画按钮（0 条的入口是噪声，页脚已经写了「今日完成 0」）。
        int doneN = 0;
        for (const auto* r : all) if (GroupOf(r->state) == G_DONE) doneN++;
        const std::string act = RFmt(T("r_view_done", loc), doneN);
        return R31Empty(dl, x + 17.0f, cy, w - 34.0f, 180.0f,
                        T("r_nothing", loc), T("r_try_other", loc),
                        doneN > 0 ? act.c_str() : nullptr, HIT_HISTORY31, loc);
    }
    const size_t cap = (waits.size() > 8 && !g_r31_queue_all) ? 8 : waits.size();
    for (size_t i = 0; i < cap; i++) {
        const UIRow& row = *waits[i];
        cy = R31WaitRow(dl, x + 17.0f, cy, w - 34.0f, row, (int)i, maxAge, loc);
        if (!row.children.empty() && g_r31_subopen.count(row.key))
            cy = R31SubList(dl, x + 44.0f, cy + 3.0f, w - 61.0f, row, 1850 + (int)i, loc);
        // gap 7 只作用在行与行之间，不垫在最后一行后（pad 1 1 2 由返回值补）
        cy += (i + 1 < cap) ? 7.0f : 0.0f;
    }
    if (cap < waits.size()) {
        const std::string lab = RFmt(T("more", loc), (int)(waits.size() - cap));
        const float ly2 = cy + 6.0f;
        const float lw2 = std::fmin(382.0f - 34.0f, 20.0f + TextWidth(lab, loc, T_S10) + 26.0f);
        const float lx2 = x + 17.0f + (w - 34.0f - lw2) * 0.5f;
        R31Glass(dl, lx2, ly2, lw2, 30.0f, 9.0f);
        const float tx2 = lx2 + (lw2 - TextWidth(lab, loc, T_S10) - 18.0f) * 0.5f;
        R31Mid(dl, tx2, ly2 + 15.0f, lab, loc, k31Sec, T_S10);
        I31(dl, I31_DOWN, tx2 + TextWidth(lab, loc, T_S10) + 7.0f, ly2 + 9.5f, 11.0f, k31Faint);
        AddHit(g_hits, lx2, ly2, lx2 + lw2, ly2 + 30.0f, HIT_QUEUEALL, 1900, 0, loc, lab, 0);
        cy = ly2 + 30.0f;
    }
    return cy + 2.0f;
}

// ── 额度格（用量卡 / 账户页共用）：高 88，stale 走灰数 + faint 条 ─────────────
static float R31QuotaCell(ImDrawList* dl, float x, float y, float w, const ap::QuotaWindow& q,
                          const char* labelKey, int loc, double now) {
    const bool stale = R31QuotaStale(q, now);
    // v7 紧凑：50px——标签/重置注记同行，大% 第二行，条贴底。状态处理一条不少。
    R31Mid(dl, x, y + 7.0f, T(labelKey, loc), loc, k31Sec, T_S10);
    {
        std::string note;
        if (stale) note = T("r_last_reading", loc);
        else if (q.resets_at > now)
            note = RFmt(T("r_after_reset", loc), Dur(q.resets_at - now, loc).c_str());
        if (!note.empty())
            DrawTextRight(dl, x + w, TextMid(y + 7.0f, T_S9, loc), note, loc, k31Muted, T_S9);
    }
    {
        char vb[16];
        snprintf(vb, sizeof vb, "%d", R31RemainPct(q));
        const float nw = TextWidth(vb, loc, T_N28, -0.6f);
        DrawTextRun(dl, x, TextMid(y + 20.0f, T_N28, loc), vb, loc, stale ? k31Muted : k31Fg,
                    T_N28, -0.6f);
        DrawTextRun(dl, x + nw + 2.0f, TextMid(y + 23.0f, T_S13B, loc), "%", loc, k31Muted,
                    T_S13B);
    }
    dl->AddRectFilled(ImVec2(x, y + 36.2f), ImVec2(x + w, y + 39.2f), k31Line, 3.0f);
    {
        float p = (float)R31RemainPct(q) / 100.0f;
        if (p > 1.0f) p = 1.0f;
        dl->AddRectFilled(ImVec2(x, y + 36.2f), ImVec2(x + w * p, y + 39.2f),
                          stale ? WithA(k31Faint, 115) : WithA(k31Blue, 230), 3.0f);
    }
    return y + 50.0f;
}

/// 余额格：与 R31QuotaCell 同高（88），但说的是「这一期还剩多少」而不是滚动窗口。
/// 有分母就画百分比 + 余/总；没分母（Codex 的 credits.balance）大数字直接是余量。
/// 底行只留一条真信息：旧读数 / 已用尽 / 到期时刻。
static float R31BalanceCell(ImDrawList* dl, float x, float y, float w, const ap::Balance& b,
                            int loc, double now) {
    const bool stale = R31BalanceStale(b, now);
    const int pct = R31BalancePct(b);
    // 余额是账：能写完整就写完整；token 数太长，仍走紧凑档。三位数以上不留小数。
    auto amt = [&](double v) {
        const double n = v >= 100.0 ? std::round(v) : v;
        return b.unit == "tokens" ? R31Compact(n) : R31Num(n);
    };
    std::string lab = T("r_remaining", loc);
    if (!b.label.empty()) lab += " · " + b.label;
    R31Mid(dl, x, y + 7.0f, ClipToWidth(lab, w * 0.5f, loc, T_S10), loc, k31Sec, T_S10);
    if (pct >= 0) {
        std::string abs = amt(b.remaining) + " / " + amt(b.total);
        if (!b.unit.empty()) abs += " " + b.unit;
        DrawTextRight(dl, x + w, TextMid(y + 7.0f, T_S9, loc),
                      ClipToWidth(abs, w * 0.48f, loc, T_S9), loc, k31Muted, T_S9);
    }
    if (pct >= 0) {
        char vb[16];
        snprintf(vb, sizeof vb, "%d", pct);
        const float nw = TextWidth(vb, loc, T_N28, -0.6f);
        DrawTextRun(dl, x, TextMid(y + 20.0f, T_N28, loc), vb, loc, stale ? k31Muted : k31Fg,
                    T_N28, -0.6f);
        DrawTextRun(dl, x + nw + 2.0f, TextMid(y + 23.0f, T_S13B, loc), "%", loc, k31Muted,
                    T_S13B);
    } else {
        // 大数字占半格宽：完整写法放不下时退一位紧凑档，别让它压到右边那格。
        std::string big = amt(b.remaining);
        const float unitW = b.unit.empty() ? 0.0f : TextWidth(b.unit, loc, T_S13B) + 5.0f;
        if (TextWidth(big, loc, T_N28, -0.6f) + unitW > w - 4.0f)
            big = R31Compact(b.remaining);
        DrawTextRun(dl, x, TextMid(y + 20.0f, T_N28, loc), big, loc, stale ? k31Muted : k31Fg,
                    T_N28, -0.6f);
        if (!b.unit.empty())
            DrawTextRun(dl, x + TextWidth(big, loc, T_N28, -0.6f) + 5.0f,
                        TextMid(y + 23.0f, T_S13B, loc), b.unit, loc, k31Muted, T_S13B);
    }
    dl->AddRectFilled(ImVec2(x, y + 36.2f), ImVec2(x + w, y + 39.2f), k31Line, 3.0f);
    if (pct > 0) {
        const float p = (float)pct / 100.0f;
        dl->AddRectFilled(ImVec2(x, y + 36.2f), ImVec2(x + w * p, y + 39.2f),
                          stale ? WithA(k31Faint, 115)
                                : (b.exceeded ? WithA(k31Red, 200) : WithA(k31Blue, 230)),
                          3.0f);
    } else if (b.exceeded) {
        // 余额耗尽：剩余 0% 也要有一条红条，不然空轨道看起来像「没读数」。
        dl->AddRectFilled(ImVec2(x, y + 36.2f), ImVec2(x + w, y + 39.2f),
                          WithA(k31Red, stale ? 150 : 210), 3.0f);
    }
    std::string left, right;
    bool leftRed = false;
    if (stale) {
        left = RFmt(T("r_last_read_at", loc), R31LimitStamp(b.seen_at).c_str());
        if (b.period_end > now)
            right = RFmt(T("r_ends_at", loc), R31LimitStamp(b.period_end).c_str());
        if (b.exceeded) right = T("r_used_up", loc);
    } else {
        if (b.exceeded) { left = T("r_used_up", loc); leftRed = true; }
        if (b.period_end > now) {
            const std::string e = RFmt(T("r_ends_at", loc), R31LimitStamp(b.period_end).c_str());
            if (left.empty()) left = e;
            else right = e;
        }
    }
    if (!left.empty())
        R31Mid(dl, x, y + 43.0f, left, loc, leftRed ? k31Red : k31Muted, T_S9);
    if (!right.empty())
        DrawTextRight(dl, x + w, TextMid(y + 43.0f, T_S9, loc), right, loc, k31Muted, T_S9);
    return y + 50.0f;
}

// ── 用量与额度（view 6）：整块正文滚动（162..809），页脚 41 ───────────────────
/// 与 scan.cpp 的 day_key 同一口径的 UI 侧副本（那边的在匿名 namespace，够不着）。
static long day_key_ui(std::time_t t) {
    std::tm tv;
    localtime_r(&t, &tv);
    return (long)tv.tm_year * 10000 + (long)(tv.tm_mon + 1) * 100 + (long)tv.tm_mday;
}
// ── v5 用量账本：一段（今天/昨天/本周/本月）的 tokens 与 Credits 各一本账 ──────
// 两本账各计小计，永不合加。行上的 ⌄ 展开四档明细；四档是日聚合里的现成列，
// 老行没有这四列就只说「只有合计」，不按总量编一个比例。
struct R31UseRow {
    std::string id;
    const Tool* tool = nullptr;
    long tokens = 0;
    double credits = 0;
    ap::UsageParts parts;
    bool has_parts = false;
    int credit_days = 0;
};
struct R31UseSeg {
    int seg = 0;
    long from_key = 0, to_key = 0;
    int elapsed_days = 0;
    long tokens = 0;
    double credits = 0;
    bool used_global_tk = false, used_global_cr = false;
    std::vector<R31UseRow> tk, cr;
};
/// 本地日历折日（中午起算，避开 DST 与 23/25 小时日）。
static long R31AddDays(long key, int delta) {
    std::tm tm{};
    // 与 scan.cpp 的 day_key 同一口径：键里的前四位是 tm_year（距 1900 的年数），
    // 不是公历年份；这里不能再减 1900，否则会折到负年份去。
    tm.tm_year = (int)(key / 10000);
    tm.tm_mon = (int)((key / 100) % 100) - 1;
    tm.tm_mday = (int)(key % 100) + delta;
    tm.tm_hour = 12;
    const std::time_t t = mktime(&tm);
    std::tm out{};
    localtime_r(&t, &out);
    return (long)out.tm_year * 10000 + (long)(out.tm_mon + 1) * 100 + out.tm_mday;
}
static std::string R31MMDD(long key) {
    char b[16];
    snprintf(b, sizeof b, "%02d-%02d", (int)((key / 100) % 100), (int)(key % 100));
    return b;
}
static std::string R31SegLabel(int seg, int loc) {
    static const char* k[6] = {"r_today", "r_useg_yest", "r_useg_week", "r_useg_month",
                               "r_useg_lastweek", "r_useg_year"};
    return T(k[seg < 0 ? 0 : seg > 5 ? 5 : seg], loc);
}
static R31UseSeg R31BuildUseSeg(int seg, bool one, const std::string& src) {
    R31UseSeg u;
    u.seg = seg;
    const double ws = g_pd.window_start > 0 ? g_pd.window_start
                      : (g_pd.now > 0 ? g_pd.now : (double)std::time(nullptr));
    const std::time_t t0 = (std::time_t)ws;
    std::tm tv{};
    localtime_r(&t0, &tv);
    tv.tm_hour = 0; tv.tm_min = 0; tv.tm_sec = 0;
    const long today = day_key_ui(t0);
    if (seg == 0) {
        u.from_key = u.to_key = today;
        u.elapsed_days = 1;
    } else if (seg == 1) {
        u.from_key = u.to_key = R31AddDays(today, -1);
        u.elapsed_days = 1;
    } else if (seg == 2) {
        std::tm m = tv;
        const int wd = m.tm_wday;
        m.tm_mday -= (wd == 0 ? 6 : wd - 1);
        const long mon = day_key_ui(mktime(&m));
        u.from_key = mon;
        u.to_key = today;
        int n = 1;
        for (long d = mon; d < today; ) {
            const long nd = R31AddDays(d, 1);
            if (nd <= d) break;
            d = nd;
            n++;
        }
        u.elapsed_days = n;
    } else if (seg == 3) {
        std::tm m = tv;
        m.tm_mday = 1;
        u.from_key = day_key_ui(mktime(&m));
        u.to_key = today;
        u.elapsed_days = tv.tm_mday;
    } else if (seg == 4) {
        // 上周：完整的前一个周一～周日（v7 六时段）
        std::tm m = tv;
        const int wd = m.tm_wday;
        m.tm_mday -= (wd == 0 ? 6 : wd - 1) + 7;
        const long mon = day_key_ui(mktime(&m));
        u.from_key = mon;
        u.to_key = R31AddDays(mon, 6);
        u.elapsed_days = 7;
    } else {
        // 本年：自元旦起（daily.txt 没有的天如实缺着，不回填——v7 口径「自首个记录」）
        std::tm m = tv;
        m.tm_mon = 0;
        m.tm_mday = 1;
        u.from_key = day_key_ui(mktime(&m));
        u.to_key = today;
        u.elapsed_days = tv.tm_yday + 1;
    }
    auto flush = [&](std::map<std::string, R31UseRow>& m, std::vector<R31UseRow>& out) {
        std::set<std::string> done;
        for (const Tool& t : g_pd.tools) {
            auto it = m.find(t.id);
            if (it == m.end()) continue;
            out.push_back(it->second);
            done.insert(t.id);
        }
        for (const auto& [id, r] : m)
            if (!done.count(id)) out.push_back(r);
    };
    if (seg == 0) {
        for (const Tool& t : g_pd.tools) {
            if (one && t.id != src) continue;
            if (!t.present()) continue;
            if (t.usage.total() > 0) {
                R31UseRow r;
                r.id = t.id;
                r.tool = &t;
                r.tokens = t.usage.total();
                r.parts = t.usage;
                // 四档有没有由数据说话：只记 Credits 的工具（Qoder）四档全零，
                // has_parts=true 会画出四个 0 的格子（11-13 用户实拍）。
                r.has_parts = r.parts.total() > 0;
                u.tk.push_back(r);
            }
            if (t.has_credits && t.credits > 0) {
                R31UseRow r;
                r.id = t.id;
                r.tool = &t;
                r.credits = t.credits;
                r.credit_days = 1;
                u.cr.push_back(r);
            }
        }
        if (u.tk.empty() && !one && g_pd.today_tokens > 0) {
            R31UseRow r;
            r.id = "*";
            r.tokens = g_pd.today_tokens;
            u.tk.push_back(r);
            u.used_global_tk = true;
        }
    } else {
        std::map<std::string, R31UseRow> tkm, crm;
        for (const auto& [d, m] : g_pd.agent_daily) {
            if (d < u.from_key || d > u.to_key) continue;
            for (const auto& [who, du] : m) {
                if (who == "*") continue;
                if (one && who != src) continue;
                if (du.tokens > 0) {
                    auto& r = tkm[who];
                    r.id = who;
                    r.tool = R31ToolOf(who);
                    r.tokens += du.tokens;
                    r.parts.input += du.parts.input;
                    r.parts.output += du.parts.output;
                    r.parts.cache_read += du.parts.cache_read;
                    r.parts.cache_write += du.parts.cache_write;
                }
                if (du.credits > 0) {
                    auto& r = crm[who];
                    r.id = who;
                    r.tool = R31ToolOf(who);
                    r.credits += du.credits;
                    r.credit_days++;
                }
            }
        }
        for (auto& [id, r] : tkm)
            r.has_parts = r.parts.total() > 0 && r.parts.total() == r.tokens;
        flush(tkm, u.tk);
        flush(crm, u.cr);
        bool recTk = false, recCr = false;
        long gTk = 0;
        double gCr = 0;
        for (const auto& [d, m] : g_pd.agent_daily) {
            if (d < u.from_key || d > u.to_key) continue;
            auto it = m.find("*");
            if (it == m.end()) continue;
            recTk = true;
            recCr = true;
            gTk += it->second.tokens;
            gCr += it->second.credits;
        }
        if (u.tk.empty() && !one) {
            u.used_global_tk = recTk;
            if (gTk > 0) {
                R31UseRow r;
                r.id = "*";
                r.tokens = gTk;
                u.tk.push_back(r);
            }
        }
        if (u.cr.empty() && !one) {
            u.used_global_cr = recCr;
            if (gCr > 0) {
                R31UseRow r;
                r.id = "*";
                r.credits = gCr;
                u.cr.push_back(r);
            }
        }
    }
    for (const auto& r : u.tk) u.tokens += r.tokens;
    for (const auto& r : u.cr) u.credits += r.credits;
    return u;
}

enum { R31_SLOT_BAR = 0, R31_SLOT_EMPTY = 1, R31_SLOT_ZERO = 2 };
struct R31ChartSlot {
    double value = 0;
    int kind = R31_SLOT_EMPTY;
    std::string label;
    bool today = false;
};
struct R31Chart {
    std::string title;
    std::vector<R31ChartSlot> slots;
    double peak = 0;
    bool has_peak = false;
    int peak_hour = -1;
    long peak_day = 0;
    bool no_hours = false;
};
/// 柱图跟时段换粒度：今天/昨天 24 小时槽，周/月逐日槽。空槽＝该格没有记录，
/// 零槽＝有记录但为 0；周图只摆周一到今天，月图只摆一号到今天，不铺未来空槽。
static R31Chart R31BuildChart(const R31UseSeg& u, int unit, bool one, const std::string& src,
                              int loc) {
    R31Chart ch;
    const bool global = unit == 0 ? u.used_global_tk : u.used_global_cr;
    // 这一档量纲整段一条记录都没有（例如 Qoder 只有 Credits）：槽位是「无记录」，
    // 不能拿一排 0 线冒充「记录了 0」。
    const bool noData = unit == 0 ? u.tokens <= 0 : u.credits <= 0;
    if (u.seg <= 1) {
        ch.title = T(u.seg == 0 ? "r_chart_today_hours" : "r_chart_yday_hours", loc);
        const bool yday = u.seg == 1;
        int curH = 23;
        if (!yday) {
            std::tm tn{};
            const std::time_t tnn = (std::time_t)(g_pd.now > 0 ? g_pd.now : std::time(nullptr));
            localtime_r(&tnn, &tn);
            curH = tn.tm_hour;
        }
        double sum = 0.0;
        ch.slots.resize(24);
        for (int h = 0; h < 24; h++) {
            double v = 0.0;
            if (!global) {
                for (const Tool& t : g_pd.tools) {
                    if (one && t.id != src) continue;
                    if (unit == 0) v += (double)(yday ? t.yday_hourly[h] : t.hourly[h]);
                    else v += (yday ? t.yday_credits_hourly[h] : t.credits_hourly[h]);
                }
            }
            sum += v;
            R31ChartSlot s;
            s.value = v;
            s.today = (u.seg == 0);
            if (noData || (u.seg == 0 && h > curH)) s.kind = R31_SLOT_EMPTY;
            else s.kind = v > 0 ? R31_SLOT_BAR : R31_SLOT_ZERO;
            if (h % 6 == 0 || h == 23) {
                char b[8];
                snprintf(b, sizeof b, "%02d", h);
                s.label = b;
            }
            if (s.kind == R31_SLOT_BAR && (!ch.has_peak || v > ch.peak)) {
                ch.peak = v;
                ch.has_peak = true;
                ch.peak_hour = h;
            }
            ch.slots[h] = s;
        }
        const double total = unit == 0 ? (double)u.tokens : u.credits;
        if (total > 0 && sum <= 0.0) ch.no_hours = true;
    } else {
        std::vector<long> keys;
        for (long d = u.from_key; d <= u.to_key && keys.size() < 400; ) {
            keys.push_back(d);
            if (d == u.to_key) break;
            const long nd = R31AddDays(d, 1);
            if (nd <= d) break;
            d = nd;
        }
        ch.slots.resize(keys.size());
        for (size_t i = 0; i < keys.size(); i++) {
            const long day = keys[i];
            bool recorded = false;
            double v = 0.0;
            if (global) {
                auto it = g_pd.agent_daily.find(day);
                if (it != g_pd.agent_daily.end()) {
                    auto g = it->second.find("*");
                    if (g != it->second.end()) {
                        recorded = true;
                        v = unit == 0 ? (double)g->second.tokens : g->second.credits;
                    }
                }
            } else {
                auto it = g_pd.agent_daily.find(day);
                if (it != g_pd.agent_daily.end()) {
                    for (const auto& [who, du] : it->second) {
                        if (who == "*") continue;
                        if (one && who != src) continue;
                        recorded = true;
                        v += unit == 0 ? (double)du.tokens : du.credits;
                    }
                }
            }
            R31ChartSlot s;
            s.value = v;
            s.today = (day == day_key_ui((std::time_t)g_pd.window_start));
            s.kind = noData || !recorded ? R31_SLOT_EMPTY
                                         : (v > 0 ? R31_SLOT_BAR : R31_SLOT_ZERO);
            const int dd = (int)(day % 100);
            bool show = false;
            if (u.seg == 2) show = true;
            else {
                const int step = keys.size() > 20 ? 5 : 3;
                show = (i % (size_t)step == 0) || (i + 1 == keys.size());
            }
            if (show) {
                char b[8];
                snprintf(b, sizeof b, "%02d", dd);
                s.label = b;
            }
            if (s.kind == R31_SLOT_BAR && (!ch.has_peak || v > ch.peak)) {
                ch.peak = v;
                ch.has_peak = true;
                ch.peak_day = day;
            }
            ch.slots[i] = s;
        }
        ch.title = u.seg == 2 ? RFmt(T("r_chart_week_days", loc), (int)keys.size())
                              : T("r_chart_month_days", loc);
    }
    return ch;
}

/// 火花线 y：值域压到 [0,sh]，上大下小。
static float sy0k(float sh, double v, double lo, double hi) {
    const double t = (hi - lo) > 1e-9 ? (v - lo) / (hi - lo) : 0.5;
    return sh - (float)t * sh;
}
struct R31ModelSlice {
    std::vector<ap::ModelUse> rows;
    int days = 0;
};

static R31ModelSlice R31ModelsFor(const R31UseSeg& seg, const R31UseRow& row) {
    R31ModelSlice out;
    std::map<std::string, ap::ModelUse> sums;
    auto add = [&](const ap::ModelUse& m) {
        if (m.name.empty() || (m.tokens <= 0 && m.credits <= 0)) return;
        auto it = sums.find(m.name);
        if (it == sums.end()) { sums[m.name] = m; return; }
        auto& v = it->second;
        v.tokens += m.tokens;
        v.credits += m.credits;
        v.sessions += m.sessions;
        v.parts.input += m.parts.input;
        v.parts.output += m.parts.output;
        v.parts.cache_read += m.parts.cache_read;
        v.parts.cache_write += m.parts.cache_write;
        v.has_parts = v.has_parts && m.has_parts;
    };
    if (seg.seg == 0 && row.tool) {
        for (const auto& m : row.tool->models) add(m);
        out.days = sums.empty() ? 0 : 1;
    } else {
        for (const auto& [day, tools] : g_pd.model_daily) {
            if (day < seg.from_key || day > seg.to_key) continue;
            auto it = tools.find(row.id);
            if (it == tools.end()) continue;
            bool recorded = false;
            for (const auto& [name, m] : it->second) {
                add(m);
                recorded = recorded || m.tokens > 0 || m.credits > 0;
            }
            if (recorded) out.days++;
        }
    }
    for (auto& [name, m] : sums) {
        m.has_parts = m.has_parts && m.parts.total() == m.tokens;
        out.rows.push_back(m);
    }
    auto hit = [](const ap::ModelUse& m) {
        const long den = m.parts.input + m.parts.cache_read;
        return m.has_parts && den > 0 ? (double)m.parts.cache_read / den : -1.0;
    };
    std::stable_sort(out.rows.begin(), out.rows.end(), [&](const auto& a, const auto& b) {
        if (g_r31_msort == 2) return a.name < b.name;
        if (g_r31_msort == 1 && hit(a) != hit(b)) return hit(a) > hit(b);
        if (a.tokens != b.tokens) return a.tokens > b.tokens;
        if (a.credits != b.credits) return a.credits > b.credits;
        return a.name < b.name;
    });
    return out;
}

static void R31UsageSurface(ImDrawList* dl, float x, float y, float w, float h, ImU32 accent) {
    dl->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), IM_COL32(29, 37, 47, 245), 13.0f);
    dl->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), WithA(accent, 9), 13.0f);
    dl->AddRect(ImVec2(x + 0.5f, y + 0.5f), ImVec2(x + w - 0.5f, y + h - 0.5f),
                WithA(accent, 55), 13.0f);
}

static float R31PartsGrid(ImDrawList* dl, float x, float y, float w,
                           const ap::UsageParts& parts, ImU32 accent, int loc) {
    const char* keys[] = {"r_input", "r_output", "r_cache_read", "r_cache_write"};
    const int icons[] = {I31_DOWN, I31_UP, I31_COPY, I31_LAYERS};
    const long values[] = {parts.input, parts.output, parts.cache_read, parts.cache_write};
    const float cw = (w - 12.0f) / 2.0f;
    for (int i = 0; i < 4; i++) {
        const float cx = x + (i % 2) * (cw + 12.0f), cy = y + (i / 2) * 58.0f;
        dl->AddCircleFilled(ImVec2(cx + 13.0f, cy + 24.0f), 13.0f, WithA(accent, 24));
        I31(dl, icons[i], cx + 6.0f, cy + 17.0f, 14.0f, accent);
        R31Mid(dl, cx + 35.0f, cy + 12.0f,
               ClipToWidth(T(keys[i], loc), cw - 35.0f, loc, T_S11), loc, k31Sec, T_S11);
        R31Mid(dl, cx + 35.0f, cy + 35.0f, R31Compact((double)values[i]), loc, k31Fg, T_N20);
    }
    return y + 116.0f;
}

static float R31ToolUsageCard(ImDrawList* dl, float x, float y, float w, int loc,
                               const R31UseSeg& seg, const R31UseRow& r, int index) {
    const ImU32 accent = r.tool ? r.tool->hue : k31Blue;
    const R31ModelSlice models = R31ModelsFor(seg, r);
    const std::string key = std::to_string(seg.seg) + ":tool:" + r.id;
    const bool expandable = r.has_parts || !models.rows.empty();
    const bool open = expandable && g_r31_useg_open.count(key);
    const bool both = r.tokens > 0 && r.credits > 0;
    const float headerH = both ? 118.0f : 96.0f;
    float height = headerH;
    if (open) {
        if (r.has_parts) height += 124.0f;
        if (!models.rows.empty()) {
            height += 36.0f + (models.rows.size() > 1 ? 34.0f : 0.0f);
            if (seg.seg != 0) height += 22.0f;
            for (const auto& m : models.rows) {
                height += 62.0f;
                const std::string mk = key + ":" + m.name;
                if (g_r31_mexp.count(mk)) {
                    if (m.has_parts) height += 116.0f;
                    if (seg.seg == 0 && m.sessions > 0) height += 26.0f;
                }
            }
        }
        height += 10.0f;
    }
    R31UsageSurface(dl, x, y, w, height, accent);
    if (r.tool) Brand31(dl, x + 16.0f, y + 15.0f, 24.0f, r.id, loc);
    else I31(dl, I31_LAYERS, x + 18.0f, y + 19.0f, 18.0f, accent);
    const std::string name = r.tool ? R31Agent(r.id, loc) : T("r_all_tools", loc);
    R31Mid(dl, x + 50.0f, y + 27.0f, name, loc, k31Fg, T_S14B);
    if (expandable) {
        // 展开态手绘上收 chevron：I31_DOWN/UP 是四档「输入/输出」的桶图标，角标再用
        // 同形混淆（11-13 用户实拍：展开卡角上的 ↓ 和输入格的 ↓ 撞形）。收起态仍是 ›。
        if (open) {
            // 展开态＝向下 chevron（v）：稿子的口径「展开向下、收起向右」。
            const float ccx = x + w - 26.0f, ccy = y + 27.0f;
            dl->AddLine(ImVec2(ccx - 5.0f, ccy - 3.0f), ImVec2(ccx, ccy + 3.0f), k31Sec, 1.8f);
            dl->AddLine(ImVec2(ccx, ccy + 3.0f), ImVec2(ccx + 5.0f, ccy - 3.0f), k31Sec, 1.8f);
        } else {
            I31(dl, I31_RIGHT, x + w - 29.0f, y + 20.0f, 14.0f, k31Sec);
        }
        AddHit(g_hits, x, y, x + w, y + headerH, HIT_USEGROW, 2400 + index, 0, loc, name, open);
        g_hits.back().key = key;
    }
    const std::string value = r.tokens > 0 ? R31Compact((double)r.tokens) : R31Num(r.credits);
    const float end = R31Mid(dl, x + 16.0f, y + 67.0f, value, loc, k31Fg, T_N28);
    R31Mid(dl, end + 8.0f, y + 72.0f, r.tokens > 0 ? "tokens" : "Credits", loc, k31Sec, T_S11);
    const long den = r.parts.input + r.parts.cache_read;
    if (r.has_parts && den > 0) {
        const float cx = x + w - 74.0f, cy = y + 65.0f;
        const float frac = (float)((double)r.parts.cache_read / den);
        dl->AddCircle(ImVec2(cx, cy), 13.0f, WithA(accent, 30), 40, 3.0f);
        if (frac > 0) {
            dl->PathArcTo(ImVec2(cx, cy), 13.0f, -1.5707963f, -1.5707963f + 6.2831853f * frac, 40);
            dl->PathStroke(accent, 0, 3.0f);
        }
        R31Mid(dl, cx + 21.0f, cy, std::to_string((int)std::lround(frac * 100)) + "%", loc,
               k31Fg, T_S12B);
        DrawTextRight(dl, x + w - 16.0f, TextMid(y + 86.0f, T_S10B, loc), T("r_cell_hit", loc),
                      loc, k31Sec, T_S10B);
    }
    if (both)
        R31Mid(dl, x + 16.0f, y + 100.0f, R31Num(r.credits) + " Credits", loc, k31Sec, T_S12B);
    if (!open) return y + height;
    float cy = y + headerH;
    if (r.has_parts) cy = R31PartsGrid(dl, x + 16.0f, cy + 4.0f, w - 32.0f, r.parts, accent, loc) + 4.0f;
    if (!models.rows.empty()) {
        R31Mid(dl, x + 16.0f, cy + 18.0f, T("r_by_model", loc), loc, k31Fg, T_S12B);
        DrawTextRight(dl, x + w - 16.0f, TextMid(cy + 18.0f, T_S11, loc),
                      std::to_string(models.rows.size()), loc, k31Sec, T_S11);
        cy += 36.0f;
        if (models.rows.size() > 1) {
            const char* keys[] = {"r_models_sort_tk", "r_models_sort_hit", "r_models_sort_name"};
            float sx = x + 16.0f;
            const float cw = (w - 40.0f) / 3.0f;
            for (int i = 0; i < 3; i++) {
                const bool on = g_r31_msort == i;
                dl->AddRectFilled(ImVec2(sx, cy), ImVec2(sx + cw, cy + 27.0f),
                                  on ? WithA(accent, 30) : k31Badge, 6.0f);
                const std::string label = T(keys[i], loc);
                R31Mid(dl, sx + (cw - TextWidth(label, loc, T_S10B)) / 2, cy + 13.5f,
                       label, loc, on ? k31Fg : k31Sec, T_S10B);
                AddHit(g_hits, sx, cy, sx + cw, cy + 27.0f, HIT_MSORT, 2650 + index * 3 + i,
                       i, loc, label, on);
                sx += cw + 4.0f;
            }
            cy += 34.0f;
        }
        if (seg.seg != 0) {
            R31Mid(dl, x + 16.0f, cy + 10.0f, RFmt(T("r_model_days", loc), models.days),
                   loc, k31Sec, T_S11);
            cy += 22.0f;
        }
        for (size_t i = 0; i < models.rows.size(); i++) {
            const auto& m = models.rows[i];
            const std::string mk = key + ":" + m.name;
            const bool details = m.has_parts || (seg.seg == 0 && m.sessions > 0);
            const bool expanded = details && g_r31_mexp.count(mk);
            dl->AddRectFilled(ImVec2(x + 10.0f, cy), ImVec2(x + w - 10.0f, cy + 57.0f),
                              k31Badge, 7.0f);
            R31Mid(dl, x + 20.0f, cy + 16.0f,
                   ClipToWidth(m.name, w - 62.0f, loc, T_S11B), loc, k31Fg, T_S11B);
            std::string amount;
            if (m.tokens > 0) amount = R31Compact((double)m.tokens) + " tokens";
            if (m.credits > 0) amount += (amount.empty() ? "" : "   ·   ") + R31Num(m.credits) + " Credits";
            R31Mid(dl, x + 20.0f, cy + 39.0f, amount, loc, k31Sec, T_S11);
            if (details) {
                I31(dl, expanded ? I31_DOWN : I31_RIGHT, x + w - 33.0f, cy + 10.0f, 12.0f, k31Sec);
                AddHit(g_hits, x + 10.0f, cy, x + w - 10.0f, cy + 57.0f, HIT_MEXP,
                       2700 + index, (int)i, loc, m.name, expanded);
                g_hits.back().key = mk;
            }
            cy += 62.0f;
            if (expanded) {
                if (m.has_parts) cy = R31PartsGrid(dl, x + 16.0f, cy, w - 32.0f, m.parts, accent, loc);
                if (seg.seg == 0 && m.sessions > 0) {
                    R31Mid(dl, x + 20.0f, cy + 13.0f,
                           std::string(T("r_models_sess", loc)) + "  " + std::to_string(m.sessions),
                           loc, k31Sec, T_S11);
                    cy += 26.0f;
                }
            }
        }
    }
    return y + height;
}

static float R31QuotaCard(ImDrawList* dl, float x, float y, float w, const Tool& t,
                           int loc, double now, int index, bool link) {
    const ap::Balance balance = R31BalanceOf(t);
    struct Reading {
        std::string label, value, unit, note;
        int percent = -1;
        bool stale = false;
        std::string key, basis;                              // 非空 key = 可展开核对
        std::vector<std::pair<std::string, std::string>> detail;
        ImU32 hue = 0;      // 非 0＝这格属于哪个时间窗（见 k31Win5h/k31WinWeek）；0＝沿用品牌色
    };
    std::vector<Reading> readings;
    auto window = [&](const ap::QuotaWindow& q, const std::string& label, ImU32 hue,
                      bool precise = false) {
        if (!q.known) return;
        const bool stale = t.quota.read_failed || R31QuotaStale(q, now);
        std::string note;
        if (stale) {
            note = T("r_stale", loc);
            if (q.seen_at > 0) note += " · " + R31LimitStamp(q.seen_at);
        } else if (q.resets_at > now) note = RFmt(T("r_after_reset", loc), Dur(q.resets_at - now, loc).c_str());
        char amount[32];
        if (precise) snprintf(amount, sizeof amount, "%.1f%%", std::clamp(1.0 - q.used, 0.0, 1.0) * 100.0);
        else snprintf(amount, sizeof amount, "%d%%", R31RemainPct(q));
        Reading out;
        out.label = label; out.value = amount; out.note = note;
        out.percent = R31RemainPct(q); out.stale = stale; out.hue = hue;
        readings.push_back(std::move(out));
    };
    // 池 × 窗（Antigravity 汇总接口）接管额度这一屏： five/week 两格是它汇总出来的最紧值，
    // 再单独摆一遍就成了同一个数出现两次。
    if (!t.quota.pool_windows.empty()) {
        for (size_t pi = 0; pi < t.quota.pool_windows.size(); ++pi) {
            const ap::Quota::PoolWindow& pw = t.quota.pool_windows[pi];
            if (!pw.reading.known) continue;              // 没读数：没有数字可画，不编
            Reading out;
            // 窗口词沿用全app已有的两个说法（周余额／5 小时剩余）；端点哪天给出没见过的
            // 窗名就照原样念，不拿猜测冒充翻译。
            const std::string win = pw.window == "weekly" ? T("r_week", loc)
                                    : pw.window == "5h" ? T("r_5h", loc) : pw.window;
            out.label = (pw.group.empty() ? pw.bucket : pw.group) + " · " + win;
            char amt[32];
            snprintf(amt, sizeof amt, "%.1f%%", std::clamp(1.0 - pw.reading.used, 0.0, 1.0) * 100.0);
            out.value = amt;
            out.percent = R31RemainPct(pw.reading);
            out.hue = pw.window == "weekly" ? k31WinWeek : pw.window == "5h" ? k31Win5h : 0;
            out.stale = t.quota.read_failed || R31QuotaStale(pw.reading, now);
            if (out.stale) {
                out.note = T("r_stale", loc);
                if (pw.reading.seen_at > 0) out.note += " · " + R31LimitStamp(pw.reading.seen_at);
            } else if (pw.reading.resets_at > now) {
                out.note = RFmt(T("r_after_reset", loc), Dur(pw.reading.resets_at - now, loc).c_str());
            }   // 没给 resetTime 的窗（实测第三方 5 小时窗就是这样）不编到期，只报余量
            // 明细只在 5 小时行出现：逐条配置的 quotaInfo 没有周窗，pool_window_configs
            // 对周窗直接返回空，挂在周行上就成了拿 5 小时的数冒充周额度。
            const std::vector<size_t> members = ap::pool_window_configs(t.quota, pi);
            if (members.size() > 1) {
                out.key = t.id + ":quota:sum:" + pw.bucket;
                out.basis = RFmt(T("r_pool_summary_basis", loc), (int)members.size());
                for (size_t i : members) {
                    const ap::Quota::ModelWindow& m = t.quota.model_windows[i];
                    std::string v = T("r_pool_no_reading", loc);
                    if (m.window.known) {
                        snprintf(amt, sizeof amt, "%.1f%%",
                                 std::clamp(1.0 - m.window.used, 0.0, 1.0) * 100.0);
                        v = amt;
                        if (m.window.resets_at > 0 &&
                            (long long)m.window.resets_at != (long long)pw.reading.resets_at)
                            v += " · " + R31LimitStamp(m.window.resets_at);
                    }
                    out.detail.push_back({m.model, v});
                }
            } else {
                // 周行挂不上逐条读数，但「这格数字管哪些模型」必须答得出，否则组名那种粗标签
                //（实测写着 Claude and GPT models，而这一路一个 GPT 配置都没有）就只能让人猜。
                // 成员名取自端点写在这一组描述里的原文，与时间窗无关，所以周行用得上。
                const std::vector<std::string> names = ap::pool_models(t.quota, pi);
                if (!names.empty()) {
                    out.key = t.id + ":quota:pool:" + pw.bucket;
                    out.basis = T("r_pool_scope_basis", loc);
                    for (const std::string& n : names)
                        out.detail.push_back({n, T("r_pool_names_only", loc)});
                }
            }
            readings.push_back(std::move(out));
        }
    } else {
    window(t.quota.five, T("r_5h", loc), k31Win5h);
    window(t.quota.week, T("r_week", loc), k31WinWeek);
    // clientModelConfigs 是「基模型 × 推理档位」的目录，一份额度会逐条重复报同一个读数
    //（12-18 用户实拍：19 条各显 98.9%，看着像 19 份独立余额）。归组见 quota_display_rows：
    // 只合并显示、不合并数据，同组读数不一致就分行，展开可逐条核对，不取平均。
    const std::vector<ap::QuotaRow> prows = ap::quota_display_rows(t.quota);
    if (getenv("AGENTPING_USAGE_AUDIT")) {   // 归组对不对只能看这一趟真拿到的原始读数
        std::string dump = "src=" + t.id;
        for (const ap::QuotaRow& r : prows) {
            dump += " [" + r.gid + " known=" + std::to_string(r.known) + " m=" +
                    std::to_string(r.members.size()) + " g=" + std::to_string(r.group.size()) +
                    " d=" + std::to_string(r.distinct) + " reset=" + std::to_string(r.resets);
            for (size_t i : r.group)
                dump += " " + std::to_string((long long)t.quota.model_windows[i].window.resets_at);
            dump += "]";
        }
        static std::string seen;
        if (dump != seen) { seen = dump; printf("[quota-rows] %s\n", dump.c_str()); fflush(stdout); }
    }
    for (const ap::QuotaRow& row : prows) {
        if (!row.known) continue;                       // 整组没有读数：没有数字可画，不编
        const ap::QuotaWindow& q = t.quota.model_windows[row.members.front()].window;
        const bool pooled = !row.pool.empty();
        const bool multi = row.group.size() > 1;
        int missing = 0;
        for (size_t i : row.group) if (!t.quota.model_windows[i].window.known) ++missing;
        Reading out;
        out.label = pooled ? (row.pool == "gemini" ? T("r_pool_gemini", loc) : row.pool)
                      : !row.family.empty() ? row.family : row.model;
        char amount[32];
        snprintf(amount, sizeof amount, "%.1f%%", std::clamp(1.0 - q.used, 0.0, 1.0) * 100.0);
        out.value = amount;
        out.percent = R31RemainPct(q);
        out.hue = k31Win5h;     // quotaInfo 逐条只报 5 小时窗，周窗不在这里（见 pool_window_configs）
        out.stale = t.quota.read_failed || R31QuotaStale(q, now);
        std::vector<std::string> notes;
        if (out.stale) {
            std::string s = T("r_stale", loc);
            if (q.seen_at > 0) s += " · " + R31LimitStamp(q.seen_at);
            notes.push_back(s);
        } else if (q.resets_at > now) {
            notes.push_back(RFmt(T("r_after_reset", loc), Dur(q.resets_at - now, loc).c_str()));
        }
        if (multi) notes.push_back(RFmt(T(pooled ? "r_pool_covers" : "r_pool_tiers", loc), (int)row.group.size()));
        if (row.distinct > 1) notes.push_back(T("r_pool_split", loc));
        if (missing > 0) notes.push_back(RFmt(T("r_pool_missing", loc), missing));
        for (const std::string& n : notes) { if (!out.note.empty()) out.note += " · "; out.note += n; }
        if (multi) {
            int ordinal = 0;
            for (const ap::QuotaRow& r : prows) { if (&r == &row) break; if (r.gid == row.gid) ++ordinal; }
            out.key = t.id + ":quota:" + row.gid + ":" + std::to_string(ordinal);
            if (pooled) out.basis = row.pool == "gemini" ? T("r_pool_gemini_basis", loc) : "";
            else if (!row.family.empty()) out.basis = T("r_pool_tier_basis", loc);
            for (size_t i : row.group) {
                const ap::Quota::ModelWindow& m = t.quota.model_windows[i];
                std::string v = T("r_pool_no_reading", loc);
                if (m.window.known) {
                    snprintf(amount, sizeof amount, "%.1f%%",
                             std::clamp(1.0 - m.window.used, 0.0, 1.0) * 100.0);
                    v = amount;
                    if (m.window.resets_at > 0 && (long long)m.window.resets_at != row.resets)
                        v += " · " + R31LimitStamp(m.window.resets_at);
                }
                out.detail.push_back({m.model, v});
            }
        }
        readings.push_back(std::move(out));
    }
    }
    if (t.quota.blocked_models >= 0) {
        const bool stale = t.quota.read_failed || t.quota.availability_seen_at <= 0 ||
                           now - t.quota.availability_seen_at > 600.0;
        std::string value = t.quota.blocked_models == 0 ? T("r_limit_not_reached", loc) :
                            RFmt(T("r_modes_limited", loc), t.quota.blocked_models);
        // 「具体余量未知」只在没有数值读数时才是真话：用量限额页读到了 5 小时/周/AI 点数，
        // 这一行就只剩日志里的模式可用性，不再补那句自相矛盾的注。
        const bool numbers = t.quota.five.known || t.quota.week.known || balance.known ||
                             t.quota.credits_known || !t.quota.model_windows.empty();
        std::string note = numbers ? std::string() : std::string(T("r_limit_only", loc));
        if (stale) {
            if (!note.empty()) note += " · ";
            note += T("r_stale", loc);
            if (t.quota.availability_seen_at > 0) note += " · " + R31LimitStamp(t.quota.availability_seen_at);
        }
        readings.push_back({T("r_quota_status", loc), value, "", note, -1, stale});
    }
    if (balance.known) {
        const bool stale = R31BalanceStale(balance, now);
        std::string note;
        if (balance.exceeded) note = T("r_used_up", loc);
        if (stale) {
            if (!note.empty()) note += " · ";
            note += T("r_stale", loc);
            if (balance.seen_at > 0) note += " · " + R31LimitStamp(balance.seen_at);
        } else if (balance.period_end > now) {
            if (!note.empty()) note += " · ";
            note += RFmt(T("r_ends_at", loc), R31LimitStamp(balance.period_end).c_str());
        }
        const auto balAmt = [&](double v) {
            const double n = v >= 100.0 ? std::round(v) : v;
            return balance.unit == "tokens" ? R31Compact(n) : R31Num(n);
        };
        std::string value = balAmt(balance.remaining);
        if (balance.total > 0) value += " / " + balAmt(balance.total);
        std::string label = T("r_remaining", loc);
        if (!balance.label.empty()) label += " · " + balance.label;
        readings.push_back({label, value, balance.unit, note, R31BalancePct(balance), stale});
    }
    if (readings.empty()) {
        // 未接线卡（v8 补）：今天在跑但本机没有它的额度读数——虚线轨道 + 说明，不编数。
        const float height = 92.0f;
        R31UsageSurface(dl, x, y, w, height, t.hue);
        Brand31(dl, x + 16.0f, y + 14.0f, 22.0f, t.id, loc);
        R31Mid(dl, x + 48.0f, y + 25.0f, R31Agent(t.id, loc), loc, k31Fg, T_S13B);
        const bool claudeGap = (t.id == "claude");
        R31Mid(dl, x + 16.0f, y + 52.0f, T("r_unwired", loc), loc, k31Blue, T_S11);
        DrawTextRun(dl, x + 16.0f + TextWidth(T("r_unwired", loc), loc, T_S11) + 10.0f,
                    TextMid(y + 52.0f, T_S11, loc),
                    T(claudeGap ? "r_hook_hint" : "r_no_reading", loc), loc, k31Muted, T_S11);
        dl->AddRect(ImVec2(x + 16.0f, y + 70.0f), ImVec2(x + w - 16.0f, y + 75.0f), k31Line, 2.5f);
        if (link) {
            I31(dl, I31_RIGHT, x + w - 28.0f, y + 18.0f, 13.0f, k31Sec);
            AddHit(g_hits, x, y, x + w, y + height, HIT_ACCOUNT31, 1110 + index, 0,
                   loc, R31Agent(t.id, loc), 0);
            g_hits.back().key = t.id;
        }
        return y + height;
    }
    auto quota_open = [](const Reading& r) { return !r.key.empty() && g_r31_mexp.count(r.key) > 0; };
    auto quota_extra = [&](const Reading& r) {
        if (!quota_open(r)) return 0.0f;
        float extra = 9.0f + 22.0f * (float)r.detail.size();
        if (!r.basis.empty()) extra += 6.0f + 17.0f * R31Wrap(r.basis, w - 32.0f, loc, T_S11, 0).size();
        return extra;
    };
    float height = 49.0f;
    for (const auto& r : readings)
        height += 73.0f + (r.note.empty() ? 0.0f : 5.0f + 17.0f * R31Wrap(r.note, w - 32.0f, loc, T_S11, 0).size())
                + quota_extra(r);
    R31UsageSurface(dl, x, y, w, height, t.hue);
    Brand31(dl, x + 16.0f, y + 14.0f, 22.0f, t.id, loc);
    const float nameEnd = R31Mid(dl, x + 48.0f, y + 25.0f, R31Agent(t.id, loc), loc, k31Fg, T_S13B);
    const float planRight = x + w - (link ? 44.0f : 16.0f);
    if (!t.quota.plan.empty())
        DrawTextRight(dl, planRight, TextMid(y + 25.0f, T_S11, loc),
                      ClipToWidth(t.quota.plan, planRight - nameEnd - 12.0f, loc, T_S11), loc, k31Sec, T_S11);
    if (link) {
        I31(dl, I31_RIGHT, x + w - 28.0f, y + 18.0f, 13.0f, k31Sec);
        AddHit(g_hits, x, y, x + w, y + height, HIT_ACCOUNT31, 1110 + index, 0,
               loc, R31Agent(t.id, loc), 0);
        g_hits.back().key = t.id;
    }
    float cy = y + 45.0f;
    int qi = 0;
    for (const auto& r : readings) {
        const float row_top = cy;
        const bool open = quota_open(r);
        R31Mid(dl, x + 16.0f, cy + 10.0f,
               ClipToWidth(r.label, w - 32.0f - (r.unit.empty() ? 0.0f : TextWidth(r.unit, loc, T_S11) + 12.0f)
                               - (r.key.empty() ? 0.0f : 20.0f), loc, T_S11),
               loc, r.stale ? k31Muted : (r.hue ? WithA(r.hue, 240) : k31Sec), T_S11);
        if (!r.unit.empty()) DrawTextRight(dl, x + w - 16.0f, TextMid(cy + 10.0f, T_S11, loc),
                                         r.unit, loc, k31Sec, T_S11);
        const ImU32 color = r.stale ? k31Muted : r.percent == 0 ? k31Red : k31Fg;
        R31Mid(dl, x + 16.0f, cy + 36.0f, r.value, loc, color, T_N23);
        if (r.percent >= 0) {
            const ImU32 bar = r.hue ? r.hue : t.hue;
            dl->AddRectFilled(ImVec2(x + 16.0f, cy + 58.0f), ImVec2(x + w - 16.0f, cy + 63.0f),
                              WithA(bar, 26), 2.5f);
            if (r.percent > 0)
                dl->AddRectFilled(ImVec2(x + 16.0f, cy + 58.0f),
                                  ImVec2(x + 16.0f + (w - 32.0f) * r.percent / 100.0f, cy + 63.0f),
                                  bar, 2.5f);
        }
        cy += 73.0f;
        if (!r.note.empty()) {
            cy = R31DrawWrap(dl, r.note, x + 16.0f, cy - 4.5f, w - 32.0f, loc, T_S11,
                             17.0f, r.stale ? k31Amber : k31Sec) + 9.5f;
        }
        if (!r.key.empty()) {
            I31(dl, open ? I31_DOWN : I31_RIGHT, x + w - 28.0f, row_top + 4.0f, 12.0f, k31Sec);
            AddHit(g_hits, x + 16.0f, row_top, x + w - 16.0f, row_top + 66.0f, HIT_MEXP,
                   2900 + index, qi, loc, r.label, open);
            g_hits.back().key = r.key;
        }
        if (open) {
            float dy = cy;
            if (!r.basis.empty())
                dy = R31DrawWrap(dl, r.basis, x + 16.0f, dy, w - 32.0f, loc, T_S11,
                                 17.0f, k31Muted) + 6.0f;
            dl->AddLine(ImVec2(x + 16.0f, dy), ImVec2(x + w - 16.0f, dy), k31Line, 1.0f);
            dy += 9.0f;
            for (const auto& d : r.detail) {
                R31Mid(dl, x + 16.0f, dy,
                       ClipToWidth(d.first, w - 96.0f, loc, T_S11), loc, k31Sec, T_S11);
                DrawTextRight(dl, x + w - 16.0f, TextMid(dy, T_S11, loc), d.second, loc, k31Fg, T_S11);
                dy += 22.0f;
            }
            cy = dy;
        }
        ++qi;
    }
    return y + height;
}

static float R31Usage(ImDrawList* dl, float x, float y, float w, int loc) {
    const double now = g_pd.now > 0 ? g_pd.now : (double)std::time(nullptr);
    const float L = x + 16.0f, width = w - 32.0f;
    const bool one = g_r31_src != "all";
    const R31UseSeg seg = R31BuildUseSeg(g_r31_useg, one, g_r31_src);
    float cy = y + 2.0f;
    const int order[] = {0, 1, 2, 4, 3, 5};
    const float chipW = (width - 8.0f) / 3.0f;
    for (int i = 0; i < 6; i++) {
        const int sid = order[i];
        const float cx = L + (i % 3) * (chipW + 4.0f), sy = cy + (i / 3) * 34.0f;
        const bool on = g_r31_useg == sid;
        const std::string label = R31SegLabel(sid, loc);
        dl->AddRectFilled(ImVec2(cx, sy), ImVec2(cx + chipW, sy + 30.0f),
                          on ? IM_COL32(62, 81, 105, 255) : k31Badge, 7.0f);
        R31Mid(dl, cx + (chipW - TextWidth(label, loc, T_S11B)) / 2.0f, sy + 15.0f,
               label, loc, on ? k31Fg : k31Sec, T_S11B);
        AddHit(g_hits, cx, sy, cx + chipW, sy + 30.0f, HIT_USEG, 2300 + i, sid, loc, label, on);
    }
    cy += 82.0f;
    if (!one && (seg.tokens > 0 || seg.credits > 0)) {
        const bool both = seg.tokens > 0 && seg.credits > 0;
        float cx = L + 4.0f;
        auto total = [&](const std::string& value, const char* unit) {
            R31Mid(dl, cx, cy + 10.0f, unit, loc, k31Sec, T_S11B);
            R31Mid(dl, cx, cy + 42.0f, value, loc, k31Fg, both ? T_N28 : T_N35);
            cx += width / 2.0f;
        };
        if (seg.tokens > 0) total(R31Compact((double)seg.tokens), "tokens");
        if (seg.credits > 0) total(R31Num(seg.credits), "Credits");
        cy += 74.0f;
    }
    std::vector<R31UseRow> rows = seg.tk;
    for (const auto& cr : seg.cr) {
        auto it = std::find_if(rows.begin(), rows.end(), [&](const auto& r) { return r.id == cr.id; });
        if (it != rows.end()) { it->credits = cr.credits; it->credit_days = cr.credit_days; }
        else rows.push_back(cr);
    }
    if (rows.empty()) {
        cy = R31DrawWrap(dl, T("r_range_empty", loc), L + 4.0f, cy, width - 8.0f,
                         loc, T_S12, 19.0f, k31Sec, 2) + 24.0f;
    } else {
        if (!one) {
            R31Mid(dl, L + 4.0f, cy + 10.0f, T("r_usage_by", loc), loc, k31Sec, T_S12B);
            cy += 28.0f;
        }
        for (size_t i = 0; i < rows.size(); i++)
            cy = R31ToolUsageCard(dl, L, cy, width, loc, seg, rows[i], (int)i) + 12.0f;
    }
    const int unit = seg.tokens <= 0 ? 1 : seg.credits <= 0 ? 0 : g_r31_useg_unit;
    const R31Chart chart = R31BuildChart(seg, unit, one, g_r31_src, loc);
    const bool bothUnits = seg.tokens > 0 && seg.credits > 0;
    if ((chart.has_peak && !chart.no_hours) || bothUnits) {
        cy += 8.0f;
        R31Mid(dl, L + 4.0f, cy + 12.0f, T("r_activity", loc), loc, k31Sec, T_S12B);
        const bool both = seg.tokens > 0 && seg.credits > 0;
        if (both) {
            for (int i = 0; i < 2; i++) {
                const float cx = L + width - 130.0f + i * 66.0f;
                const std::string label = i == 0 ? "tokens" : "Credits";
                dl->AddRectFilled(ImVec2(cx, cy), ImVec2(cx + 62.0f, cy + 26.0f),
                                  unit == i ? k31Sel : k31Badge, 6.0f);
                R31Mid(dl, cx + 8.0f, cy + 13.0f, label, loc, k31Fg, T_S11);
                AddHit(g_hits, cx, cy, cx + 62.0f, cy + 26.0f, HIT_USEGUNIT, 2350 + i, i,
                       loc, label, unit == i);
            }
        } else DrawTextRight(dl, L + width - 4.0f, TextMid(cy + 12.0f, T_S11, loc),
                            unit == 0 ? "tokens" : "Credits", loc, k31Sec, T_S11);
        cy += 38.0f;
        if (chart.no_hours || !chart.has_peak) {
            cy = R31DrawWrap(dl, T("r_chart_nohours", loc), L + 4.0f, cy, width - 8.0f,
                             loc, T_S11, 17.0f, k31Sec, 3) + 20.0f;
        } else {
            std::vector<R31ChartSlot> slots;
            std::vector<std::string> labels;
            int recordedDays = 0;
            for (const auto& slot : chart.slots)
                if (slot.kind != R31_SLOT_EMPTY) recordedDays++;
            if (seg.seg == 5) {
                std::map<long, R31ChartSlot> months;
                long day = seg.from_key;
                for (const auto& slot : chart.slots) {
                    auto& month = months[day / 100];
                    if (slot.kind != R31_SLOT_EMPTY) {
                        month.value += slot.value;
                        month.kind = month.value > 0 ? R31_SLOT_BAR : R31_SLOT_ZERO;
                    }
                    day = R31AddDays(day, 1);
                }
                for (const auto& [month, slot] : months) {
                    slots.push_back(slot);
                    labels.push_back(std::to_string(month % 100));
                }
            } else {
                slots = chart.slots;
                for (size_t i = 0; i < slots.size(); i++) {
                    const size_t last = slots.size() - 1;
                    labels.push_back(i == 0 ? (seg.seg <= 1 ? "00:00" : R31MMDD(seg.from_key))
                                      : i == last ? (seg.seg <= 1 ? "23:00" : R31MMDD(seg.to_key))
                                                  : "");
                }
            }
            double peak = 0;
            for (const auto& slot : slots) peak = std::max(peak, slot.value);
            const float step = (width - 8.0f) / (float)slots.size();
            const float bw = step * 0.62f;
            RHair(dl, L + 4.0f, cy + 65.0f, L + width - 4.0f, k31Line);
            for (size_t i = 0; i < slots.size(); i++) {
                const float cx = L + 4.0f + (float)i * step;
                const auto& slot = slots[i];
                if (slot.kind == R31_SLOT_BAR) {
                    const float height = std::max(2.0f, (float)(slot.value / peak) * 62.0f);
                    dl->AddRectFilled(ImVec2(cx + (step - bw) / 2, cy + 65.0f - height),
                                      ImVec2(cx + (step + bw) / 2, cy + 65.0f),
                                      slot.value == peak ? k31Blue : WithA(k31Blue, 120), 2.0f);
                } else if (slot.kind == R31_SLOT_ZERO) {
                    dl->AddCircleFilled(ImVec2(cx + step / 2, cy + 63.0f), 2.0f, k31Sec);
                }
                if (!labels[i].empty()) {
                    float lx = cx + (step - TextWidth(labels[i], loc, T_S10B)) / 2;
                    lx = std::clamp(lx, L + 4.0f, L + width - 4.0f - TextWidth(labels[i], loc, T_S10B));
                    R31Mid(dl, lx, cy + 80.0f, labels[i], loc, k31Sec, T_S10B);
                }
            }
            cy += 101.0f;
            const std::string caption = R31SegLabel(seg.seg, loc) + " · " +
                T(seg.seg <= 1 ? "r_hourly" : seg.seg == 5 ? "r_per_month" : "r_per_day", loc);
            R31Mid(dl, L + 4.0f, cy, caption, loc, k31Sec, T_S11);
            cy += 18.0f;
            if (seg.seg >= 2) {
                const std::string coverage = RFmt(T("r_chart_coverage", loc), recordedDays, (int)chart.slots.size());
                cy = R31DrawWrap(dl, coverage, L + 4.0f, cy, width - 8.0f, loc, T_S11, 17.0f, k31Sec, 3);
            }
            cy += 15.0f;
        }
    }
    std::vector<const Tool*> quotas;
    for (const auto& t : g_pd.tools)
        if ((!one || t.id == g_r31_src) && R31QuotaAny(t)) quotas.push_back(&t);
    // 没接额度源但今天在跑的也摆卡（11-13 用户点名 WorkBuddy/千问办公要出现）——
    // 卡面诚实写「未接线」，不按用量编一个额度。
    for (const auto& t : g_pd.tools)
        if ((!one || t.id == g_r31_src) && !R31QuotaAny(t) &&
            (t.rows > 0 || t.usage.total() > 0 || t.has_credits))
            quotas.push_back(&t);
    if (!quotas.empty()) {
        cy += 8.0f;
        R31Mid(dl, L + 4.0f, cy + 12.0f, T("r_account_limits", loc), loc, k31Fg, T_S14B);
        cy += 28.0f;
        cy = R31DrawWrap(dl, T("r_quota_current", loc), L + 4.0f, cy, width - 8.0f,
                         loc, T_S11, 17.0f, k31Sec, 2) + 14.0f;
        for (size_t i = 0; i < quotas.size(); i++)
            cy = R31QuotaCard(dl, L, cy, width, *quotas[i], loc, now, (int)i, true) + 12.0f;
    }
    if (getenv("AGENTPING_USAGE_AUDIT")) {
        std::string state = "src=" + g_r31_src + " period=" + std::to_string(seg.seg) +
            " tokens=" + std::to_string(seg.tokens) + " credits=" + std::to_string(seg.credits) +
            " unit=" + std::to_string(unit) + " tools=";
        for (const auto& r : rows) {
            const auto models = R31ModelsFor(seg, r);
            state += r.id + "/" + std::to_string(r.tokens) + "/" + std::to_string(r.credits) +
                "/parts=" + std::to_string(r.has_parts) + "/models=" + std::to_string(models.rows.size()) + ",";
        }
        state += " quotas=";
        for (const auto* t : quotas) state += t->id + ",";
        state += " open=";
        for (const auto& key : g_r31_useg_open) state += key + ",";
        state += " model-open=";
        for (const auto& key : g_r31_mexp) state += key + ",";
        state += " sort=" + std::to_string(g_r31_msort);
        static std::string last;
        if (state != last) { printf("[usage-state] %s\n", state.c_str()); fflush(stdout); last = state; }
    }
    if (g_pd.mirror_n > 0 && !one) {
        const std::string line = RFmt(T("r_mirror_line", loc), Dur(g_pd.mirror_avg, loc).c_str(),
                                      Dur(g_pd.mirror_max, loc).c_str(), (int)g_pd.mirror_n);
        cy = R31DrawWrap(dl, line, L + 4.0f, cy + 14.0f, width - 8.0f, loc, T_S11,
                         18.0f, k31Sec, 3) + 6.0f;
    }
    return cy + 14.0f;
}

/// 用量页脚（809..850）。
static void R31UsageFoot(ImDrawList* dl, float x, float y, float w, int loc) {
    RHair(dl, x, y, x + w, k31Line);
    const double now = g_pd.now > 0 ? g_pd.now : (double)std::time(nullptr);
    int hh = 0, mm = 0;
    RTimeOfDay(now, &hh, &mm);
    char sb[8];
    snprintf(sb, sizeof sb, "%02d:%02d", hh, mm);
    const std::string left = std::string(R31ModeText(loc)) + " " + sb;
    float tx = x + 19.0f;
    I31(dl, I31_CLOCK, tx, y + 20.5f - 6.0f, 12.0f, k31Muted);
    DrawTextRun(dl, tx + 17.0f, TextMid(y + 20.5f, T_S11, loc), left, loc, k31Sec, T_S11);
    DrawTextRight(dl, x + w - 19.0f, TextMid(y + 20.5f, T_S11, loc), T("r_not_billing", loc), loc,
                  k31Sec, T_S11);
}

// ── 权益领取（view 9）：整块滚动（162..809），页脚 41 ──────────────────────────
static bool R31SameDay(double a, double b) {
    std::tm x{}, y{};
    const std::time_t ta = (std::time_t)a, tb = (std::time_t)b;
    localtime_r(&ta, &x);
    localtime_r(&tb, &y);
    return x.tm_year == y.tm_year && x.tm_yday == y.tm_yday;
}
/// 只到「时:分」的时刻，跨了天就会被读成今天：WorkBuddy 的 00:00 是今天，Qoder 的
/// 21:24 是昨天，两者在屏上长得一样就成了假话。带不带日期由调用方按上面那条规则算。
static std::string R31ClaimStamp(double t, bool withDate) {
    int hh = 0, mm = 0;
    RTimeOfDay(t, &hh, &mm);
    char sb[24];
    if (!withDate) {
        snprintf(sb, sizeof sb, "%02d:%02d", hh, mm);
        return sb;
    }
    std::tm a{};
    const std::time_t ta = (std::time_t)t;
    localtime_r(&ta, &a);
    snprintf(sb, sizeof sb, "%02d-%02d %02d:%02d", a.tm_mon + 1, a.tm_mday, hh, mm);
    return sb;
}

/// 这一屏只允许画 ap::Claim 里真存在的字段。取不到的整块不画（不填 0、不写「—」占位），
/// 时间轨按稿子的约定分三种：实线＝知道什么时候作废／虚线＝只知道什么时候出现／
/// 红＝失效不到 6 小时。三家各自的缺口写在该卡的 note 行里，原样来自采集层。
static void R31ClaimTrack(ImDrawList* dl, float x, float y, float w, const ap::Claim& c,
                          int loc, double now) {
    const bool hasEnd = c.expires_at > 0;
    const bool urgent = hasEnd && c.expires_at - now < 6 * 3600.0;
    const ImU32 col = urgent ? k31Red : k31Blue;
    dl->AddLine(ImVec2(x, y), ImVec2(x + w, y), k31Line, 1.0f);
    float frac = 0.0f;
    if (c.appears_at > 0 && hasEnd && c.expires_at > c.appears_at)
        frac = (float)((now - c.appears_at) / (c.expires_at - c.appears_at));
    if (frac < 0.0f) frac = 0.0f;
    if (frac > 1.0f) frac = 1.0f;
    if (hasEnd) {
        dl->AddLine(ImVec2(x, y), ImVec2(x + w * frac, y), col, 2.0f);
        dl->AddCircleFilled(ImVec2(x + w * frac, y), 2.6f, col);
    } else {
        // 虚线：不知道什么时候作废，就不画「进度」——只画「它确实在这个时刻出现过」。
        for (float sx = x; sx < x + w; sx += 7.0f)
            dl->AddLine(ImVec2(sx, y), ImVec2(std::min(sx + 3.5f, x + w), y), WithA(k31Faint, 170), 1.4f);
        dl->AddCircleFilled(ImVec2(x, y), 2.6f, WithA(k31Faint, 200));
    }
    std::string left;
    const bool hasOpens = c.appears_at > 0;
    const bool hasLast = c.last_ready_at > 0 && !c.ready;
    if (hasOpens || hasLast) {
        // 同一行两个时刻若在同一天，日期只写一次；今天的那个永远不带日期。
        const bool d1 = hasOpens && !R31SameDay(c.appears_at, now);
        const bool d2 = hasLast && !R31SameDay(c.last_ready_at, now) &&
                        !(d1 && hasOpens && R31SameDay(c.appears_at, c.last_ready_at));
        if (hasOpens)
            left = RFmt(c.ready || c.done ? T("r_claim_opens", loc) : T("r_claim_sincenone", loc),
                        R31ClaimStamp(c.appears_at, d1).c_str());
        // 这一行是本屏唯一的「反证」：它现在说没有，但它昨天说过有 —— 后者才是「现在说没有」
        // 可信的依据，只有时间戳的话分不开「本来就发完」和「刚被领走」。
        if (hasLast)
            left += (left.empty() ? std::string() : std::string(" · ")) +
                    RFmt(T("r_claim_last", loc), R31ClaimStamp(c.last_ready_at, d2).c_str());
    }
    if (!left.empty()) R31Mid(dl, x, y + 12.0f, left, loc, k31Muted, T_S9);
    // 虚线那一档不在每张卡上重复「本机没有失效时刻」——那句话是轨型本身的含义，
    // 由屏顶的图例说一次；卡上只画真拿得到的作废倒计时。
    if (hasEnd)
        DrawTextRight(dl, x + w, TextMid(y + 12.0f, T_S9, loc),
                      RFmt(T("r_claim_expires", loc), Dur(c.expires_at - now, loc).c_str()), loc,
                      urgent ? k31Red : k31Muted, T_S9);
}

/// 卡上那句「差在哪一档」：采集层只给文案键，这里按当前语言取全文；
/// 两段式（Qoder 的 head + 缺口）再把 head 键填进模板的 %s。
static std::string R31ClaimNote(const ap::Claim& c, int loc) {
    if (c.note_key.empty()) return std::string();
    if (c.note_arg_key.empty()) return T(c.note_key.c_str(), loc);
    return RFmt(T(c.note_key.c_str(), loc), T(c.note_arg_key.c_str(), loc));
}

/// 一张卡的高度随该卡的读数长：没有面值就没有那一行，note 几行就是几行。
/// idx 只用来给命中区编一个稳定的地址号（同一屏多张卡要能各自寻址）。
static float R31ClaimCard(ImDrawList* dl, float x, float y, float w, const ap::Claim& c, int loc,
                          double now, int idx) {
    const std::string note = R31ClaimNote(c, loc);
    const int noteLines = std::max(1, (int)R31Wrap(note, w - 28.0f, loc, T_S11, 4).size());
    const bool hasMetric = c.credit_known || c.streak_known;
    // 度量带 56：分隔线 1 + 线上留白 8 + 数字行框 44 + 线下留白 3。
    const float metricH = hasMetric ? 56.0f : 0.0f;
    // 落点那一行（2026-10-30）：他双击没反应，是因为这张屏上没有一个字说过「这里能点」。
    // 只给「现在真有得领」且「落点表里这一路有客户端」的卡画 —— ap_has_client 读的就是
    // ap_open3 同一张表（open_macos.mm:790），两处不许各判各的；表里没客户端的（claude/codex
    // 这类纯 CLI）不写「打开」，那是个做不到的承诺。
    const bool can_open = c.ready && ap_has_client(c.vendor.c_str()) == 1;
    // 那一行落在 note 之后 6pt、框高 14pt，底下仍留 13pt（与卡内其它留白同档），
    // 所以可点的卡只比原来高 14pt。
    const float footH = can_open ? 14.0f : 0.0f;
    // 连一条读数都没有的卡不画时间轨：没有起点的轨道画出来就是「本机没有失效时刻」这句
    // 空话，而它真正的意思是「这台机器上根本没有这一家的领取读数」——那句话写在 note 里。
    const float trackH = c.known ? 30.0f : 0.0f;
    const float ch = 53.0f + metricH + trackH + 8.0f + 17.0f * noteLines + footH + 13.0f;
    R31Glass(dl, x, y, w, ch, 13.0f);
    // 2026-10-30 用户：「双击为啥没反应呢」。这张卡原来一个命中区都没有（整屏只有表头
    // 那颗刷新可点），点哪儿都不会有反馈。挂上之后悬停要有，否则它看着就还是块说明文字。
    // 配方沿用工具列表那一层：玻璃之后、内容之前，8% 白压在卡底上不糊字。
    const float hovc = TxPeekNew(Zid(loc, 4300 + idx, HIT_CLAIMCARD, 0), 0.0f);
    if (hovc > 0.01f)
        dl->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + ch), k31Hover, 13.0f);
    const float px = x + 14.0f;

    // head 53：品牌块 + 名字 + 这行读数的新鲜度；右侧一枚状态胶囊
    {
        Brand31(dl, px, y + 14.0f, 24.0f, c.vendor, loc);
        const float nx = px + 24.0f + 9.0f;
        R31Mid(dl, nx, y + 20.5f, R31Agent(c.vendor, loc), loc, k31Fg, T_S13B);
        const char* st = !c.known ? T("r_claim_unknown", loc)
                     : c.ready ? T("r_claim_ready", loc)
                     : c.done ? T("r_claim_done", loc)
                     : c.none_reported ? T("r_claim_none", loc)
                                       : T("r_claim_nolocal", loc);
        const ImU32 sfg = c.ready ? k31Fg : !c.known ? k31Muted : k31Sec;
        const ImU32 sbg = c.ready ? WithA(k31Blue, 46) : k31Badge;
        const float pw = TextWidth(st, loc, T_S10B) + 18.0f;
        dl->AddRectFilled(ImVec2(x + w - 14.0f - pw, y + 15.5f), ImVec2(x + w - 14.0f, y + 37.5f),
                          sbg, 8.0f);
        DrawTextRun(dl, x + w - 14.0f - pw + 9.0f, TextMid(y + 26.5f, T_S10B, loc), st, loc, sfg,
                    T_S10B);
        if (c.known && c.seen_at > 0) {
            R31Mid(dl, nx, y + 38.0f,
                   RFmt(T("r_claim_seen", loc),
                        R31ClaimStamp(c.seen_at, !R31SameDay(c.seen_at, now)).c_str()),
                   loc, k31Sec, T_S11);
        } else {
            // 出处那行只到文件名级别：家目录全称画在屏上，用户名就跟着进了截图。
            static const std::string home = [] {
                const char* h = getenv("HOME");
                return h ? std::string(h) : std::string();
            }();
            std::string src = c.source;
            if (!home.empty() && src.compare(0, home.size(), home) == 0)
                src = "~" + src.substr(home.size());
            auto lines = R31Wrap(src, w - 100.0f, loc, T_S9, 1);
            R31Mid(dl, nx, y + 38.0f, lines.empty() ? std::string() : lines.front(), loc, k31Sec,
                   T_S11);
        }
        // 右侧这一行是「那家自己最后一次写盘是什么时候」。它和左边的读数时刻、页脚的
        // 扫描时刻是三件事：只有这一行能回答「我们没刷，还是那家没写」。拿不到 mtime
        // （文件不存在）就整行不画——占位会让「没有这一家」和「这一家从没写过」看着一样。
        if (c.log_mtime > 0) {
            const double age = now > c.log_mtime ? now - c.log_mtime : 0.0;
            DrawTextRight(dl, x + w - 14.0f, TextMid(y + 38.0f, T_S11, loc),
                          RFmt(T("r_claim_src", loc), Ago(age, loc).c_str()), loc, k31Sec, T_S11);
        }
    }
    float cy = y + 53.0f;
    if (hasMetric) {
        // 2026-10-30 用户：「权益数字要醒目一点，不然都看不出来」。原来面值 28/500 与卡上
        // 品牌名 12/600 只差 2.3 倍、又是同一支墨，一整块读起来就是一行正文。这里改的不是
        // 字号而是层级与布局：面值升成整卡唯一的大数字、单位贴它的基线（不再浮在中间当后缀
        // 糊成一团）、连续天数从右边那句灰话拆成第二格度量（数字在上、标签在下、与面值底对齐）。
        // 颜色只承担一件事：只有「现在可领」的数字用强调蓝（与下方时间轨同一支），
        // 已领／没有的退成 k31Sec——喊的是要你动手的那张，不是每张都喊。
        dl->AddLine(ImVec2(px, cy + 0.5f), ImVec2(x + w - 14.0f, cy + 0.5f), k31LineSoft, 1.0f);
        const float top = cy + 9.0f;
        if (c.credit_known) {
            // 面值这一格：≥1M 走 compact —— 300000000 那串零在 40px 上会顶穿卡片右边，
            // 而且 ZCode 自己那张 Weekend Banner 写的就是 300M 这个量级。
            const std::string vtxt = c.credit >= 1000000 ? R31Compact((double)c.credit)
                                                         : std::to_string(c.credit);
            // 单位不许跟着 WorkBuddy 那格写死成 Credits：ZCode 的 grant_units 是 token，
            // 标成 Credits 就是把读数说成另一种钱。采集层给空时才回落到 Credits。
            const std::string ulab = c.credit_unit.empty() ? std::string("Credits")
                                                           : c.credit_unit;
            const ImU32 ncol = c.ready ? k31Blue : k31Sec;
            const float nw = TextWidth(vtxt, loc, T_N40, -1.4f);
            const float ntop = TextTop(top, 44.0f, T_N40, loc);
            DrawTextRun(dl, px, ntop, vtxt, loc, ncol, T_N40, -1.4f);
            const float base = ntop + AscentPx(T_N40, RefFace(T_N40, loc));
            DrawTextRun(dl, px + nw + 6.0f, base - AscentPx(T_S11B, RefFace(T_S11B, loc)), ulab,
                        loc, c.ready ? k31Muted : k31Faint, T_S11B, 0.2f);
        }
        if (c.streak_known) {
            char sb[16];
            snprintf(sb, sizeof sb, "%d", c.streak);
            const float RE = x + w - 14.0f;
            DrawTextRight(dl, RE, TextTop(top, 26.0f, T_N20, loc), sb, loc,
                          c.ready ? k31Sec : k31Muted, T_N20, -0.4f);
            DrawTextRight(dl, RE, TextTop(top + 26.0f, 14.0f, T_S9, loc),
                          T("r_claim_streak_lab", loc), loc, k31Muted, T_S9);
        }
        cy += metricH;
    }
    if (c.known) {
        R31ClaimTrack(dl, px, cy + 8.0f, w - 28.0f, c, loc, now);
        cy += 30.0f;
    }
    R31DrawWrap(dl, note, px, cy + 2.0f, w - 28.0f, loc, T_S11, 17.0f, k31Sec, 4);
    const std::string act = RFmt(T("r_claim_open_zone", loc), R31Agent(c.vendor, loc).c_str());
    if (can_open) {
        // 图标与「跳到了哪儿」那条回执用的是同一颗 I31_LAUNCH：屏上写的和回执画的是同一件事。
        const float fy = cy + 2.0f + 17.0f * noteLines + 6.0f;
        I31(dl, I31_LAUNCH, px, fy, 12.0f, k31Blue);
        DrawTextRun(dl, px + 16.0f, TextMid(fy + 6.0f, T_S11, loc), act, loc, k31Blue, T_S11);
    }
    // 命中区登记在内容之后、卡片底部已知（ch），所以整张卡都是落点。agent_id 带的是采集器
    // id，DoAction 拿它去问平台层「这一路在本机有没有可唤的客户端」。
    AddHit(g_hits, x, y, x + w, y + ch, HIT_CLAIMCARD, 4300 + idx, 0, loc, act, 0);
    g_hits.back().agent_id = c.vendor;
    g_hits.back().key = "claim:" + c.vendor;
    return y + ch;
}

static float R31Claims(ImDrawList* dl, float x, float y, float w, int loc) {
    const double now = g_pd.now > 0 ? g_pd.now : (double)std::time(nullptr);
    const float L = x + 16.0f, listW = w - 32.0f;
    // 这一屏不吃来源导轨：券是各家磁盘上的事实，和「我在看哪一家的会话」不是一回事。
    // 2026-11-03 实测的断裂：导轨选到 Qoder 时这里只剩 Qoder 一张卡、badge 也不出现，
    // 而同一时刻 WorkBuddy 的券横幅照常弹（claims_probe：ready=1／100 Credits／连续 24 天），
    // 点横幅落进的就是这一屏——它把横幅要他看的那张卡筛掉了。取证对照见
    // evidence/2026-11-03-claims-rail/{all,qoder}_zh_half.png。
    std::vector<const ap::Claim*> cs;
    for (const ap::Claim& c : g_pd.claims) cs.push_back(&c);
    if (cs.empty())
        return R31Empty(dl, L, y, listW, 180.0f, T("r_claim_unknown", loc), T("r_claim_hint", loc),
                        nullptr, 0, loc);
    float cy = y;
    // section-heading（与用量屏同一档：margin 17 5 10）
    {
        cy += 17.0f;
        I31(dl, I31_CARD, L + 5.0f, cy + 2.0f, 12.0f, k31Fg);
        R31Mid(dl, L + 5.0f + 17.0f, cy + 8.0f, T("r_claim_head", loc), loc, k31Fg, T_S14B);
        // 表头右侧那颗「刷新」：按下去立刻重读三家落盘的读数（DoAction 的 HIT_CLAIMREFRESH）。
        // 它拉不到任何网络上的东西——各家什么时候写盘由各家决定，这一颗只把「我们多久没读」
        // 清零，所以页脚那个时刻就是它给的唯一回执。
        {
            const std::string rl = T("r_claim_refresh", loc);
            const float RE = x + w - 16.0f;
            const float ix = RE - TextWidth(rl, loc, T_S10B) - 18.0f;   // 图标 12 + 间距 6
            const float hov = TxPeekNew(Zid(loc, 4200, HIT_CLAIMREFRESH, 0), 0.0f);
            if (hov > 0.01f)
                dl->AddRectFilled(ImVec2(ix - 6.0f, cy - 4.0f), ImVec2(RE + 6.0f, cy + 20.0f),
                                  k31Hover, 7.0f);
            I31(dl, I31_REFRESH, ix, cy + 2.0f, 12.0f, k31Sec);
            DrawTextRun(dl, ix + 18.0f, TextMid(cy + 8.0f, T_S10B, loc), rl, loc, k31Sec, T_S10B);
            AddHit(g_hits, ix - 6.0f, cy - 4.0f, RE + 6.0f, cy + 20.0f, HIT_CLAIMREFRESH, 4200, 0,
                   loc, rl, 0);
        }
        cy += 21.0f;
        cy = R31DrawWrap(dl, T("r_claim_legend", loc), L + 5.0f, cy, listW - 10.0f, loc, T_S11,
                         17.0f, k31Sec, 2) + 6.0f;
        // 上次弹横幅的时刻：回答「它到底有没有吵过我、什么时候」。跟上面那行「上次读到可领」
        // 不是一回事——那说的是券的出现时刻，这说的是我们的提醒动作。
        {
            const std::string la =
                g_cfg.last_claim_at > 0
                    ? RFmt(T("r_claim_alerted", loc),
                           Ago(now - (double)g_cfg.last_claim_at, loc).c_str())
                    : std::string(T("r_claim_never", loc));
            I31(dl, I31_CLOCK, L + 5.0f, cy + 1.0f, 12.0f, k31Sec);
            R31Mid(dl, L + 5.0f + 17.0f, cy + 8.0f, la, loc, k31Sec, T_S11);
            cy += 20.0f;
        }
    }
    // 可领的排最前，其余按采集层的固定顺序（WorkBuddy / Qoder / ZCode）
    std::stable_sort(cs.begin(), cs.end(), [](const ap::Claim* a, const ap::Claim* b) {
        return (a->ready ? 0 : 1) < (b->ready ? 0 : 1);
    });
    for (size_t i = 0; i < cs.size(); i++)
        cy = R31ClaimCard(dl, L, cy, listW, *cs[i], loc, now, (int)i) + 10.0f;
    cy += 5.0f;
    cy = R31DrawWrap(dl, T("r_claim_hint", loc), L + 5.0f, cy, listW - 10.0f, loc, T_S10, 17.5f,
                     k31Muted, 3);
    return cy + 16.0f;
}

/// 权益页脚（809..850）：把「只读」这件事写在屏上而不是只在代码注释里。
static void R31ClaimsFoot(ImDrawList* dl, float x, float y, float w, int loc) {
    RHair(dl, x, y, x + w, k31Line);
    float tx = x + 19.0f;
    I31(dl, I31_LOCK, tx, y + 20.5f - 6.0f, 12.0f, k31Muted);
    DrawTextRun(dl, tx + 17.0f, TextMid(y + 20.5f, T_S9, loc), T("r_claim_foot", loc), loc,
                k31Muted, T_S9);
    const double now = g_pd.now > 0 ? g_pd.now : (double)std::time(nullptr);
    int hh = 0, mm = 0;
    RTimeOfDay(now, &hh, &mm);
    // 到秒，不只到分钟：这一屏那颗「刷新」把时刻推到当下，只到分钟的话按下去看不出任何变化，
    // 「我们多久没读」也就永远读不出来。
    std::tm tv;
    const std::time_t tt = (std::time_t)now;
    localtime_r(&tt, &tv);
    char sb[12];
    snprintf(sb, sizeof sb, "%02d:%02d:%02d", hh, mm, tv.tm_sec);
    DrawTextRight(dl, x + w - 19.0f, TextMid(y + 20.5f, T_S9, loc),
                  std::string(R31ModeText(loc)) + " " + sb, loc, k31Muted, T_S9);
}

// ── 账户（view 7）：整块滚动（54..789），页脚 61 ─────────────────────────────
static float R31Account(ImDrawList* dl, float x, float y, float w, int loc) {
    const Tool* t = R31ToolOf(g_r31_account);
    if (!t || !t->present())
        return R31Empty(dl, x + 20.0f, y, w - 40.0f, 180.0f, T("r_no_account", loc),
                        T("r_no_account_hint", loc), nullptr, 0, loc);
    const double now = g_pd.now > 0 ? g_pd.now : (double)std::time(nullptr);
    float cy = y + 12.0f;
    if (R31QuotaAny(*t))
        cy = R31QuotaCard(dl, x + 20.0f, cy, w - 40.0f, *t, loc, now, 0, false) + 20.0f;
    const R31UseSeg seg = R31BuildUseSeg(0, true, t->id);
    if (seg.tokens > 0 || seg.credits > 0) {
        R31Mid(dl, x + 24.0f, cy + 12.0f, T("r_today_usage", loc), loc, k31Sec, T_S12B);
        cy += 30.0f;
        R31UseRow row;
        row.id = t->id;
        row.tool = t;
        row.tokens = seg.tokens;
        row.credits = seg.credits;
        row.parts = t->usage;
        row.has_parts = row.tokens > 0;
        cy = R31ToolUsageCard(dl, x + 20.0f, cy, w - 40.0f, loc, seg, row, 0) + 12.0f;
    }
    return cy + 12.0f;
}
/// 账户页脚（789..850）：一颗满宽「查看此工具的会话」。
static void R31AccountFoot(ImDrawList* dl, float x, float y, float w, int loc) {
    RHair(dl, x, y, x + w, k31Line);
    const float px = x + 22.0f, pw = w - 44.0f;
    const float by = y + 13.0f;
    const float hov = TxPeekNew(Zid(loc, 1410, HIT_ACCTSESS, 0), 0.0f);
    if (hov > 0.01f)
        dl->AddRectFilled(ImVec2(px, by), ImVec2(px + pw, by + 36.0f), k31Hover, 9.0f);
    dl->AddRect(ImVec2(px + 0.5f, by + 0.5f), ImVec2(px + pw - 0.5f, by + 35.5f), k31Line, 9.0f, 0,
                1.0f);
    I31(dl, I31_RIGHT, px + 12.0f, by + 12.0f, 12.0f, k31Sec);
    DrawTextRun(dl, px + 31.0f, TextMid(by + 18.0f, T_S11, loc), T("r_tool_sessions", loc), loc,
                k31Sec, T_S11);
    AddHit(g_hits, px, by, px + pw, by + 36.0f, HIT_ACCTSESS, 1410, 0, loc,
           T("r_tool_sessions", loc), 0);
}

// ── 全部工具（view 8）：heading + 搜索固定（54..154），列表滚动（166..850）────
static void R31ToolsFixed(ImDrawList* dl, float x, float y, float w, int loc, double tn) {
    const auto present = R31PresentTools();
    DrawTextRun(dl, x + 22.0f, TextTop(y + 64.0f, 32.0f, T_S23B, loc), T("r_all_tools", loc), loc,
                k31Fg, T_S23B, -0.5f);
    DrawTextRight(dl, x + 394.0f, TextMid(y + 84.0f, T_S11, loc),
                  RFmt(T("r_tools_n", loc), (int)present.size()), loc, k31Muted, T_S11);
    const float sx = x + 16.0f, sw = w - 32.0f, sy = y + 118.0f, sh = 36.0f;
    R31Glass(dl, sx, sy, sw, sh, 10.0f);
    I31(dl, I31_SEARCH, sx + 10.0f, sy + 10.0f, 16.0f, k31Muted);
    const bool focused = (g_r31_focus == 2);
    if (focused) {
        // 同会话搜索框：登记给原生输入框。
        g_r31_field_rect[0] = sx; g_r31_field_rect[1] = sy;
        g_r31_field_rect[2] = sw; g_r31_field_rect[3] = sh;
        g_r31_field_rect_ok = true;
        g_r31_field_tag = 2;
        g_r31_field_ph = T("r_search_tools", loc);
    }
    const bool native = focused && ap_field_active();
    const float tw = sx + sw - 10.0f - (g_r31_toolq.empty() ? 0.0f : 26.0f) - (sx + 34.0f);
    if (native) {
        // 文字与光标归 NSTextField。
    } else if (g_r31_toolq.empty()) {
        DrawTextRun(dl, sx + 34.0f, TextMid(sy + 18.0f, T_S12, loc), T("r_search_tools", loc), loc,
                    k31Faint, T_S12);
        // 空串也要画光标：点进来却看不出这颗框在收字，和没点一样。
        if (focused && std::fmod(tn, 1.06) < 0.53)
            dl->AddRectFilled(ImVec2(sx + 34.0f, sy + 8.0f), ImVec2(sx + 35.0f, sy + 28.0f),
                              k31Fg);
    } else {
        const std::string shown = R31TailFit(g_r31_toolq, tw, loc, T_S12);
        const float drawn = DrawTextRun(dl, sx + 34.0f, TextMid(sy + 18.0f, T_S12, loc), shown, loc,
                                        k31Fg, T_S12);
        if (focused && std::fmod(tn, 1.06) < 0.53)
            dl->AddRectFilled(ImVec2(sx + 34.0f + drawn + 1.0f, sy + 8.0f),
                              ImVec2(sx + 34.0f + drawn + 2.0f, sy + 28.0f), k31Fg);
    }
    // 同上：整条框先登记，✕ 压在它上面。
    AddHit(g_hits, sx, sy, sx + sw, sy + sh, HIT_SEARCHFIELD, 1311, 2, loc,
           T("r_search_tools", loc), 0);
    if (!g_r31_toolq.empty()) {
        const float bx = sx + sw - 28.0f;
        I31(dl, I31_CLOSE, bx + 5.0f, sy + 12.5f, 11.0f, k31Faint);
        AddHit(g_hits, bx - 4.0f, sy + 6.0f, bx + 26.0f, sy + 30.0f, HIT_CLEARQ, 1310, 2, loc,
               T("r_clear", loc), 0);
    }
}
static float R31ToolsList(ImDrawList* dl, float x, float yTop, float w, int loc) {
    const auto present = R31PresentTools();
    std::vector<const Tool*> keys;
    const std::string q = R31Lower(g_r31_toolq);
    for (const auto* t : present) {
        if (!q.empty()) {
            const std::string hay = R31Lower(R31Agent(t->id, 0) + " " + t->client + " " + t->name);
            if (hay.find(q) == std::string::npos) continue;
        }
        keys.push_back(t);
    }
    float cy = yTop + 4.0f;
    if (keys.empty())
        return R31Empty(dl, x + 16.0f, cy, w - 32.0f, 180.0f, T("r_no_tools", loc),
                        T("r_try_tool", loc), nullptr, 0, loc);
    const float listX = x + 17.0f, listW = w - 34.0f;
    const float listH = (float)keys.size() * 68.0f;
    R31Glass(dl, listX, cy, listW, listH, 12.0f);
    for (size_t i = 0; i < keys.size(); i++) {
        const Tool& t = *keys[i];
        const float ry = cy + (float)i * 68.0f;
        if (i > 0) RHair(dl, listX, ry, listX + listW, k31Line);
        const float hov = TxPeekNew(Zid(loc, 1500 + (int)i, HIT_PICKTOOL, 0), 0.0f);
        if (hov > 0.01f)
            dl->AddRectFilled(ImVec2(listX, ry), ImVec2(listX + listW, ry + 68.0f), k31Hover);
        Brand31(dl, listX + 15.0f, ry + 19.0f, 30.0f, t.id, loc);
        const float nx = listX + 15.0f + 30.0f + 12.0f;
        float cx2 = R31Mid(dl, nx, ry + 23.0f, R31Agent(t.id, loc), loc, k31Fg, T_S13B);
        R31RowTag(dl, cx2 + 6.0f, ry + 23.0f, t.client, loc);
        int rows = 0, wait = 0;
        for (const auto& r : g_pd.rows) {
            if (r.agent_id != t.id) continue;
            rows++;
            if (DemandsYou(r)) wait++;
        }
        std::string sub = RFmt(T("r_sessions_n", loc), rows);
        if (wait > 0) sub += " · " + RFmt(T("r_waiting_n", loc), wait);
        DrawTextRun(dl, nx, TextMid(ry + 45.0f, T_S10, loc),
                    ClipToWidth(sub, listX + listW - 15.0f - 13.0f - 6.0f - nx, loc, T_S10), loc,
                    k31Muted, T_S10);
        I31(dl, g_r31_src == t.id ? I31_CHECK : I31_RIGHT, listX + listW - 15.0f - 13.0f,
            ry + 27.5f, 13.0f, k31Muted);
        AddHit(g_hits, listX, ry, listX + listW, ry + 68.0f, HIT_PICKTOOL, 1500 + (int)i, 0, loc,
               R31Agent(t.id, loc), 0);
        g_hits.back().key = t.id;
    }
    cy += listH;
    cy += 18.0f;
    cy = R31DrawWrap(dl, RFmt(T("r_tools_log", loc), (int)keys.size()), x + 40.0f, cy, w - 80.0f,
                     loc, T_S10, 17.5f, k31Muted, 3);
    return cy;
}

// ── 会话详情（view 3）：头 54..198 固定，正文滚动（198..748），页脚 102 ────────
static void R31DetailHead(ImDrawList* dl, float x, float y, float w, int loc, const UIRow* r) {
    if (!r) return;
    Brand31(dl, x + 24.0f, y + 67.5f, 43.0f, r->agent_id, loc);
    const float nx = x + 79.0f;
    DrawTextRun(dl, nx, TextMid(y + 77.0f, T_S17B, loc),
                ClipToWidth(R31Agent(r->agent_id, loc), x + 392.0f - nx, loc, T_S17B), loc, k31Fg,
                T_S17B);
    R31ClientTag(dl, nx, y + 103.5f, r->client, loc);
    DrawTextRun(dl, x + 24.0f, TextTop(y + 129.0f, 26.0f, T_S22, loc),
                ClipToWidth(R31RowName(*r), 368.0f, loc, T_S22), loc, k31Fg, T_S22, -0.5f);
    {
        const int kind = R31KindOf(*r);
        const std::string word = T(R31StatusKey(*r), loc);
        const ImU32 kc = R31StatusColor(*r, kind);
        const float tw = TextWidth(word, loc, T_S11B);
        float mx = x + 24.0f;
        I31(dl, R31KindIcon(kind), mx, y + 164.0f + 2.5f, 11.0f, kc);
        DrawTextRun(dl, mx + 15.0f, TextMid(y + 172.0f, T_S11B, loc), word, loc, kc, T_S11B);
        mx += 15.0f + 4.0f + tw + 12.0f;
        const std::string when = r->at > 0.0 || r->age > 0 ? Dur(r->age, loc) : std::string();
        if (!when.empty())
            DrawTextRun(dl, mx, TextMid(y + 172.0f, T_S11, loc), when, loc, k31Muted, T_S11);
    }
}
static float R31DetailBody(ImDrawList* dl, float x, float yTop, float w, int loc, const UIRow& r) {
    const float L = x + 22.0f, RW2 = w - 44.0f;
    const bool done = (R31KindOf(r) == 5);
    float cy = yTop + 20.0f;

    // N6 任务接力模式：同一屏内切换（g_r31_relay 命中这一行的 key 时画简报，再点按钮回常规）。
    // 简报只摘本机日志原文；「目标余量」块本轮不画——余量读数在用量屏，跨屏搬运容易过期，
    // 不搬就不编（稿子的余量卡留待 PanelData 带上 quota 后再接）。
    if (!g_r31_relay.empty() && g_r31_relay == r.key) {
        DrawTextRun(dl, L, TextTop(cy, 28.0f, T_S23B, loc), T("r_relay", loc), loc, k31Fg, T_S23B);
        cy += 34.0f;
        cy = R31DrawWrap(dl, T("r_relay_hint", loc), L, cy, RW2, loc, T_S11, 18.7f, k31Muted, 2);
        cy += 14.0f;
        // 简报原文：逐行画（mono 语义的内容用 T_S11，密一点），行数多就撑高——body 自带滚动。
        {
            const float cardY = cy;
            float iy = cardY;
            std::vector<std::string> lines;
            std::string cur;
            for (char c : g_r31_relay_brief) {
                if (c == '\n') { lines.push_back(cur); cur.clear(); }
                else cur += c;
            }
            if (!cur.empty()) lines.push_back(cur);
            const float cardH = 14.0f + (float)lines.size() * 17.6f + 12.0f;
            R31Glass(dl, L, cardY, RW2, cardH, 10.0f);
            iy = cardY + 14.0f;
            for (const auto& ln : lines) {
                if (!ln.empty())
                    DrawTextRun(dl, L + 13.0f, TextTop(iy, 17.6f, T_S11, loc),
                                ClipToWidth(ln, RW2 - 26.0f, loc, T_S11), loc, k31Sec, T_S11);
                iy += 17.6f;
            }
            cy = cardY + cardH;
        }
        cy += 10.0f;
        {   // 「复制接力简报」：原文装 title（沿用接线屏 HIT_COPYTEXT 的约定）
            const float hov = TxPeekNew(Zid(loc, 2100, HIT_COPYTEXT, 0), 0.0f);
            dl->AddRectFilled(ImVec2(L, cy), ImVec2(L + RW2, cy + 36.0f),
                              hov > 0.01f ? MixA(k31Sel, k31Hover, hov) : k31Sel, 9.0f);
            dl->AddRect(ImVec2(L + 0.5f, cy + 0.5f), ImVec2(L + RW2 - 0.5f, cy + 35.5f), k31Line, 9.0f, 0, 1.0f);
            const std::string lab = T("r_relay_copy", loc);
            const float tw3 = 13.0f + 7.0f + TextWidth(lab, loc, T_S12B);
            const float cx3 = L + (RW2 - tw3) * 0.5f;
            I31(dl, I31_COPY, cx3, cy + 11.5f, 13.0f, k31Fg);
            DrawTextRun(dl, cx3 + 20.0f, TextMid(cy + 18.0f, T_S12B, loc), lab, loc, k31Fg, T_S12B);
            AddHit(g_hits, L, cy, L + RW2, cy + 36.0f, HIT_COPYTEXT, 2100, 0, loc, lab, 0);
            g_hits.back().title = g_r31_relay_brief;
            cy += 46.0f;
        }
        cy = R31DrawWrap(dl, T("r_boundary", loc), L, cy, RW2, loc, T_S11, 18.7f, k31Muted, 2);
        return cy + 8.0f;
    }
    DrawTextRun(dl, L, TextMid(cy + 8.0f, T_S11B, loc),
                done ? T("r_record", loc) : T("r_original", loc), loc, k31Muted, T_S11B);
    cy += 28.0f;
    float pend = 16.0f;   // full-question 的 margin-bottom；CSS 相邻折叠取大者
    {
        std::string body;
        if (!r.question.empty()) {
            body = r.question;
        } else if (done) {
            int hh = 0, mm = 0;
            RTimeOfDay(r.at > 0.0 ? r.at : (g_pd.now > 0 ? g_pd.now : (double)std::time(nullptr)) - r.age,
                       &hh, &mm);
            char tb[8];
            snprintf(tb, sizeof tb, "%02d:%02d", hh, mm);
            body = RFmt(T("r_completed_at", loc), tb, r.turns);
        } else {
            body = T("r_running_none", loc);
        }
        cy = R31DrawWrap(dl, body, L, cy, RW2, loc, T_S14, 25.2f, k31Fg, 0);
    }
    if (r.inferred) {
        cy += std::fmax(pend, 18.0f);
        cy = R31DrawWrap(dl, T("r_truncated", loc), L, cy, RW2, loc, T_S11, 18.7f, k31Muted, 2);
        pend = 18.0f;
    }
    if (!r.options.empty()) {
        cy += std::fmax(pend, 18.0f);   // detail-label 的 margin-top（与上文折叠）
        DrawTextRun(dl, L, TextMid(cy + 8.0f, T_S11B, loc), T("r_options", loc), loc, k31Muted, T_S11B);
        cy += 32.0f;                    // 标签行 16 + margin-bottom 16
        for (size_t i = 0; i < r.options.size(); i++) {
            const float oy = cy;
            R31Glass(dl, L, oy, RW2, 40.0f, 9.0f);
            char nb[24];                 // 放得下任意 size_t 的十进制，snprintf 不可能截断
            snprintf(nb, sizeof nb, "%zu", i + 1);
            const bool hasDesc = i < r.option_desc.size() && !r.option_desc[i].empty();
            DrawTextRun(dl, L + 12.0f, TextMid(oy + (hasDesc ? 14.0f : 20.0f), T_S9, loc), nb, loc,
                        k31Muted, T_S9);
            const std::string op = ClipToWidth(r.options[i], RW2 - 12.0f - 16.0f - 10.0f - 12.0f,
                                               loc, T_S12);
            DrawTextRun(dl, L + 38.0f, TextMid(oy + (hasDesc ? 14.0f : 20.0f), T_S12, loc), op, loc,
                        k31Fg, T_S12);
            if (hasDesc)
                DrawTextRun(dl, L + 38.0f, TextMid(oy + 30.5f, T_S9, loc),
                            ClipToWidth(r.option_desc[i], RW2 - 50.0f, loc, T_S9), loc, k31Muted, T_S9);
            cy += 47.0f;
        }
        cy -= 7.0f;        // 去掉末行的 gap 7（行间 gap 不作用在最后一行）
        pend = 18.0f;      // option-list 的 margin-bottom
    }
    // N2 循环证据卡：逐条摆原文（时刻 + 命令），只摆事实不写「它卡死了」这类判断句。
    if (!r.loop_events.empty()) {
        cy += std::fmax(pend, 18.0f);
        DrawTextRun(dl, L, TextMid(cy + 8.0f, T_S11B, loc), T("r_loop_evd", loc), loc, k31Muted, T_S11B);
        cy += 30.0f;
        for (const auto& ev : r.loop_events) {
            R31Glass(dl, L, cy, RW2, 26.0f, 8.0f);
            int hh = 0, mm = 0;
            RTimeOfDay(ev.first, &hh, &mm);
            char tb[8];
            snprintf(tb, sizeof tb, "%02d:%02d", hh, mm);
            DrawTextRun(dl, L + 12.0f, TextMid(cy + 13.0f, T_S9, loc), tb, loc, k31Muted, T_S9);
            DrawTextRun(dl, L + 58.0f, TextMid(cy + 13.0f, T_S11, loc),
                        ClipToWidth(ev.second, RW2 - 70.0f, loc, T_S11), loc, k31Sec, T_S11);
            cy += 31.0f;
        }
        const std::string same = RFmt(T("r_loop_same", loc), r.loop_count);
        DrawTextRun(dl, L, TextMid(cy + 8.0f, T_S9, loc), same, loc, k31Faint, T_S9);
        cy += 18.0f;
        pend = 18.0f;
    }
    // N3 操作记录卡：改过的文件 + 最近命令（今日窗 tool_use 聚合，超格如实念「另有 N」）。
    if (!r.op_files.empty() || !r.op_cmds.empty()) {
        cy += std::fmax(pend, 18.0f);
        DrawTextRun(dl, L, TextMid(cy + 8.0f, T_S11B, loc), T("r_ops", loc), loc, k31Muted, T_S11B);
        cy += 30.0f;
        const float cardH = 12.0f + (!r.op_files.empty() ? 17.0f + (float)r.op_files.size() * 16.8f +
                                    (r.op_files_more > 0 ? 16.8f : 0.0f) : 0.0f) +
                                   (!r.op_cmds.empty() ? 17.0f + (float)r.op_cmds.size() * 16.8f +
                                    (r.op_cmds_more > 0 ? 16.8f : 0.0f) : 0.0f) + 10.0f;
        R31Glass(dl, L, cy, RW2, cardH, 10.0f);
        float iy = cy + 12.0f;
        if (!r.op_files.empty()) {
            const std::string fl = RFmt(T("r_ops_files", loc), (int)r.op_files.size());
            DrawTextRun(dl, L + 13.0f, TextTop(iy, 16.8f, T_S9, loc), fl, loc, k31Muted, T_S9);
            iy += 17.0f;
            for (const auto& f : r.op_files) {
                DrawTextRun(dl, L + 22.0f, TextTop(iy, 16.8f, T_S10, loc),
                            ClipToWidth(f, RW2 - 36.0f, loc, T_S10), loc, k31Sec, T_S10);
                iy += 16.8f;
            }
            if (r.op_files_more > 0) {
                char mb[48];
                snprintf(mb, sizeof mb, "+%d …", r.op_files_more);
                DrawTextRun(dl, L + 22.0f, TextTop(iy, 16.8f, T_S9, loc), mb, loc, k31Faint, T_S9);
                iy += 16.8f;
            }
        }
        if (!r.op_cmds.empty()) {
            const std::string cl = RFmt(T("r_ops_cmds", loc), (int)r.op_cmds.size());
            DrawTextRun(dl, L + 13.0f, TextTop(iy, 16.8f, T_S9, loc), cl, loc, k31Muted, T_S9);
            iy += 17.0f;
            for (const auto& c : r.op_cmds) {
                DrawTextRun(dl, L + 22.0f, TextTop(iy, 16.8f, T_S10, loc),
                            ClipToWidth(c, RW2 - 36.0f, loc, T_S10), loc, k31Sec, T_S10);
                iy += 16.8f;
            }
            if (r.op_cmds_more > 0) {
                char mb[48];
                snprintf(mb, sizeof mb, "+%d …", r.op_cmds_more);
                DrawTextRun(dl, L + 22.0f, TextTop(iy, 16.8f, T_S9, loc), mb, loc, k31Faint, T_S9);
                iy += 16.8f;
            }
        }
        cy += cardH;
        pend = 18.0f;
    }
    // N4/N6 入口：两张并排半宽卡——「任务接力」与「导出摘要 .md」。放在边界句之前。
    {
        cy += std::fmax(pend, 12.0f);
        const float bw = (RW2 - 8.0f) * 0.5f;
        const bool relayOn = (g_r31_relay == r.key);
        {   // 任务接力
            const float hov = TxPeekNew(Zid(loc, 2110, HIT_TASKRELAY, relayOn ? 1 : 0), 0.0f);
            dl->AddRectFilled(ImVec2(L, cy), ImVec2(L + bw, cy + 34.0f),
                              relayOn ? k31Sel : (hov > 0.01f ? MixA(k31Sel, k31Hover, hov) : k31Sel), 9.0f);
            dl->AddRect(ImVec2(L + 0.5f, cy + 0.5f), ImVec2(L + bw - 0.5f, cy + 33.5f), k31Line, 9.0f, 0, 1.0f);
            const std::string lab = T("r_relay", loc);
            DrawTextRun(dl, L + (bw - TextWidth(lab, loc, T_S11)) * 0.5f,
                        TextMid(cy + 17.0f, T_S11, loc), lab, loc, relayOn ? k31Blue : k31Sec, T_S11);
            AddHit(g_hits, L, cy, L + bw, cy + 34.0f, HIT_TASKRELAY, 2110, relayOn ? 1 : 0, loc,
                   lab, relayOn ? 1 : 0);
            g_hits.back().key = r.key;
        }
        {   // 导出摘要
            const float ex = L + bw + 8.0f;
            const float hov = TxPeekNew(Zid(loc, 2111, HIT_EXPORTMD, 0), 0.0f);
            dl->AddRectFilled(ImVec2(ex, cy), ImVec2(ex + bw, cy + 34.0f),
                              hov > 0.01f ? MixA(k31Sel, k31Hover, hov) : k31Sel, 9.0f);
            dl->AddRect(ImVec2(ex + 0.5f, cy + 0.5f), ImVec2(ex + bw - 0.5f, cy + 33.5f), k31Line, 9.0f, 0, 1.0f);
            const std::string lab = T("r_export", loc);
            DrawTextRun(dl, ex + (bw - TextWidth(lab, loc, T_S11)) * 0.5f,
                        TextMid(cy + 17.0f, T_S11, loc), lab, loc, k31Sec, T_S11);
            AddHit(g_hits, ex, cy, ex + bw, cy + 34.0f, HIT_EXPORTMD, 2111, 0, loc, lab, 0);
            g_hits.back().key = r.key;
        }
        cy += 44.0f;
        pend = 12.0f;
    }
    if (r.has_tokens || r.has_credits) {
        cy += pend;
        R31Glass(dl, L, cy, RW2, 46.0f, 10.0f);
        const float cy2 = cy + 23.0f;
        float tx = R31Mid(dl, L + 13.0f, cy2, T("r_session_total", loc), loc, k31Muted, T_S10) + 8.0f;
        if (r.has_tokens) {
            tx = R31Mid(dl, tx, cy2, R31Compact((double)r.tokens), loc, k31Fg, T_S17);
            R31Mid(dl, tx + 3.0f, cy2, "tokens", loc, k31Muted, T_S10);
        }
        if (r.has_credits)
            DrawTextRight(dl, L + RW2 - 13.0f, TextMid(cy2, T_S11, loc),
                          R31Num(r.credits) + " Credits", loc, k31Sec, T_S11);
        cy += 46.0f;
        pend = 18.0f;
    }
    cy += pend;
    cy = R31DrawWrap(dl, T("r_boundary", loc), L, cy, RW2, loc, T_S11, 18.7f, k31Muted, 2);
    return cy + 8.0f;
}
static void R31DetailFoot(ImDrawList* dl, float x, float y, float w, int loc, const UIRow* r) {
    const float fy = y + 748.0f;
    {
        const float px = x + 22.0f, pw = w - 44.0f, by = fy + 13.0f;
        const float hov = r ? TxPeekNew(Zid(loc, 1600, HIT_OPEN, 0), 0.0f) : 0.0f;
        dl->AddRectFilled(ImVec2(px, by), ImVec2(px + pw, by + 38.0f),
                          hov > 0.01f ? MixA(k31Sel, k31Hover, hov) : k31Sel, 9.0f);
        dl->AddRect(ImVec2(px + 0.5f, by + 0.5f), ImVec2(px + pw - 0.5f, by + 37.5f), k31Line, 9.0f,
                    0, 1.0f);
        const bool zcode = (r && r->agent_id == "zcode");
        const std::string lab = T(zcode ? "r_open_zcode" : "r_open_session", loc);
        const float tw = 13.0f + 7.0f + TextWidth(lab, loc, T_S12B);
        const float cx2 = x + w * 0.5f - tw * 0.5f;
        I31(dl, I31_LAUNCH, cx2, by + 12.5f, 13.0f, k31Fg);
        DrawTextRun(dl, cx2 + 20.0f, TextMid(by + 19.0f, T_S12B, loc), lab, loc, k31Fg, T_S12B);
        if (r) AddHit(g_hits, px, by, px + pw, by + 38.0f, HIT_OPEN, 1600, 1, *r, loc, lab);
    }
    if (r && !r->question.empty()) {
        const float px = x + 22.0f, pw = w - 44.0f, by = fy + 58.0f;
        const float hov = TxPeekNew(Zid(loc, 1620, HIT_COPYTEXT, 0), 0.0f);
        if (hov > 0.01f)
            dl->AddRectFilled(ImVec2(px, by), ImVec2(px + pw, by + 32.0f), k31Hover, 9.0f);
        dl->AddRect(ImVec2(px + 0.5f, by + 0.5f), ImVec2(px + pw - 0.5f, by + 31.5f), k31Line, 9.0f,
                    0, 1.0f);
        I31(dl, I31_COPY, px + 12.0f, by + 9.5f, 13.0f, k31Sec);
        DrawTextRun(dl, px + 32.0f, TextMid(by + 16.0f, T_S11, loc), T("r_copy_request", loc), loc,
                    k31Sec, T_S11);
        AddHit(g_hits, px, by, px + pw, by + 32.0f, HIT_COPYTEXT, 1620, 0, loc,
               T("r_copy_request", loc), 0);
        g_hits.back().title = r->question;   // 复制的是请求原文，装在 title 里（沿用接线屏的约定）
    }
}

// ── 今日完成（view 5）：heading 固定（54..110），列表滚动（110..850）──────────
/// 完成记录分页：一页 12 条，滚到贴近底部自动续页（懒加载）；列表撑不满一屏又有
/// 余量时，给一颗「还有 N 条」按钮补位。页大小 g_r31_hist_n 在壳层（跨屏保留）。
static void R31HistoryHead(ImDrawList* dl, float x, float y, float w, int loc) {
    const std::vector<const UIRow*> all = R31Rows(g_r31_src, g_r31_query);
    int doneN = 0;
    for (const auto* r : all) if (GroupOf(r->state) == G_DONE) doneN++;
    DrawTextRun(dl, x + 22.0f, TextTop(y + 62.0f, 32.0f, T_S23B, loc), T("r_completed_today", loc),
                loc, k31Fg, T_S23B, -0.5f);
    DrawTextRight(dl, x + 394.0f, TextMid(y + 82.0f, T_S11, loc),
                  RFmt(T("r_sessions_n", loc), doneN), loc, k31Muted, T_S11);
}
static float R31HistoryList(ImDrawList* dl, float x, float yTop, float w, int loc) {
    std::vector<const UIRow*> done;
    const double nowRef = g_pd.now > 0 ? g_pd.now : (double)std::time(nullptr);
    for (const auto* r : R31Rows(g_r31_src, g_r31_query))
        if (GroupOf(r->state) == G_DONE) done.push_back(r);
    std::sort(done.begin(), done.end(),
              [nowRef](const UIRow* a, const UIRow* b) {
                  const double ta = a->at > 0.0 ? a->at : nowRef - a->age;
                  const double tb = b->at > 0.0 ? b->at : nowRef - b->age;
                  return ta > tb;
              });
    float cy = yTop;
    if (done.empty())
        return R31Empty(dl, x + 16.0f, cy, w - 32.0f, 180.0f, T("r_no_completed", loc),
                        T("r_no_completed_hint", loc), nullptr, 0, loc);
    if (g_r31_hist_n > (int)done.size()) g_r31_hist_n = (int)done.size();
    if (g_r31_hist_n < 12) g_r31_hist_n = (int)std::fmin((float)done.size(), 12.0f);
    const int shown = (int)std::fmin((float)g_r31_hist_n, (float)done.size());
    const bool more = shown < (int)done.size();
    const float listX = x + 16.0f, listW = w - 32.0f;
    float listH = (float)shown * 63.0f;
    for (int i = 0; i < shown; i++) {                         // 展开着的行各加一块
        const UIRow* r = done[(size_t)i];
        if (!r->children.empty() && g_r31_subopen.count(r->key))
            listH += 6.0f + (float)r->children.size() * 24.0f + 6.0f;
    }
    if (more) listH += 40.0f;                                 // 「还有 N 条」补位行
    R31Glass(dl, listX, cy, listW, listH, 13.0f);
    float cy2 = cy;
    for (int i = 0; i < shown; i++) {
        const UIRow& r = *done[(size_t)i];
        const float iy = cy2;
        cy2 = iy + 63.0f;
        if (i > 0) RHair(dl, listX, iy, listX + listW, k31Line);
        const float hov = TxPeekNew(Zid(loc, 1700 + (int)i, HIT_OPEN, 0), 0.0f);
        if (hov > 0.01f)
            dl->AddRectFilled(ImVec2(listX, iy), ImVec2(listX + 350.0f, iy + 62.0f), k31Hover);
        AddHit(g_hits, listX, iy, listX + 350.0f, iy + 62.0f, HIT_OPEN, 1700 + (int)i, 0, r, loc,
               R31RowName(r));
        Brand31(dl, x + 28.0f, iy + 19.5f, 23.0f, r.agent_id, loc);
        const float nx = x + 60.0f;
        {
            int hh = 0, mm = 0;
            RTimeOfDay(r.at > 0.0 ? r.at : nowRef - r.age, &hh, &mm);
            char sb[8];
            snprintf(sb, sizeof sb, "%02d:%02d", hh, mm);
            const float tw = TextWidth(sb, loc, T_S10);
            DrawTextRun(dl, x + 339.0f - tw, TextMid(iy + 20.5f, T_S10, loc), sb, loc, k31Muted, T_S10);
            if (r.unseen)   // 完成了还没看过：点一下（双击跳走/ⓘ 详情）就消
                dl->AddCircleFilled(ImVec2(x + 339.0f - tw - 9.0f, iy + 20.5f), 3.0f, k31Blue);
            DrawTextRun(dl, nx, TextMid(iy + 20.5f, T_S12B, loc),
                        ClipToWidth(R31RowName(r), x + 339.0f - tw - 8.0f - nx, loc, T_S12B), loc,
                        k31Fg, T_S12B);
        }
        {
            float sx = R31Mid(dl, nx, iy + 41.0f, R31Agent(r.agent_id, loc), loc, k31Muted, T_S10);
            sx += 5.0f;
            const float tw3 = R31RowTag(dl, sx, iy + 41.0f, r.client, loc);
            sx += tw3 + (tw3 > 0.0f ? 5.0f : 0.0f);   // 没画就不留间距
            sx += R31Mid(dl, sx, iy + 41.0f, RFmt(T("r_turn", loc), r.turns), loc, k31Muted, T_S10);
            if (!r.children.empty()) {                     // 副行右端挂「⌄ N 条子对话」
                const std::string lab = RFmt(T("r_children", loc), (int)r.children.size());
                const float cw2 = 20.0f + TextWidth(lab, loc, T_S9);
                R31SubChip(dl, x + 339.0f - cw2, iy + 41.0f, r, 1860 + (int)i, loc);
            }
        }
        I31(dl, I31_LAUNCH, x + 346.0f, iy + 25.0f, 12.0f, k31Muted);
        {
            const float ibx = x + 366.0f, iby = iy + 16.5f;
            const float ihov = TxPeekNew(Zid(loc, 1700 + (int)i, HIT_INFO31, 0), 0.0f);
            if (ihov > 0.01f)
                dl->AddRectFilled(ImVec2(ibx, iby), ImVec2(ibx + 29.0f, iby + 29.0f), k31Sel, 7.0f);
            I31(dl, I31_INFO, ibx + 5.0f, iby + 5.0f, 19.0f, ihov > 0.5f ? k31Fg : k31Faint);
            AddHit(g_hits, ibx, iby, ibx + 29.0f, iby + 29.0f, HIT_INFO31, 1700 + (int)i, 0, r, loc,
                   T("r_details", loc));
        }
        if (!r.children.empty() && g_r31_subopen.count(r.key))
            cy2 = R31SubList(dl, x + 60.0f, cy2 + 3.0f, 338.0f, r, 1860 + (int)i, loc);
    }
    if (more) {
        const std::string lab = RFmt(T("more", loc), (int)done.size() - shown);
        const float ly2 = cy2 + 4.0f;
        R31Mid(dl, x + w * 0.5f - TextWidth(lab, loc, T_S11) * 0.5f, ly2 + 16.0f, lab, loc,
               k31Muted, T_S11);
        I31(dl, I31_DOWN, x + w * 0.5f + TextWidth(lab, loc, T_S11) * 0.5f + 8.0f, ly2 + 10.5f,
            11.0f, k31Faint);
        AddHit(g_hits, listX + 6.0f, ly2, listX + listW - 6.0f, ly2 + 36.0f, HIT_H31MORE,
               1201, 0, loc, lab, 0);
    }
    return cy + listH;
}

// ── 券到账横幅 ───────────────────────────────────────────────────────────────
/// 窗口这时整块就是这张卡（面板收着）：同一副玻璃材质，只是换了尺寸，所以底框仍走
/// R31Frame——它顺手把 g31 上下文设成本卡的几何，卡里的玻璃采样才不会读到上一屏的面板。
/// 返回卡高；main 用它收放窗口（WantedWindowH）。这块卡没有倒计时——2026-10-30 用户拍板
/// 「弹的话不点就常驻」，所以能撤下它的只有三件事：点这一行、表头那颗 ✕、那张券自己过期。
static float R31Banner(ImDrawList* dl, float x, float y, float w, int loc, double tn) {
    const int n = (int)g_banners.size();
    const float headH = 38.0f, rowH = 62.0f, botPad = 10.0f, padX = 16.0f;
    const float h = BannerHeight(n);
    R31Frame(dl, x, y, w, h, tn);

    // 表头：我们的标 + 产品名（与面板表头同一串字面量），右端一句「权益到账」和 ✕。
    // 厂商标不放在这——每一行自己带，两行券是两家，表头再挑一家就是替它们排序。
    BrandMark(dl, x + padX, y + 12.5f, 13.0f);
    DrawTextRun(dl, x + 35.0f, TextMid(y + headH * 0.5f, T_S11, loc), "Agent Ping", loc,
                k31Faint, T_S11, -0.2f);
    {
        const std::string hd = T("banner_head", loc);
        const float hw = TextWidth(hd, loc, T_S11B);
        const float bx = x + w - padX - 24.0f;          // ✕ 的块宽 24
        DrawTextRight(dl, bx - 8.0f, TextMid(y + headH * 0.5f, T_S11B, loc), hd, loc, k31Sec,
                      T_S11B);
        const float hov = TxPeekNew(Zid(loc, 4130, HIT_BANNERCLOSE, 0), 0.0f);
        if (hov > 0.01f)
            dl->AddRectFilled(ImVec2(bx, y + 7.0f), ImVec2(bx + 24.0f, y + headH - 7.0f),
                              k31Hover, 6.0f);
        I31(dl, I31_CLOSE, bx + 6.0f, y + headH * 0.5f - 6.0f, 12.0f, k31Faint);
        AddHit(g_hits, bx, y + 7.0f, bx + 24.0f, y + headH - 7.0f, HIT_BANNERCLOSE, 4130, 0, loc,
               "", 0);
    }
    RHair(dl, x + padX, y + headH, x + w - padX, k31LineSoft);

    for (int i = 0; i < n; i++) {
        const BannerItem& b = g_banners[(size_t)i];
        const float ry = y + headH + (float)i * rowH;
        const long zid = Zid(loc, 4100 + i, HIT_BANNER, 0);
        const float hov = TxPeekNew(zid, 0.0f);
        if (hov > 0.01f)
            dl->AddRectFilled(ImVec2(x + 6.0f, ry + 2.0f), ImVec2(x + w - 6.0f, ry + rowH - 2.0f),
                              WithA(k31Sel, (int)(hov * 255.0f + 0.5f)), 10.0f);
        Brand31(dl, x + padX, ry + 17.0f, 28.0f, b.agent, loc);
        // 右端「查看 →」整列宽度先量出来，左边两行才有确定的可摆宽度（德语那句最长）。
        const std::string go = T("banner_view", loc);
        const float gw = TextWidth(go, loc, T_S11B);
        const float txtX = x + padX + 28.0f + 12.0f;
        const float rightEdge = x + w - padX;
        const float maxW = rightEdge - gw - 4.0f - 12.0f - 10.0f - txtX;
        const float cy1 = ry + 24.0f, cy2 = ry + 42.0f;
        DrawTextRun(dl, txtX, TextMid(cy1, T_S13B, loc), ClipToWidth(b.title, maxW, loc, T_S13B),
                    loc, k31Fg, T_S13B);
        DrawTextRun(dl, txtX, TextMid(cy2, T_S11, loc), ClipToWidth(b.body, maxW, loc, T_S11),
                    loc, k31Muted, T_S11);
        DrawTextRight(dl, rightEdge - 16.0f, TextMid(ry + rowH * 0.5f, T_S11B, loc), go, loc,
                      k31Blue, T_S11B);
        I31(dl, I31_RIGHT, rightEdge - 12.0f, ry + rowH * 0.5f - 6.0f, 12.0f, k31Blue);
        Hit hb;
        hb.x0 = x + 6.0f; hb.y0 = ry + 2.0f; hb.x1 = x + w - 6.0f; hb.y1 = ry + rowH - 2.0f;
        hb.act = HIT_BANNER; hb.row = 4100 + i; hb.opt = 0; hb.zid = zid;
        hb.key = b.key; hb.agent_id = b.agent; hb.title = b.title; hb.label = b.title;
        g_hits.push_back(hb);
        if (i + 1 < n) RHair(dl, txtX, ry + rowH, rightEdge, k31LineSoft);
    }
    return h;
}

// ── 一屏总装 ─────────────────────────────────────────────────────────────────
// 会话屏的最低高＝空态那一屏：162 固定段 + 420 空态块 + 2 队列垫 + 4 + 57 页脚。
static const float kSessMinH = 645.0f;

/// 返回面板高（各屏按内容自己夹取）。签名与 R20Draw 对齐，body 账本同样回写。
static float R31Draw(ImDrawList* dl, float x, float y, float w, float h, int loc, int view,
                     double tn) {
    float panelOut = h;      // 本屏内容高（收放目标）；各屏覆写，返回给 drawPanel 驱动窗口
    R31Frame(dl, x, y, w, h, tn);
    R31Head(dl, x, y, w, loc, view);
    if (view == 0 || view == 6 || view == 9) {
        R31Sources(dl, x, y, w, loc);
        R31Tabs(dl, x, y + 117.0f, w, loc);
    }
    if (view == 0) {
        const float bodyTop = R31OverviewFixed(dl, x, y, w, loc);
        // 面板高度只跟内容自然高走（夹在空态下限与画布 850 之间），不读当前窗口高。
        const float natural = bodyTop + R31SessionFlowH(w, loc) + 4.0f + 57.0f - y;
        const float floorH = std::fmin(kSessMinH, kCanvasH);
        const float target = std::fmin(std::fmax(natural, floorH), kCanvasH);
        const float qBot = y + target - 57.0f;
        g_bodyTop[view] = ImVec2(x + 16.0f, bodyTop);
        g_bodyBot[view] = ImVec2(x + w - 16.0f, qBot);
        g_bodyValid[view] = true;
        if (g_scroll[view] > g_scrollMax[view]) g_scroll[view] = g_scrollMax[view];
        const size_t hits0 = g_hits.size();
        dl->PushClipRect(ImVec2(x + 16.0f, bodyTop), ImVec2(x + w - 16.0f, qBot), true);
        const float startY = bodyTop - g_scroll[view];
        const float endY = R31SessionFlow(dl, x, startY, w, loc, tn);
        dl->PopClipRect();
        g_contentH[view] = endY - startY;
        g_scrollMax[view] = std::fmax(0.0f, g_contentH[view] - (qBot - 4.0f - bodyTop));
        RCullHits(hits0, x + 16.0f, bodyTop, x + w - 16.0f, qBot);
        R31FootRoot(dl, x, qBot, w, loc);
        panelOut = target;
    } else if (view == 6) {
        const float bodyTop = y + 162.0f, bodyBot = y + h - 41.0f;
        g_bodyTop[view] = ImVec2(x + 16.0f, bodyTop);
        g_bodyBot[view] = ImVec2(x + w - 16.0f, bodyBot);
        g_bodyValid[view] = true;
        // 离屏取证不走 HandleInput：SHOT 轮的滚动偏移在这里直接吃，否则柱图以下的
        // 额度卡永远画不进画面（真窗口不受影响——那边由滚轮/拖动写 g_scroll）。
        if (g_shot_to) {
            static const char* kScrollShot = getenv("AGENTPING_SCROLL");
            if (kScrollShot) g_scroll[view] = g_scrollTarget[view] = (float)atof(kScrollShot);
        }
        if (g_scroll[view] > g_scrollMax[view]) g_scroll[view] = g_scrollMax[view];
        const size_t hits0 = g_hits.size();
        dl->PushClipRect(ImVec2(x + 16.0f, bodyTop), ImVec2(x + w - 16.0f, bodyBot), true);
        const float startY = bodyTop - g_scroll[view];
        const float endY = R31Usage(dl, x, startY, w, loc);
        dl->PopClipRect();
        g_contentH[view] = endY - startY;
        g_scrollMax[view] = std::fmax(0.0f, g_contentH[view] - (bodyBot - bodyTop));
        RCullHits(hits0, x + 16.0f, bodyTop, x + w - 16.0f, bodyBot);
        R31UsageFoot(dl, x, y + h - 41.0f, w, loc);
        panelOut = std::clamp(endY - startY + 41.0f + 4.0f + (bodyTop - y),
                              std::fmin(kSessMinH, kCanvasH), kCanvasH);
    } else if (view == 9) {
        // 与用量屏同一档：表头＋来源＋页签占到 162，页脚 41。
        const float bodyTop = y + 162.0f, bodyBot = y + h - 41.0f;
        g_bodyTop[view] = ImVec2(x + 16.0f, bodyTop);
        g_bodyBot[view] = ImVec2(x + w - 16.0f, bodyBot);
        g_bodyValid[view] = true;
        if (g_scroll[view] > g_scrollMax[view]) g_scroll[view] = g_scrollMax[view];
        const size_t hits0 = g_hits.size();
        dl->PushClipRect(ImVec2(x + 16.0f, bodyTop), ImVec2(x + w - 16.0f, bodyBot), true);
        const float startY = bodyTop - g_scroll[view];
        const float endY = R31Claims(dl, x, startY, w, loc);
        dl->PopClipRect();
        g_contentH[view] = endY - startY;
        g_scrollMax[view] = std::fmax(0.0f, g_contentH[view] - (bodyBot - bodyTop));
        RCullHits(hits0, x + 16.0f, bodyTop, x + w - 16.0f, bodyBot);
        R31ClaimsFoot(dl, x, y + h - 41.0f, w, loc);
        panelOut = std::fmin(endY - startY + 41.0f + 4.0f + (bodyTop - y), (float)(y + h) - y);
    } else if (view == 7) {
        const float bodyTop = y + 54.0f, bodyBot = y + h - 61.0f;
        g_bodyTop[view] = ImVec2(x + 20.0f, bodyTop);
        g_bodyBot[view] = ImVec2(x + w - 20.0f, bodyBot);
        g_bodyValid[view] = true;
        if (g_scroll[view] > g_scrollMax[view]) g_scroll[view] = g_scrollMax[view];
        const size_t hits0 = g_hits.size();
        dl->PushClipRect(ImVec2(x + 20.0f, bodyTop), ImVec2(x + w - 20.0f, bodyBot), true);
        const float startY = bodyTop - g_scroll[view];
        const float endY = R31Account(dl, x, startY, w, loc);
        dl->PopClipRect();
        g_contentH[view] = endY - startY;
        g_scrollMax[view] = std::fmax(0.0f, g_contentH[view] - (bodyBot - bodyTop));
        RCullHits(hits0, x + 20.0f, bodyTop, x + w - 20.0f, bodyBot);
        R31AccountFoot(dl, x, y + h - 61.0f, w, loc);
        panelOut = std::clamp(endY - startY + 61.0f + 4.0f + (bodyTop - y),
                              std::fmin(kSessMinH, kCanvasH), kCanvasH);
    } else if (view == 8) {
        R31ToolsFixed(dl, x, y, w, loc, tn);
        const float bodyTop = y + 166.0f, bodyBot = y + h;
        g_bodyTop[view] = ImVec2(x + 16.0f, bodyTop);
        g_bodyBot[view] = ImVec2(x + w - 16.0f, bodyBot);
        g_bodyValid[view] = true;
        if (g_scroll[view] > g_scrollMax[view]) g_scroll[view] = g_scrollMax[view];
        const size_t hits0 = g_hits.size();
        dl->PushClipRect(ImVec2(x + 16.0f, bodyTop), ImVec2(x + w - 16.0f, bodyBot), true);
        const float startY = bodyTop - g_scroll[view];
        const float endY = R31ToolsList(dl, x, startY, w, loc);
        dl->PopClipRect();
        g_contentH[view] = endY - startY;
        g_scrollMax[view] = std::fmax(0.0f, g_contentH[view] - (bodyBot - bodyTop));
        RCullHits(hits0, x + 16.0f, bodyTop, x + w - 16.0f, bodyBot);
        panelOut = std::fmin(endY - startY + 16.0f + (bodyTop - y), (float)(y + h) - y);
    } else if (view == 3) {
        const UIRow* r = SelectedRow(g_sel_key);
        R31DetailHead(dl, x, y, w, loc, r);
        const float bodyTop = y + 198.0f, bodyBot = y + 748.0f;
        g_bodyTop[view] = ImVec2(x + 22.0f, bodyTop);
        g_bodyBot[view] = ImVec2(x + w - 22.0f, bodyBot);
        g_bodyValid[view] = true;
        if (g_scroll[view] > g_scrollMax[view]) g_scroll[view] = g_scrollMax[view];
        const size_t hits0 = g_hits.size();
        dl->PushClipRect(ImVec2(x + 22.0f, bodyTop), ImVec2(x + w - 22.0f, bodyBot), true);
        float endY = bodyTop;
        if (r) {
            const float startY = bodyTop - g_scroll[view];
            endY = R31DetailBody(dl, x, startY, w, loc, *r);
            g_contentH[view] = endY - startY;
        } else {
            R31Empty(dl, x + 22.0f, bodyTop + 20.0f, w - 44.0f, 180.0f, T("r_no_sessions", loc),
                     T("r_no_sessions_hint", loc), nullptr, 0, loc);
            g_contentH[view] = 200.0f;
        }
        dl->PopClipRect();
        g_scrollMax[view] = std::fmax(0.0f, g_contentH[view] - (bodyBot - bodyTop));
        RCullHits(hits0, x + 22.0f, bodyTop, x + w - 22.0f, bodyBot);
        R31DetailFoot(dl, x, y, w, loc, r);
    } else if (view == 5) {
        R31HistoryHead(dl, x, y, w, loc);
        const float bodyTop = y + 110.0f, bodyBot = y + h;
        g_bodyTop[view] = ImVec2(x + 16.0f, bodyTop);
        g_bodyBot[view] = ImVec2(x + w - 16.0f, bodyBot);
        g_bodyValid[view] = true;
        if (g_scroll[view] > g_scrollMax[view]) g_scroll[view] = g_scrollMax[view];
        const size_t hits0 = g_hits.size();
        dl->PushClipRect(ImVec2(x + 16.0f, bodyTop), ImVec2(x + w - 16.0f, bodyBot), true);
        const float startY = bodyTop - g_scroll[view];
        const float endY = R31HistoryList(dl, x, startY, w, loc);
        dl->PopClipRect();
        g_contentH[view] = endY - startY;
        g_scrollMax[view] = std::fmax(0.0f, g_contentH[view] - (bodyBot - bodyTop));
        RCullHits(hits0, x + 16.0f, bodyTop, x + w - 16.0f, bodyBot);
        panelOut = std::fmin(endY - startY + 12.0f + (bodyTop - y), (float)(y + h) - y);
        // 懒加载：滚到贴近底部（或列表本身就不够一屏滚）就自动续一页，下一帧生效
        {
            int doneTotal = 0;
            for (const auto* r : R31Rows(g_r31_src, g_r31_query))
                if (GroupOf(r->state) == G_DONE) doneTotal++;
            if (g_r31_hist_n < doneTotal &&
                (g_scrollMax[view] < 40.0f || g_scroll[view] >= g_scrollMax[view] - 60.0f))
                g_r31_hist_n += 12;
        }
    }
    // 回执钉在**看得见**的那一屏底沿：内容超过窗口时 panelOut 是整块内容的高，
    // 照它摆会把回执画到窗口外——点了行、回执其实出了，只是他一个字也看不见
    // （2026-10-29 实拍：四路会话同时在跑，固定段 935pt > 窗口 850pt，回执落在 848pt 以下）。
    RToast(dl, x, y, w, y + std::fmin(panelOut, (float)h), loc, tn);
    return panelOut;
}
