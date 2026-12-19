#ifdef __APPLE__
#include <OpenGL/gl3.h>
#else
#include <GL/gl.h>
#endif
#include <GLFW/glfw3.h>
#ifdef __APPLE__
#include <ApplicationServices/ApplicationServices.h>
#include <objc/message.h>
#include <objc/runtime.h>
#endif
#include <ft2build.h>
#include FT_FREETYPE_H
#include "imgui.h"
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"
#include "misc/freetype/imgui_freetype.h"
#include "platform/statusbar.h"
#include "platform/open.h"
#include "platform/notify.h"
#include "platform/lang.h"
#include "platform/autostart.h"
#include "platform/focus.h"
#include "platform/cursor.h"
#include "platform/motion.h"
#include "platform/passthrough.h"
#include "platform/textfield.h"
#include "alert.h"
#include "claims.h"
#include "scan.h"
#include "google_desktop.h"   // 额度归组：一份额度重复报数时该显示几行
#include "hook_install.h"

#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <sys/stat.h>
#include <algorithm>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>

#ifdef __APPLE__
#include <mach-o/dyld.h>
#include <CoreGraphics/CoreGraphics.h>
#endif

// ─────────────────────────────────────────────────────────────────────────────
// 渲染层：数据一律来自 scan.cpp 的活扫描（后台线程每 3s 一轮），
// 本文件里没有任何写死的会话。状态判据、采集口径都在 scan.cpp，那里逐条对齐
// Swift 侧带实测注释的常量；这里只负责「怎么摆」和「六语怎么念」。
// ─────────────────────────────────────────────────────────────────────────────

// ─────────────────────────────────────────────────────────────────────────────
// 界面文案：六语。字体分档是 JSON 管不到的部分，见下面 PickFace。
// ─────────────────────────────────────────────────────────────────────────────
static const char* L0 = "zh", *L1 = "en", *L2 = "de", *L3 = "it", *L4 = "ja", *L5 = "ko";
static const int kLocales = 6;
static const char* kLocTag[kLocales] = {L0, L1, L2, L3, L4, L5};

struct Key { const char* k; const char* t[6]; };
static const Key kStr[] = {
    {"needs_you",      {"等你回复", "Needs you", "Deine Antwort", "Attende te", "応答待ち", "응답 대기"}},
    {"running",        {"运行中", "Running", "Läuft", "In corso", "実行中", "실행 중"}},
    {"awaiting",       {"等你授权", "Awaiting permission", "Berechtigung", "Autorizzazione", "許可待ち", "권한 대기"}},
    {"queued",         {"排队中", "Queued", "In Warteschlange", "In coda", "キュー待ち", "대기열"}},
    {"failed",         {"失败中断", "Failed", "Fehlgeschlagen", "Fallito", "エラー中断", "오류 중단"}},
    {"st_done",        {"已完成", "Done", "Fertig", "Completato", "完了", "완료"}},
    // 分组标题：稿子 render.mjs 的 PIN_GROUPS，五组按这个顺序摆
    {"grp_await",      {"需要你介入", "Needs you", "Eingriff nötig", "Intervieni tu", "対応が必要", "대응 필요"}},
    {"grp_run",        {"运行中", "Running", "Läuft", "In corso", "実行中", "실행 중"}},
    {"grp_queue",      {"排队中", "Queued", "In Warteschlange", "In coda", "キュー待ち", "대기열"}},
    {"grp_fail",       {"失败中断", "Failed", "Fehlgeschlagen", "Fallito", "エラー中断", "오류 중단"}},
    {"grp_done",       {"今日已结束", "Done today", "Heute beendet", "Conclusi oggi", "本日完了", "오늘 종료"}},
    // 状态项（菜单栏／系统托盘）的悬停说明：那里只有图标＋两三个数字，
    // 「哪个数字是哪一档」和「点了会怎样」只能靠这一句说清。
    {"sb_hint",        {"点一下收／放面板，右键出菜单",
                        "Click to show or hide the panel · right-click for the menu",
                        "Klick zeigt bzw. versteckt das Panel · Rechtsklick öffnet das Menü",
                        "Clicca per mostrare o nascondere il pannello · tasto destro per il menu",
                        "クリックでパネル開閉、右クリックでメニュー",
                        "클릭으로 패널 열기／닫기, 우클릭은 메뉴"}},
    {"sb_queued",      {"含排队 %d", "(%d queued)", "(%d in Warteschlange)",
                        "(%d in coda)", "（うちキュー %d）", "(대기 %d)"}},
    // 菜单栏那三个数只放要人动手的；「跑完你还没看过」是另一档，只在悬停说明里念。
    {"sb_unseen",      {"待查看 %d", "%d to review", "%d zu prüfen", "%d da vedere",
                        "未確認 %d", "확인 전 %d"}},
    // 状态项右键菜单的两项。菜单是系统画的，字只能由我们喂进去，所以六语都得有。
    {"sb_show_hide",   {"显示／隐藏面板", "Show / hide panel", "Panel ein-/ausblenden",
                        "Mostra / nascondi pannello", "パネル表示／非表示", "패널 표시／숨기기"}},
    {"sb_quit",        {"退出 Agent Ping", "Quit Agent Ping", "Agent Ping beenden",
                        "Esci da Agent Ping", "Agent Ping を終了", "Agent Ping 종료"}},
    {"cost",           {"今日消耗", "Today cost", "Heutige Kosten", "Costo di oggi", "本日の消費", "오늘 비용"}},
    {"tokens",         {"输入 tokens", "Input tokens", "Eingegebene Tokens", "Token immessi", "入力トークン", "입력 토큰"}},
    {"present",        {"今日在场", "Present today", "Heute anwesend", "Presente oggi", "本日在席", "오늘 재석"}},
    {"all",            {"全部", "All", "Alle", "Tutti", "すべて", "전체"}},
    {"quiet_agents",   {"今天没活动", "Idle today", "Heute inaktiv", "Inattivo oggi", "本日未活動", "오늘 미활동"}},
    {"unreadable",     {"读不到", "Unreadable", "Nicht lesbar", "Non leggibile", "読取不可", "읽을 수 없음"}},
    {"sessions_today", {"今天会话", "Sessions today", "Sitzungen heute", "Sessioni oggi", "本日セッション", "오늘 세션"}},
    {"expand",         {"展开完整面板", "Expand full panel", "Volles Panel", "Espandi pannello", "パネル展開", "패널 확장"}},
    {"turns",          {"轮", "Turns", "Runden", "Giri", "ターン", "턴"}},
    {"segs",           {"段", "Spans", "Abschnitte", "Intervalli", "区間", "구간"}},
    {"last_seen",      {"最近一次", "Last seen", "Zuletzt", "Ultima volta", "最終確認", "마지막 확인"}},
    {"more",           {"还有 %d 条", "+%d more", "+%d weitere", "+%d altri", "他 %d 件", "+%d건"}},
    // 点名某一组之后唯一那条回路。六语都自带「←」：屏幕上认出它是返回靠的是这个箭头＋动词，
    // 只把返回挂在别处（上级名/悬停）＝他明确否过的糊弄形状。
    {"back_overview",  {"← 返回总览", "← Back to all", "← Zurück zur Übersicht",
                        "← Torna a tutti", "← 全体に戻る", "← 전체로 돌아가기"}},
    // await 行专属的三颗（稿子 SessionRow.tsx:190 / 状态胶囊「等待确认」）
    {"await_confirm",  {"等待确认", "Waiting to confirm", "Warten auf Zusage", "In attesa di conferma", "確認待ち", "확인 대기"}},
    {"suspect_await",  {"疑似等你授权", "Possibly waiting", "Wartet möglicherweise", "In attesa forse", "おそらく待機", "대기 중일 수 있음"}},
    // 待处理行右端那一格（与「授权」「回答」同列）：只放限定词，档名由图标承担。
    {"r_suspect_short", {"疑似", "Maybe", "Evtl.", "Forse", "疑似", "미확인"}},
    {"ask_confirm",    {"需要你确认", "needs your confirmation", "braucht deine Bestätigung", "richiede la tua conferma", "確認が必要です", "확인 필요"}},
    {"ask_answer",     {"需要你回答", "needs your answer", "braucht deine Antwort", "richiede una risposta", "回答が必要です", "답변이 필요"}},
    {"in_wait",        {"在等你", "Waiting on you", "Wartet auf dich", "In attesa di te", "待っています", "기다리는 중"}},
    {"mark_read",      {"已读", "Read", "Gelesen", "Letto", "既読", "읽음"}},
    {"later",          {"稍后", "Later", "Später", "Dopo", "後で", "나중에"}},
    {"queue_pos",      {"队列第 %d 位", "Queue #%d", "Warteschlange #%d", "Coda #%d", "キュー %d 番目", "대기열 %d 번째"}},
    {"vs_yesterday",   {"较昨日", "vs yesterday", "vs gestern", "vs ieri", "昨日比", "어제 대비"}},
    // 口径脚注：屏幕上唯一会被读成「钱」的数字必须自己说清它不是钱。
    {"cost_note",      {"cr＝Qoder CLI 自记的 credits 计数，非金额",
                        "cr = Qoder CLI's own credits counter, not money",
                        "cr = Qoder CLIs eigener Credits-Zähler, kein Geldbetrag",
                        "cr = contatore crediti di Qoder CLI, non denaro",
                        "cr＝Qoder CLI が自記する credits 計数。金額ではない",
                        "cr = Qoder CLI가 직접 기록하는 credits 값, 금액 아님"}},
    // ── 设置屏（r14/settings.html）。节头/开关行/数据源格/脚注各一条，六语齐全，
    //    缺一门语言就会在屏幕上露出「??」。
    {"set_title",      {"设置", "Settings", "Einstellungen", "Impostazioni", "設定", "설정"}},
    {"back",           {"返回", "Back", "Zurück", "Indietro", "戻る", "돌아가기"}},
    {"sec_tools",      {"监听工具", "Monitored tools", "Beobachtete Tools", "Strumenti monitorati",
                        "監視ツール", "모니터링 도구"}},
    {"sec_alerts",     {"提醒规则", "Alert rules", "Hinweisregeln", "Regole di avviso",
                        "通知ルール", "알림 규칙"}},
    {"sec_window",     {"小窗行为", "Popover behaviour", "Mini-Panel-Verhalten",
                        "Comportamento pannello", "小窓の挙動", "창 동작"}},
    {"sec_sources",    {"数据源", "Data sources", "Datenquellen", "Origini dati",
                        "データソース", "데이터 소스"}},
    {"alert_states",   {"需要提醒的状态", "Alert on these states", "Diese Zustände melden",
                        "Questi stati segnalati", "通知する状態", "다음 상태 알림"}},
    {"sound",          {"提示音", "Alert sound", "Hinweiston", "Suono di avviso",
                        "通知音", "알림 소리"}},
    {"sys_notify",     {"系统通知", "System notifications", "Systemmitteilungen",
                        "Notifiche di sistema", "システム通知", "시스템 알림"}},
    {"on_top",         {"常驻置顶", "Keep on top", "Immer oben halten", "Sempre in primo piano",
                        "常に手前に表示", "항상 최상단"}},
    {"max_rows",       {"每组最多显示", "Rows per group", "Zeilen pro Gruppe", "Righe per gruppo",
                        "グループ別最大件数", "그룹당 최대 표시"}},
    {"edge_dock",      {"右缘侧边栏", "Edge sidebar", "Seitenleiste am Rand",
                        "Barra laterale sul bordo", "右端のサイドバー", "가장자리 사이드바"}},
    {"note_edge",      {"关闭后右缘不再常驻，提醒仍走系统通知与提示音",
                        "Off clears the edge; alerts still come",
                        "Aus = Rand leer; Banner und Ton bleiben",
                        "Spento = bordo vuoto; avvisi restano",
                        "オフで右端は空、通知はバナーと音で届く",
                        "끄면 가장자리는 비고 알림은 배너·소리로"}},
    {"src_scan",       {"本地日志扫描", "Local log scan", "Lokaler Log-Scan", "Scansione log locale",
                        "ローカルログ走査", "로컬 로그 스캔"}},
    {"src_hook",       {"Hook 收件箱", "Hook inbox", "Hook-Postfach", "Casella hook",
                        "Hook 受信箱", "훅 수신함"}},
    // 稿子这一格写的是「新增的工具会立即出现在导航与分组中」——我们按内置采集器编译，
    // 没有增删这条路，所以脚注说的是真话而不是稿子那句。
    {"note_tools",     {"工具由内置采集器决定，这里不能增删",
                        "Collectors are built in — tools can't be added here",
                        "Sammler sind fest eingebaut, hier nicht ergänzbar",
                        "I raccoglitori sono integrati, qui non si aggiungono",
                        "ツールは内蔵収集器で決まり、ここでは追加不可",
                        "도구는 내장 수집기가 결정, 여기서 추가 불가"}},
    {"note_snooze",    {"稍后提醒默认 20 分钟后恢复", "Snoozed rows come back after 20 min",
                        "Zurückgestellte Meldungen nach 20 Min", "Righe rimandate dopo 20 min",
                        "後で通知は 20 分後に復帰", "잠시 미룸은 20분 후 복구"}},
    {"absent",         {"本机没有", "Not installed", "Nicht installiert", "Non installato",
                        "未インストール", "미설치"}},
    {"more_sec",       {"屏幕不够高，还有 %d 组没摆", "%d sections hidden (window too short)",
                        "%d Bereiche verdeckt (Fenster zu niedrig)",
                        "%d sezioni nascoste (finestra bassa)", "画面が低く %d 項目未表示",
                        "창이 낮아 %d 섹션 미표시"}},
    // 相对时间：数字由外面填，所以这四条是格式串
    {"just_now",       {"刚刚", "just now", "gerade eben", "adesso", "たった今", "방금"}},
    {"min_ago",        {"%d 分钟前", "%d min ago", "vor %d Min", "%d min fa", "%d 分前", "%d분 전"}},
    {"hour_ago",       {"%d 小时前", "%d h ago", "vor %d Std", "%d h fa", "%d 時間前", "%d시간 전"}},
    {"day_ago",        {"%d 天前", "%d d ago", "vor %d Tg", "%d gg fa", "%d 日前", "%d일 전"}},
    // ── 面板补全（r20 的接线／问答详情／授权详情／历史）────────────────────────
    {"nav_history",    {"历史", "History", "Verlauf", "Cronologia", "履歴", "기록"}},
    {"nav_setup",      {"接线", "Connect", "Verbinden", "Collega", "接続", "연결"}},
    {"setup_lead",     {"让 CLI 停在问你的时候，把原话和选项送到这块面板。",
                        "When a CLI stops to ask you something, its question and options land here.",
                        "Wenn eine CLI dich etwas fragt, landen Frage und Optionen hier.",
                        "Quando una CLI si ferma a chiederti qualcosa, domanda e opzioni arrivano qui.",
                        "CLI が質問で止まったとき、原文と選択肢がここに届きます。",
                        "CLI가 질문하며 멈추면 원문과 선택지가 여기로 옵니다."}},
    {"setup_ok",       {"已接线", "Connected", "Verbunden", "Collegato", "接続済み", "연결됨"}},
    {"setup_stale",    {"路径失效", "Script missing", "Skript fehlt", "Script mancante",
                        "参照切れ", "경로 끊김"}},
    {"setup_none",     {"未接线", "Not connected", "Nicht verbunden", "Non collegato",
                        "未接続", "미연결"}},
    {"setup_manual",   {"需手动", "Manual", "Manuell", "Manuale", "手動", "수동"}},
    {"setup_watch",    {"只看状态", "State only", "Nur Status", "Solo stato", "状態のみ", "상태만"}},
    {"setup_install",  {"写入", "Install", "Installieren", "Installa", "設定", "설치"}},
    {"setup_rewrite",  {"重写", "Rewrite", "Neu schreiben", "Riscrivi", "再設定", "다시 쓰기"}},
    {"setup_writer",   {"写入器", "Writer script", "Writer-Skript", "Script writer",
                        "書き込みスクリプト", "기록 스크립트"}},
    {"setup_inbox",    {"收件箱", "Inbox", "Eingang", "Casella", "受信箱", "수신함"}},
    {"setup_cfg",      {"配置", "Config", "Konfiguration", "Configurazione", "設定ファイル", "설정 파일"}},
    {"setup_note",     {"只改本机文件；写配置前先备份。",
                        "Local files only; the existing config is backed up first.",
                        "Nur lokale Dateien; die bestehende Konfiguration wird vorher gesichert.",
                        "Solo file locali; la configurazione esistente viene salvata prima.",
                        "ローカルのファイルだけを変更します。設定は書き換え前にバックアップします。",
                        "로컬 파일만 바꾸며, 쓰기 전에 기존 설정을 백업합니다."}},
    {"setup_wait",     {"接好后让一个 CLI 停下来问你，这里会亮。",
                        "Once connected, the next time a CLI stops to ask, this panel lights up.",
                        "Wenn eine CLI danach fragt, leuchtet dieses Panel auf.",
                        "Dopo il collegamento, quando una CLI chiede, questo pannello si accende.",
                        "接続後、CLI が質問で止まるとここが光ります。",
                        "연결 후 CLI가 질문하며 멈추면 여기가 켜집니다."}},
    {"setup_fail",     {"写入失败", "Install failed", "Installieren fehlgeschlagen",
                        "Installazione fallita", "設定に失敗", "설치 실패"}},
    {"setup_done",     {"%s 已接线", "%s connected", "%s verbunden", "%s collegato",
                        "%s を接続しました", "%s 연결됨"}},
    {"setup_backup",   {"备份 %s", "Backup %s", "Sicherung %s", "Backup %s",
                        "バックアップ %s", "백업 %s"}},
    {"setup_restart",  {"若 CLI 正开着，重新打开一次再试。",
                        "If the CLI is running, reopen it before testing.",
                        "Läuft die CLI noch, öffne sie neu.",
                        "Se la CLI è aperta, riaprila prima di provare.",
                        "CLI を開いたままなら、開き直してから試してください。",
                        "CLI가 열려 있다면 다시 연 뒤 시험하세요."}},
    {"setup_occupied", {"被占用", "Occupied", "Belegt", "Occupato", "使用中", "사용 중"}},
    {"setup_hero",     {"先让它看见你的 agent", "Let it see your agents", "Lass es deine Agents sehen",
                        "Fagli vedere i tuoi agent", "まず agent を見つけさせます", "먼저 agent를 보게 하세요"}},
    {"setup_step1",    {"检测本机 agent", "Detect local agents", "Lokale Agents erkennen",
                        "Rileva gli agent locali", "ローカル agent を検出", "로컬 agent 감지"}},
    {"setup_step2",    {"接入提问信号", "Wire up questions", "Fragesignale verbinden",
                        "Collega i segnali di domanda", "質問シグナルを接続", "질문 신호 연결"}},
    {"setup_avail",    {"%d 个可用", "%d available", "%d verfügbar", "%d disponibili",
                        "%d 個利用可", "%d개 사용 가능"}},
    {"setup_hooknote", {"日志只看得出「停住了」，看不出它在问你什么。把 CLI 的 Notification 钩子接到本机脚本，问题原文就会写进收件箱；面板只读它。",
                        "Logs show that a CLI stopped, not what it asks. Point the CLI's Notification hook at the local script below and the exact question is written to the inbox; the panel only reads it.",
                        "Logs zeigen nur, dass eine CLI angehalten hat, nicht was sie fragt. Richte den Notification-Hook der CLI auf das lokale Skript unten, dann landet die Frage im Postfach; das Panel liest nur mit.",
                        "I log dicono solo che una CLI si è fermata, non cosa chiede. Collega l'hook Notification della CLI allo script locale qui sotto: la domanda finisce nella casella, il pannello la legge soltanto.",
                        "ログでは「止まった」ことしか分からず、何を聞いているかは分かりません。CLI の Notification フックを下のローカルスクリプトに向けると、質問原文が受信箱に書き込まれます。パネルは読むだけです。",
                        "로그로는 CLI가 멈춘 것만 알 수 있고 무엇을 묻는지는 알 수 없습니다. CLI의 Notification 훅을 아래 로컬 스크립트로 연결하면 질문 원문이 수신함에 기록됩니다. 패널은 읽기만 합니다."}},
    {"setup_nohook",   {"ZCode、WorkBuddy、OpenCode 没有可写的通知钩子，只读日志。",
                        "ZCode, WorkBuddy and OpenCode expose no writable notification hook — their logs are read only.",
                        "ZCode, WorkBuddy und OpenCode haben keinen schreibbaren Notification-Hook — nur Log-Lesen.",
                        "ZCode, WorkBuddy e OpenCode non hanno un hook Notification scrivibile: si leggono solo i log.",
                        "ZCode・WorkBuddy・OpenCode には書き込める通知フックがなく、ログを読むだけです。",
                        "ZCode, WorkBuddy, OpenCode는 쓸 수 있는 알림 훅이 없어 로그만 읽습니다."}},
    // 第三步：Qoder / ZCode 没有会话级链接，唯一能落到「那一条对话」的入口是它们自己的
    // 托盘/Command Center，而驱动那个入口要辅助功能授权。这一档现在有没有，屏上必须写，
    // 不然用户只会看到「点了半天只唤起 App」，不知道差在哪一格（2026-10-29 就是这么撞上的）。
    {"setup_step3",    {"授权辅助功能", "Allow Accessibility", "Bedienungshilfen erlauben",
                        "Consenti Accessibilità", "アクセシビリティを許可", "보조 기능 허용"}},
    {"setup_ax_on",    {"已授权", "Granted", "Erlaubt", "Concesso", "許可済み", "허용됨"}},
    {"setup_ax_off",   {"未授权", "Not granted", "Nicht erlaubt", "Non concesso",
                        "未許可", "미허용"}},
    // 「托盘里的条目」10-29 放宽：ZCode 那一路点的是它侧栏的任务行，不是托盘。
    // 只写托盘会让看 ZCode 的人以为这一档跟他无关。
    {"setup_axnote",   {"面板要点中客户端界面里的会话条目（Qoder 的托盘、ZCode 的侧栏）才能跳到那一条对话，这一步要辅助功能授权。不授权也能用，只是那一跳只把 App 带到前台。",
                        "To open one exact conversation the panel has to click that session inside the client (Qoder's tray, ZCode's sidebar), which needs Accessibility access. Without it the jump still brings the app forward — nothing more.",
                        "Für den Sprung auf eine einzelne Sitzung muss das Panel den Eintrag in der App anklicken (AblageMenü bei Qoder, Seitenleiste bei ZCode) — dafür sind die Bedienungshilfen nötig. Ohne sie kommt nur die App nach vorn.",
                        "Per aprire una conversazione precisa il pannello deve cliccare quella voce dentro il client (vassoi di Qoder, barra laterale di ZCode): serve Accessibilità. Senza, il salto porta avanti solo l’app.",
                        "特定の会話を開くには、パネルがクライアント画面内のその項目（Qoder のトレイ、ZCode のサイドバー）をクリックする必要があるためアクセシビリティの許可が要ります。未許可ではアプリを前面にするだけになります。",
                        "특정 대화로 가려면 패널이 클라이언트 화면 속 항목(Qoder 트레이, ZCode 사이드바)을 클릭해야 하므로 보조 기능 권한이 필요합니다. 없으면 앱만 앞으로 나옵니다."}},
    {"setup_ax_go",    {"去系统设置", "Open Settings", "Systemeinstellungen öffnen",
                        "Apri Impostazioni", "システム設定を開く", "시스템 설정 열기"}},
    {"setup_ax_done",  {"已开到辅助功能那一格", "The Accessibility pane is open",
                        "Das Bedienungshilfen-Fenster ist offen", "Il pannello Accessibilità è aperto",
                        "アクセシビリティ欄を開きました", "보조 기능 설정 창을 열었습니다"}},
    {"setup_ax_sub",   {"勾上 Agent Ping 后回到面板再点一次，不用重启",
                        "Tick Agent Ping, then click the row again — no restart needed",
                        "Agent Ping anhaken und die Zeile erneut klicken — kein Neustart",
                        "Spunta Agent Ping e clicca di nuovo la riga: non serve riavviare",
                        "Agent Ping をオンにしたら行をもう一度クリック。再起動は不要",
                        "Agent Ping을 켜고 행을 다시 누르면 됩니다. 재시작 불필요"}},
    {"setup_ax_fail",  {"系统设置没能自动打开，手动进：隐私与安全性 → 辅助功能",
                        "Settings didn't open — go there yourself: Privacy & Security → Accessibility",
                        "Die Einstellungen öffneten sich nicht — selbst gehen: Datenschutz & Sicherheit → Bedienungshilfen",
                        "Impostazioni non aperte — vai tu: Privacy e sicurezza → Accessibilità",
                        "設定が開けませんでした。手動で：プライバシーとセキュリティ → アクセシビリティ",
                        "설정이 열리지 않았어요. 직접 가세요: 개인정보 보호 및 보안 → 보조 기능"}},
    {"det_title",      {"提问", "Question", "Frage", "Domanda", "質問", "질문"}},
    {"det_session",    {"会话", "Session", "Sitzung", "Sessione", "セッション", "세션"}},
    {"det_source_val", {"hook 收件箱 · 本机", "hook inbox · local", "Hook-Postfach · lokal",
                        "casella hook · locale", "hook 受信箱 · ローカル", "훅 수신함 · 로컬"}},
    {"det_source_val_db", {"会话库 · 本机", "session store · local", "Sitzungsspeicher · lokal",
                           "archivio sessioni · locale", "セッションストア · ローカル", "세션 스토어 · 로컬"}},
    {"det_source_val_log", {"会话日志 · 本机", "session log · local", "Sitzungsprotokoll · lokal",
                            "log sessioni · locale", "セッションログ · ローカル", "세션 로그 · 로컬"}},
    {"det_sess_n",     {"%d 会话", "%d sessions", "%d Sitzungen", "%d sessioni",
                        "%d セッション", "%d 세션"}},
    {"det_opt_count",  {"%d 个选项", "%d options", "%d Optionen", "%d opzioni",
                        "%d 個の選択肢", "%d개 선택지"}},
    {"det_empty",      {"现在没有待回答的问题。", "No questions are waiting right now.",
                        "Derzeit warten keine Fragen.", "Nessuna domanda in attesa.",
                        "今は答え待ちの質問がありません。", "지금 대기 중인 질문이 없습니다."}},
    {"det_toast",      {"已复制「%s」", "Copied “%s”", "„%s“ kopiert", "Copiato «%s»",
                        "「%s」をコピーしました", "「%s」 복사됨"}},
    {"det_toast_sub",  {"切到 %s 会话，粘贴后回车。", "Switch to the %s session, paste, press Enter.",
                        "Zur %s-Sitzung wechseln, einfügen, Enter.", "Vai alla sessione %s, incolla e premi Invio.",
                        "%s のセッションに移り、貼り付けて Enter。", "%s 세션으로 이동해 붙여넣고 Enter."}},
    {"det_options",    {"选项", "Options", "Optionen", "Opzioni", "選択肢", "선택지"}},
    {"det_copy",       {"复制", "Copy", "Kopieren", "Copia", "コピー", "복사"}},
    {"det_copied",     {"已复制", "Copied", "Kopiert", "Copiato", "コピー済み", "복사됨"}},
    {"det_no_submit",  {"这里不代你提交答案；复制后到终端粘贴。",
                        "Nothing is submitted for you — copy, then paste in the terminal.",
                        "Hier wird nichts gesendet — kopieren und im Terminal einfügen.",
                        "Qui non viene inviato nulla: copia e incolla nel terminale.",
                        "ここからは送信しません。コピーしてターミナルに貼り付けてください。",
                        "여기서 대신 제출하지 않습니다. 복사해 터미널에 붙여넣으세요."}},
    {"det_source",     {"来源", "Source", "Quelle", "Fonte", "取得元", "출처"}},
    {"det_wait",       {"已等", "Waiting", "Wartet", "In attesa", "待機", "대기"}},
    {"perm_title",     {"授权", "Permission", "Berechtigung", "Autorizzazione", "許可", "권한"}},
    {"perm_tool",      {"工具", "Tool", "Werkzeug", "Strumento", "ツール", "도구"}},
    {"perm_message",   {"CLI 原文", "CLI message", "CLI-Meldung", "Messaggio CLI",
                        "CLI の原文", "CLI 원문"}},
    {"perm_hint",      {"授权只能在终端完成。面板不会代你点允许或拒绝，这里只告诉你是哪一条、等了多久。",
                        "Permission is granted in the terminal. The panel never clicks allow or deny for you — it only shows which request it is and how long it has waited.",
                        "Berechtigungen werden im Terminal erteilt. Das Panel klickt nie Erlauben oder Ablehnen für dich — es zeigt nur, welcher Eintrag es ist und wie lange er wartet.",
                        "L'autorizzazione si dà nel terminale. Il pannello non clicca mai consenti o nega al posto tuo: dice solo quale richiesta è e da quanto attende.",
                        "許可はターミナルで行います。パネルが許可／拒否を代わりに押すことはありません。どれが、どれだけ待っているかだけを示します。",
                        "권한은 터미널에서 부여합니다. 패널이 허용/거부를 대신 누르지 않으며, 어떤 요청인지와 얼마나 기다렸는지만 보여 줍니다."}},
    {"perm_status",    {"停在授权", "Waiting for permission", "Wartet auf Freigabe",
                        "In attesa di permesso", "許可待ち", "권한 대기"}},
    {"perm_project",   {"项目", "Project", "Projekt", "Progetto", "プロジェクト", "프로젝트"}},
    {"perm_empty",     {"现在没有停在授权的会话。", "No session is waiting for permission.",
                        "Keine Sitzung wartet auf Freigabe.", "Nessuna sessione attende un permesso.",
                        "許可待ちのセッションはありません。", "권한을 기다리는 세션이 없습니다."}},
    // 那颗「去」按钮的两种真话：有客户端的才敢说「在客户端里打开这条会话」，
    // 纯 CLI 的这一路本机根本没有客户端，按钮只能承诺它真做得到的那件事。
    // （旧文案「切到 %s 的终端」是假的：C++ 版从来没实现过终端跳转。）
    {"land_go_sess",   {"打开客户端里的这条会话", "Open this session in the client",
                        "Diese Sitzung in der App öffnen", "Apri questa sessione nel client",
                        "クライアントでこのセッションを開く", "클라이언트에서 이 세션 열기"}},
    {"land_go_log",    {"打开这条会话的记录目录", "Open this session's log folder",
                        "Protokollordner dieser Sitzung öffnen", "Apri la cartella log di questa sessione",
                        "このセッションのログフォルダを開く", "이 세션의 로그 폴더 열기"}},
    {"hist_done",      {"今日完成", "Finished today", "Heute beendet", "Conclusi oggi",
                        "本日完了", "오늘 완료"}},
    {"hist_latest",    {"回到最新", "Back to latest", "Zu den neuesten", "Torna ai recenti",
                        "最新に戻る", "최신으로"}},
    {"hist_sum",       {"%d 个会话完成", "%d sessions finished", "%d Sitzungen beendet",
                        "%d sessioni concluse", "%d セッション完了", "%d개 세션 완료"}},
    {"hist_empty",     {"今天还没有结束的会话。", "No sessions finished today yet.",
                        "Heute noch keine beendeten Sitzungen.", "Nessuna sessione conclusa oggi.",
                        "今日はまだ終了したセッションがありません。", "오늘 아직 끝난 세션이 없습니다."}},
    // ── r20 版式（340 宽、底部标签、排队式总览）。这组键只服务 r20 那一套结构：
    //    节头带计数与右注、等你回答的琥珀胶囊、等你授权行、44px 标签栏、详情页的 kv 表。
    {"sl_q",           {"等你回答", "Waiting on you", "Wartet auf dich", "In attesa di te",
                        "回答待ち", "답변 대기"}},
    {"sl_p",           {"等你授权", "Waiting for permission", "Wartet auf Freigabe",
                        "In attesa di permesso", "許可待ち", "권한 대기"}},
    {"sl_run",         {"其它在跑", "Also running", "Außerdem läuft", "Altri in corso",
                        "その他実行中", "기타 실행 중"}},
    {"longest",        {"最久 %s", "Oldest %s", "Ältestes %s", "Più vecchio %s",
                        "最長 %s", "최장 %s"}},
    {"confirm_term",   {"在终端确认", "Confirm in the terminal", "Im Terminal bestätigen",
                        "Conferma nel terminale", "ターミナルで確認", "터미널에서 확인"}},
    {"running_now",    {"在跑", "Running", "Läuft", "In corso", "実行中", "실행 중"}},
    {"opt_n",          {"%d 个选项", "%d options", "%d Optionen", "%d opzioni",
                        "%d 個の選択肢", "%d개 옵션"}},
    {"step_ago",       {"上一步 %s 前", "last step %s ago", "letzter Schritt vor %s",
                        "ultimo passo %s fa", "前回の操作 %s前", "마지막 단계 %s 전"}},
    {"turns_n",        {"%d 轮", "%d turns", "%d Runden", "%d turni",
                        "%d ターン", "%d 턴"}},
    {"skip",           {"跳过", "Skip", "Überspringen", "Salta", "スキップ", "건너뛰기"}},
    {"tab_overview",   {"总览", "Overview", "Übersicht", "Panoramica", "概要", "개요"}},
    {"empty_none",     {"没有等你处理的事", "Nothing needs you", "Nichts wartet auf dich",
                        "Niente richiede te", "対応待ちはありません", "처리할 일이 없습니다"}},
    {"empty_live",     {"「%s」还在跑。它一停下来问你，这里会亮起来。",
                        "“%s” is still running. When it stops to ask you, this lights up.",
                        "„%s“ läuft noch. Sobald es dich fragt, leuchtet es hier.",
                        "«%s» è ancora in corso. Quando si ferma a chiederti, qui si accende.",
                        "「%s」は実行中です。質問で止まるとここが光ります。",
                        "「%s」은 아직 실행 중입니다. 질문하며 멈추면 여기가 켜집니다."}},
    {"empty_idle",     {"今天还没有会话需要介入。有新的提问或授权请求时，菜单栏会亮起并提醒。",
                        "No session needs you today. When a question or permission request arrives, the menu bar lights up.",
                        "Heute braucht keine Sitzung dich. Bei einer neuen Frage oder Freigabe leuchtet die Menüleiste.",
                        "Oggi nessuna sessione richiede te. A una nuova domanda o richiesta di permesso si accende la barra dei menu.",
                        "今日は対応が必要なセッションがありません。新しい質問や許可要求があるとメニューバーが光ります。",
                        "오늘은 대응할 세션이 없습니다. 새 질문이나 권한 요청이 오면 메뉴 막대가 켜집니다."}},
    {"det_optlab",     {"%d 个选项 · 点哪个都只复制，不代提交",
                        "%d options · any click only copies, never submits",
                        "%d Optionen · Klick kopiert nur, sendet nie",
                        "%d opzioni · il clic copia soltanto, non invia",
                        "%d 個の選択肢 · どれもコピーのみ、送信はしません",
                        "%d개 옵션 · 클릭은 복사만, 제출하지 않음"}},
    {"det_rec",        {"推荐", "Suggested", "Empfohlen", "Consigliato",
                        "おすすめ", "추천"}},
    {"det_hint_q",     {"复制后切到 %s 的该会话，粘贴、回车。面板不替你把答案发出去。",
                        "Copy, switch to that %s session, paste, press Enter. The panel never sends the answer.",
                        "Kopieren, zur %s-Sitzung wechseln, einfügen, Enter. Das Panel sendet nie.",
                        "Copia, vai a quella sessione %s, incolla, Invio. Il pannello non invia mai.",
                        "コピーして %s の該当セッションで貼り付け、Enter。パネルは送信しません。",
                        "%s 세션으로 이동해 붙여넣고 Enter. 패널은 답을 보내지 않습니다."}},
    {"hist_rail",      {"轮 · 今日 %d 个会话完成", "turns · %d sessions finished today",
                        "Runden · %d Sitzungen heute beendet", "turni · %d sessioni concluse oggi",
                        "ターン · 本日 %d セッション完了", "턴 · 오늘 %d개 세션 완료"}},
    {"hist_span",      {"08:00 – 24:00", "08:00 – 24:00", "08:00 – 24:00",
                        "08:00 – 24:00", "08:00 – 24:00", "08:00 – 24:00"}},
    {"copy",           {"复制", "Copy", "Kopieren", "Copia", "コピー", "복사"}},
    {"set_alert",      {"提醒", "Alerts", "Hinweise", "Avvisi", "通知", "알림"}},
    {"set_access",     {"接入", "Connection", "Anbindung", "Collegamento",
                        "接続", "연결"}},
    {"set_ui",         {"界面", "Interface", "Oberfläche", "Interfaccia",
                        "表示", "인터페이스"}},
    {"set_dnd",        {"免打扰", "Do not disturb", "Nicht stören", "Non disturbare",
                        "おやすみモード", "방해 금지"}},
    {"set_dnd_sub",    {"暂停新提醒，不清账本", "Pause new alerts, keep the ledger",
                        "Neue Hinweise pausieren, Zähler bleiben",
                        "Sospendi i nuovi avvisi, il conteggio resta",
                        "新しい通知を止めます。記録は残ります",
                        "새 알림을 멈추고 기록은 유지"}},
    {"set_claim",      {"权益到账提醒", "Reward alerts", "Gutschein-Hinweise",
                        "Avvisi premi", "特典のお知らせ", "쿠폰 도착 알림"}},
    {"set_claim_sub",  {"有券时弹横幅，不点不收；只读不代领",
                        "Stays until dismissed — read-only, no auto-claim",
                        "Bleibt bis zum Schließen — nur lesend",
                        "Resta finché non lo chiudi — sola lettura",
                        "閉じるまで表示・読み取り専用",
                        "닫을 때까지 유지 — 읽기 전용"}},
    {"set_launch",     {"登录时启动", "Launch at login", "Beim Anmelden starten",
                        "Avvia all'accesso", "ログイン時に起動", "로그인 시 시작"}},
    {"set_launch_sub", {"macOS LaunchAgent · Linux autostart",
                        "macOS LaunchAgent · Linux autostart",
                        "macOS LaunchAgent · Linux autostart",
                        "macOS LaunchAgent · Linux autostart",
                        "macOS LaunchAgent · Linux autostart",
                        "macOS LaunchAgent · Linux autostart"}},
    {"set_recheck",    {"重新运行接入检测", "Re-run detection", "Erkennung erneut starten",
                        "Ripeti il rilevamento", "検出をやり直す", "감지 다시 실행"}},
    {"set_recheck_sub",{"检测本机 agent 与 hook 收件箱", "Check local agents and the hook inbox",
                        "Lokale Agents und Hook-Postfach prüfen",
                        "Controlla agent locali e casella hook",
                        "ローカル agent と hook 受信箱を確認",
                        "로컬 agent와 훅 수신함 확인"}},
    {"set_agents",     {"监控的 agent", "Monitored agents", "Überwachte Agents",
                        "Agent monitorati", "監視する agent", "모니터링 agent"}},
    {"set_agents_sub", {"来自内置采集器", "From the built-in collectors",
                        "Aus den eingebauten Sammlern", "Dai raccoglitori integrati",
                        "内蔵収集器から", "내장 수집기에서"}},
    {"set_lang",       {"语言", "Language", "Sprache", "Lingua", "言語", "언어"}},
    {"set_lang_sub",   {"六语", "Six languages", "Sechs Sprachen", "Sei lingue",
                        "6 言語", "6개 언어"}},
    {"set_data",       {"数据", "Data", "Daten", "Dati", "データ", "데이터"}},
    {"set_data_sub",   {"读本机工具自己写的日志与 hook 收件箱；Gemini／Antigravity 只走 127.0.0.1。ZCode 的额度是拿你已存的 key 向 open.bigmodel.cn 发一次只读请求。会话正文不出本机。",
                        "Reads the logs your own tools write plus the hook inbox; Gemini/Antigravity only over the 127.0.0.1 port. ZCode's quota is one read-only request to open.bigmodel.cn with your stored key. Session text stays local.",
                        "Liest die Logs Ihrer Werkzeuge und das Hook-Postfach; Gemini/Antigravity nur über 127.0.0.1. ZCodes Kontingent: eine Lese-Anfrage an open.bigmodel.cn mit Ihrem gespeicherten Schlüssel. Sitzungstexte bleiben lokal.",
                        "Legge i log dei tuoi strumenti e la casella hook; Gemini/Antigravity solo su 127.0.0.1. Il quota ZCode è una richiesta di lettura a open.bigmodel.cn con la chiave già salvata. I testi restano sul Mac.",
                        "各ツールが書くログと hook 受信箱、Gemini／Antigravity は 127.0.0.1 のポートのみ。ZCode の枠だけ、すでに保存済みの鍵で open.bigmodel.cn へ読み取り専用リクエストを 1 回出します。会話の本文は外に出ません。",
                        "도구가 남긴 로그와 훅 수신함, Gemini/Antigravity는 127.0.0.1 포트만 읽습니다. ZCode 한도만 이미 저장된 키로 open.bigmodel.cn에 읽기 전용 요청을 한 번 보냅니다. 대화 본문은 기기를 벗어나지 않습니다."}},
    {"set_license",    {"许可", "License", "Lizenz", "Licenza", "ライセンス", "라이선스"}},
    {"set_license_sub",{"Apache-2.0 · 字体 SIL OFL · Dear ImGui MIT",
                        "Apache-2.0 · fonts SIL OFL · Dear ImGui MIT",
                        "Apache-2.0 · Schriften SIL OFL · Dear ImGui MIT",
                        "Apache-2.0 · font SIL OFL · Dear ImGui MIT",
                        "Apache-2.0 · フォント SIL OFL · Dear ImGui MIT",
                        "Apache-2.0 · 폰트 SIL OFL · Dear ImGui MIT"}},
    {"set_proto",      {"快照", "Snapshot", "Momentaufnahme", "Istantanea",
                        "スナップショット", "스냅샷"}},
    {"set_proto_sub",  {"列表与数字为最近一次本机扫描结果；接线页的检测与命令均在本机真实执行。",
                        "Lists and numbers come from the latest local scan; the checks and commands on the setup screen run for real, locally.",
                        "Listen und Zahlen stammen vom letzten lokalen Scan; Prüfungen und Befehle der Einrichtung laufen wirklich lokal.",
                        "Elenchi e numeri dall'ultima scansione locale; i controlli e i comandi della schermata di configurazione vengono eseguiti davvero in locale.",
                        "一覧と数字は直近のローカル走査結果です。接続画面の検出とコマンドは本機で実際に実行します。",
                        "목록과 숫자는 최근 로컬 스캔 결과이며, 연결 화면의 감지와 명령은 본 기기에서 실제로 실행됩니다."}},
    {"open",           {"打开", "Open", "Öffnen", "Apri", "開く", "열기"}},
    {"manage",         {"管理", "Manage", "Verwalten", "Gestisci", "管理", "관리"}},
    {"setup_hero_sub", {"Agent Ping 不连服务器：它读本机日志判断谁在跑、谁在等你，再在菜单栏提醒你。两步接完。",
                        "Agent Ping has no server: it reads local logs to see who is running and who waits for you, then alerts from the menu bar. Two steps.",
                        "Agent Ping hat keinen Server: Es liest lokale Logs und meldet sich aus der Menüleiste. Zwei Schritte.",
                        "Agent Ping non ha server: legge i log locali e avvisa dalla barra dei menu. Due passi.",
                        "Agent Ping はサーバーに接続しません。ローカルログを読み、メニューバーで知らせます。2 ステップです。",
                        "Agent Ping은 서버에 연결하지 않습니다. 로컬 로그를 읽고 메뉴 막대에서 알립니다. 두 단계입니다."}},
    {"setup_n_agents", {"%d 个可用", "%d available", "%d verfügbar", "%d disponibili",
                        "%d 個利用可", "%d개 사용 가능"}},
    // ── r20 版式收尾：稿子里几处带占位符的短句。%s 那一段由外面填，所以要六语各留一个洞。
    {"wait_for",       {"等 %s", "%s waiting", "%s wartet", "%s in attesa", "%s 待ち", "%s 대기"}},
    {"src_signal",     {"信号来源", "Signal source", "Signalquelle", "Origine segnale",
                        "シグナル元", "신호 출처"}},
    {"hist_win",       {"%s – %s", "%s – %s", "%s – %s", "%s – %s", "%s – %s", "%s – %s"}},
    // 接线屏两条脚注：粗体那截（收件箱路径 / 文件名形状）在稿子里是 <b>，
    // 这里用 %s 占位，绘制时按「%s 前 / %s 本身 / %s 后」三段分别上色。
    {"setup_inbox_note",
        {"日志只看得出「停住了」，看不出「在问你什么」。把 CLI 的 Notification 钩子接到下面的脚本，"
         "问题原文就会写进收件箱 %s。Agent Ping 只读它，从不写它。",
         "Logs show that a CLI stopped, not what it asks. Point the CLI's Notification hook at the script "
         "below and the exact question lands in the inbox %s. Agent Ping only reads it, never writes it.",
         "Logs zeigen nur, dass eine CLI angehalten hat, nicht was sie fragt. Richte den Notification-Hook "
         "der CLI auf das Skript unten, dann landet die Frage im Postfach %s. Agent Ping liest nur, schreibt nie.",
         "I log dicono solo che una CLI si è fermata, non cosa chiede. Collega l'hook Notification della CLI "
         "allo script qui sotto: la domanda finisce nella casella %s. Agent Ping la legge soltanto, non ci scrive.",
         "ログでは「止まった」ことしか分からず、何を聞いているかは分かりません。CLI の Notification フックを"
         "下のスクリプトに向けると、質問原文が受信箱 %s に書き込まれます。Agent Ping は読むだけで、書きません。",
         "로그로는 CLI가 멈춘 것만 알 수 있고 무엇을 묻는지는 알 수 없습니다. CLI의 Notification 훅을 아래 "
         "스크립트로 연결하면 질문 원문이 수신함 %s 에 기록됩니다. Agent Ping은 읽기만 하고 쓰지 않습니다."}},
    // 跨平台脚注：本机收件箱后面括住另一套系统的默认位置（稿子同款）。
    {"setup_os_hint",  {"（%s：%s）", " (%s: %s)", " (%s: %s)", " (%s: %s)",
                        "（%s：%s）", "(%s: %s)"}},
    {"setup_files_note",
        {"Qoder CLI 挂同一条命令即可。文件名形状 %s。",
         "Qoder CLI uses the same command. File name shape %s.",
         "Qoder CLI nutzt denselben Befehl. Dateinamensmuster %s.",
         "Qoder CLI usa lo stesso comando. Formato del nome file %s.",
         "Qoder CLI も同じコマンドです。ファイル名は %s 形式。",
         "Qoder CLI도 같은 명령을 씁니다. 파일 이름 형태는 %s."}},
    {"setup_cfg_note", {"%s · 追加 hooks 段", "%s · append the hooks block", "%s · hooks-Block anhängen",
                        "%s · aggiungi il blocco hooks", "%s · hooks を追記", "%s · hooks 블록 추가"}},
    {"setup_copied",   {"已复制接入脚本", "Setup snippet copied", "Einrichtungsschnipsel kopiert",
                        "Frammento di configurazione copiato", "設定スニペットをコピーしました",
                        "설정 스니펫 복사됨"}},
    {"setup_copied_sub",{"粘到终端回车即可落盘", "Paste into a terminal and press Enter to write it",
                        "In ein Terminal einfügen und Enter drücken", "Incolla nel terminale e premi Invio",
                        "ターミナルに貼り付けて Enter", "터미널에 붙여넣고 Enter"}},
    {"setup_waitline", {"等待第一个信号……收到后总览会出现「等你回答」。",
                        "Waiting for the first signal… once it arrives, “Waiting on you” shows up in Overview.",
                        "Warte auf das erste Signal… danach erscheint „Wartet auf dich“ in der Übersicht.",
                        "In attesa del primo segnale… poi compare «In attesa di te» nella panoramica.",
                        "最初のシグナルを待っています…届くと概要に「回答待ち」が出ます。",
                        "첫 신호를 기다리는 중… 도착하면 개요에 「답변 대기」가 나타납니다."}},
    {"set_dnd_note",   {"settings.txt · dnd", "settings.txt · dnd", "settings.txt · dnd",
                        "settings.txt · dnd", "settings.txt · dnd", "settings.txt · dnd"}},
    {"set_sound_note", {"settings.txt · sound", "settings.txt · sound", "settings.txt · sound",
                        "settings.txt · sound", "settings.txt · sound", "settings.txt · sound"}},
    {"set_top_note",   {"settings.txt · on_top", "settings.txt · on_top", "settings.txt · on_top",
                        "settings.txt · on_top", "settings.txt · on_top", "settings.txt · on_top"}},
    {"set_state_note", {"settings.txt · %s", "settings.txt · %s", "settings.txt · %s",
                        "settings.txt · %s", "settings.txt · %s", "settings.txt · %s"}},
    {"set_lang_note",  {"AGENTPING_LANG · 六语", "AGENTPING_LANG · six languages",
                        "AGENTPING_LANG · sechs Sprachen", "AGENTPING_LANG · sei lingue",
                        "AGENTPING_LANG · 6 言語", "AGENTPING_LANG · 6개 언어"}},
    {"set_agents_ids", {"%s", "%s", "%s", "%s", "%s", "%s"}},
    {"set_on_top",     {"常驻置顶", "Keep on top", "Immer oben halten", "Sempre in primo piano",
                        "常に手前に表示", "항상 최상단"}},
    {"span_contig",    {"连续 %s", "%s straight", "%s am Stück", "%s di fila",
                        "連続 %s", "%s 연속"}},
    // ── 落点回执（2026-10-29）───────────────────────────────────────────────
    // 用户原话：「怎么点击 qoder 的任务打开的是文件夹，不是应该定位到对应会话吗」。
    // 所以那一跳落到哪一层要写在屏上：主行说清落到哪、副行说下一步由他做的那件事；
    // 平台侧那句人话只进 [落点] 日志（六语表里没有它，上屏会把中文漏进德/日界面）。
    {"land_sess",      {"已定位到这条会话", "That session is now in front",
                        "Diese Sitzung wurde geöffnet", "Sessione aperta",
                        "このセッションを開きました", "해당 세션을 열었습니다"}},
    {"land_tray",      {"这条没在客户端托盘列出的会话里", "That session isn't in the client's tray list",
                        "Diese Sitzung steht nicht in der Ablageliste der App",
                        "Questa sessione non è nell'elenco del tray del client",
                        "このセッションはクライアントのトレイ一覧に出ていません",
                        "이 세션은 클라이언트 트레이 목록에 없습니다"}},
    // 10-29 改字：这一档原来写「在客户端里搜不到这条会话」，那是 ⌘K 那一路的说法。
    // 命令中心撤掉后没有任何检索发生，再说「搜不到」就是编一个没跑过的动作。
    // 现在这句只陈述结果：客户端里没能点到这一条（侧栏没列它／窗口没建起来／点了没换都算）。
    {"land_miss",      {"客户端里没能点到这一条会话", "Couldn't open that session inside the client",
                        "In der App ließ sich diese Sitzung nicht öffnen",
                        "La sessione non è stata aperta nel client",
                        "クライアント内でこのセッションを開けませんでした",
                        "클라이언트에서 해당 세션을 열지 못했습니다"}},
    // 10-29 新增：这一条建得比 ZCode 本次启动晚（实测：本次启动后新建的 15 条零命中）。
    // 不复用 land_copy 那句「对着标题在列表里找」——列表里根本没有它，那是给人指一条死路。
    {"land_newrun",    {"这条比 ZCode 本次启动还新", "This session is newer than ZCode's current run",
                        "Diese Sitzung ist neuer als ZCodes aktueller Lauf",
                        "Questa sessione è più recente dell'avvio corrente di ZCode",
                        "このセッションは ZCode の今回の起動より新しい",
                        "이 세션은 ZCode의 현재 실행보다 최근에 만들어졌습니다"}},
    {"land_newrun_sub",{"它建于本次启动之后，ZCode 的列表里还没有它 — 标题已复制",
                        "Created after that start, so it isn't in ZCode's list yet — title copied",
                        "Nach diesem Start erstellt — deshalb fehlt es in ZCodes Liste; Titel kopiert",
                        "Creata dopo l'avvio: non è ancora nell'elenco di ZCode — titolo copiato",
                        "今回の起動の後に作られたため ZCode の一覧にありません — タイトルをコピーしました",
                        "현재 실행 이후에 만들어져 ZCode 목록에 없습니다 — 제목을 복사했습니다"}},
    {"land_app",       {"只把 %s 带到了前台", "Only brought %s to the front",
                        "%s wurde nur in den Vordergrund geholt",
                        "%s è stata portata solo in primo piano",
                        "%s を前面に出しただけです", "%s 앱만 앞으로 불러왔습니다"}},
    // 10-29 新增：ZCode 一个窗口都没有时，这一跳会先替它把窗口要回来。实测 reopen 3 秒内出窗，
    // 但无障碍树还要长一会儿；面板一跳只等 2.4 秒（4 轮 ×600ms），没长出来就返回 5＝这一档。
    // 主行只说「正在打开」，不说「已经开好」——数到窗口不等于那棵树已经能点。
    {"land_ocli",      {"终端里的会话：resume 命令已复制", "A terminal session: resume command copied",
                        "Terminal-Sitzung: Resume-Befehl kopiert", "Sessione di terminale: comando resume copiato",
                        "ターミナルのセッション：resume コマンドをコピー", "터미널 세션: resume 명령 복사됨"}},
    {"land_ocli_sub",  {"粘进终端就回到那一条对话", "Paste it in a terminal to return to that session",
                        "Ins Terminal einfügen, um dorthin zurückzukehren", "Incolla nel terminale per tornare alla sessione",
                        "ターミナルに貼り付けるとそのセッションに戻る", "터미널에 붙여넣으면 그 세션으로 돌아감"}},
    {"land_wake",      {"ZCode 的窗口正在打开", "ZCode is opening its window",
                        "ZCode öffnet gerade ein Fenster", "ZCode sta aprendendo una finestra",
                        "ZCode がウィンドウを開いています", "ZCode 창을 여는 중입니다"}},
    {"land_wake_sub",  {"界面还要几秒才长出来 — 稍等一下再点这一行就能落到那条会话",
                        "Its UI needs a few more seconds — click that row again shortly",
                        "Die Oberfläche braucht ein paar Sekunden — gleich erneut auf die Zeile",
                        "L'interfaccia ha bisogno di qualche secondo: clicca di nuovo la riga",
                        "画面の立ち上がりに数秒かかります —少し待ってからもう一度この行をクリック",
                        "화면이 뜨는 데 몇 초 걸립니다 — 잠시 후 이 줄을 다시 누르세요"}},
    // 「贴一下就能到」10-29 撤掉：Qoder 托盘和 ZCode 侧栏都没有能粘贴的检索框（前者只有最近
    // 12 条列表，后者只有任务列表），那句话承诺了一个客户端里不存在的动作。改成只说怎么找。
    {"land_copy",      {"标题已复制 — 在它的会话列表里对着这个标题找",
                        "Title copied — match it against the client's session list",
                        "Titel kopiert — in der Sitzungsliste der App danach suchen",
                        "Titolo copiato — cercalo nell'elenco delle sessioni",
                        "タイトルをコピーしました — クライアントの一覧でこのタイトルを探してください",
                        "제목을 복사했습니다 — 클라이언트 목록에서 이 제목으로 찾으세요"}},
    {"land_dir",       {"只打开了记录目录，没到那条会话", "Only the log folder opened — not that session",
                        "Nur der Protokollordner wurde geöffnet — nicht die Sitzung",
                        "Si è aperta solo la cartella log, non la sessione",
                        "ログフォルダを開いただけで、そのセッションではありません",
                        "로그 폴더만 열었고 해당 세션은 아닙니다"}},
    // 记录目录这一档的第二行：这一路根本没有客户端，所以不许借用 land_copy
    // 那句「在它的会话列表里对着这个标题找」——那列表并不存在（2026-10-29 实拍读出来的）。
    {"land_dir_sub",   {"这一路只有命令行，没有客户端可跳；标题已复制",
                        "This one is CLI-only — no client to jump into; title copied",
                        "Diese Sitzung gibt es nur in der CLI — keine App; Titel kopiert",
                        "Questa è solo CLI: nessun client da aprire; titolo copiato",
                        "この経路はCLIのみでクライアントはありません。タイトルはコピーしました",
                        "이 경로는 CLI뿐이라 클라이언트가 없습니다. 제목은 복사했습니다"}},
    {"land_ax",        {"需要辅助功能授权，才能点中那条会话",
                        "Accessibility access is needed to open that exact session",
                        "Für diesen Sprung fehlt der Zugriff auf die Bedienungshilfen",
                        "Serve l'accesso a Accessibilità per aprire quella sessione",
                        "そのセッションを開くにはアクセシビリティの許可が必要です",
                        "해당 세션을 열려면 보조 기능 권한이 필요합니다"}},
    {"land_ax_sub",    {"系统设置里那一格已经打开；拨上后再点一次即可，不用重启",
                        "The settings pane just opened — tick it and click again, no restart",
                        "Das Einstellfenster ist offen — anhaken und erneut klicken, kein Neustart",
                        "Il pannello delle impostazioni è aperto: spuntalo e clicca di nuovo, senza riavviare",
                        "設定パネルを開きました。オンにしてもう一度クリックすれば再起動は不要です",
                        "설정 창을 열었습니다. 켜고 다시 누르면 됩니다. 재시작이 필요 없습니다"}},
    {"land_none",      {"这一跳没落到实处", "The jump landed nowhere",
                        "Der Sprung ging ins Leere", "Il salto non è arrivato a nulla",
                        "この移動はどこにも着地しませんでした", "이동할 곳을 찾지 못했습니다"}},
    {"toast_back_ov",  {"返回总览", "Back to overview", "Zur Übersicht", "Torna alla panoramica",
                        "概要に戻る", "개요로 돌아가기"}},
    // 稿子授权详情里「触发说明」那一行的键，以及设置屏第四节（四档提醒内容）的节头。
    {"perm_trigger",   {"触发说明", "Trigger note", "Auslöser", "Innesco", "トリガー", "트리거"}},
    {"set_states",     {"提醒内容", "Alert types", "Hinweisarten", "Tipi di avviso",
                        "通知の種類", "알림 종류"}},
    {"det_sess_today", {"%d 会话 · 今日", "%d sessions · today", "%d Sitzungen · heute",
                        "%d sessioni · oggi", "%d セッション · 本日", "%d 세션 · 오늘"}},
    {"setup_absent",   {"未安装", "Not installed", "Nicht installiert", "Non installato",
                        "未インストール", "미설치"}},
    // ── r31 版式的固定文案 ────────────────────────────────────────────────
    {"r_all",          {"全部", "All", "Alle", "Tutti", "すべて", "전체"}},
    {"r_sessions",     {"会话", "Sessions", "Sitzungen", "Sessioni", "セッション", "세션"}},
    {"r_usage_tab",    {"用量与额度", "Usage & limits", "Nutzung & Limits", "Uso e limiti",
                        "使用量と上限", "사용량 및 한도"}},
    // ── 权益领取（view 9）：全部字段来自各家写在自己磁盘上的读数 ──────────────
    {"r_claim_tab",    {"权益", "Rewards", "Vorteile", "Vantaggi", "特典", "혜택"}},
    {"r_no_reading",   {"本机没有它的额度读数", "No quota reading for it on this machine",
                        "Keine Kontingent-Lesung dafür auf diesem Rechner",
                        "Nessuna lettura di quota per esso su questa macchina",
                        "このマシンにはその额度読み取りがない",
                        "이 기기에는 해당 할당량 읽기가 없습니다"}},
    {"r_unwired",      {"未接线", "Not wired", "Nicht angebunden", "Non collegato",
                        "未接続", "미연결"}},
    {"r_hook_hint",    {"statusLine hook 可补", "a statusLine hook can fill it",
                        "Ein statusLine-Hook kann es liefern", "uno statusLine hook può fornirlo",
                        "statusLine hook で補える", "statusLine hook 으로 보강 가능"}},
    {"r_models_tab",   {"模型", "Models", "Modelle", "Modelli", "モデル", "모델"}},
    {"r_models_note",  {"模型明细逐日落盘、不回填；没四档的来源命中画「—」，不拿工具总量拆假模型。",
                        "Per-model detail accrues daily, never backfilled; sources without four-tier show a dash for hit rate.",
                        "Modelldetails täglich, ohne Rückfüllung; Quellen ohne Vier-Stufen zeigen beim Hit einen Strich.",
                        "Dettagli per modello giornalieri, senza backfill; fonti senza quattro livelli mostrano un trattino per hit.",
                        "モデル明細は日次で蓄積・回填なし。四档のないソースのヒット率は「—」。",
                        "모델 상세는 일별로 쌓이며 소급 없음. 4단계 없는 소스의 적중률은 「—」."}},
    {"r_models_none",  {"今日没有模型明细。", "No per-model detail today.",
                        "Heute keine Modelldetails.", "Nessun dettaglio per modello oggi.",
                        "今日のモデル明細なし。", "오늘 모델 상세가 없습니다."}},
    {"r_models_none_seg", {"本段没有分模型记录。", "No per-model records in this range.",
                        "Keine Modelldaten in diesem Zeitraum.", "Nessun dato per modello in questo intervallo.",
                        "この期間にモデル記録なし。", "이 구간에 모델 기록이 없습니다."}},
    {"r_models_sort_tk", {"按量", "By tokens", "Nach Tokens", "Per token", "トークン順", "토큰순"}},
    {"r_models_sort_hit", {"按命中", "By hit rate", "Nach Trefferquote", "Per hit rate", "ヒット率順", "적중률순"}},
    {"r_models_sort_name", {"按名", "By name", "Nach Name", "Per nome", "名前順", "이름순"}},
    {"r_models_sess",  {"会话数", "Sessions", "Sitzungen", "Sessioni", "セッション数", "세션 수"}},
    {"r_models_cover", {"分模型记录自 %s 起 · 本段覆盖 %d 天",
                        "Per-model records since %s · %d days covered",
                        "Modelldaten seit %s · %d Tage abgedeckt",
                        "Dati per modello dal %s · %d giorni coperti",
                        "モデル記録は %s から · 本段 %d 日カバー",
                        "모델 기록 %s 부터 · 이번 구간 %d 일 커버"}},
    {"r_models_share", {"占同工具", "share of tool", "Anteil am Werkzeug",
                        "quota sullo strumento", "同一ツール内比", "도구 내 비율"}},
    {"r_models_all",   {"全部工具", "All tools", "Alle Werkzeuge", "Tutti gli strumenti",
                        "全ツール", "모든 도구"}},
    {"r_claim_head",   {"本机读数能确认的领取", "Claims the local logs can confirm",
                        "Anforderungen laut lokalen Protokollen", "Riscossioni verificabili dai log locali",
                        "ローカルログで確認できる受取", "로컬 로그로 확인할 수 있는 수령"}},
    {"r_claim_ready",  {"现在可领", "Ready to claim", "Jetzt verfügbar", "Disponibile ora",
                        "今受け取れる", "지금 수령 가능"}},
    {"r_claim_done",   {"本期已领", "Claimed", "Abgeholt", "Già riscosso",
                        "受け取り済み", "수령 완료"}},
    {"r_claim_none",   {"当前没有可领", "Nothing to claim", "Nichts verfügbar",
                        "Nulla da riscuotere", "受け取れるものなし", "받을 항목 없음"}},
    // 与上一颗的区别是这一颗只说本机：那家没在日志里报「没有」，只是本机看不到活期。
    // 10-30 实测过差别 —— 19:16 读到空清单，19:47 他领完才出现 500M 那一期。
    {"r_claim_nolocal",{"本机没有活期", "No live period here", "Kein laufender Plan hier",
                        "Nessun periodo attivo qui", "有効な期間はなし", "활성 기간 없음"}},
    {"r_claim_unknown",{"状态未知", "Unknown", "Unbekannt", "Sconosciuto", "状態不明", "상태 모름"}},
    // 数字拆出来单独放大之后，这一格只剩标签：六语都得是「光秃秃一个名词短语」，
    // 不能带「连续…天」那种把数字包在中间的写法，否则拆完读不通。
    {"r_claim_streak_lab", {"连续签到", "day streak", "Tage in Folge", "giorni di fila",
                            "連続日数", "연속 일수"}},
    {"r_claim_opens",  {"本期 %s 起可见", "Opens %s", "Ab %s sichtbar", "Disponibile dalle %s",
                        "%sから利用可", "%s부터 열림"}},
    {"r_claim_sincenone",{"%s 起报没有可领", "None since %s", "Keine seit %s",
                          "Nessuno dalle %s", "%sから受取不可", "%s부터 수령 불가"}},
    {"r_claim_expires",{"%s 后作废", "Expires in %s", "Läuft in %s ab", "Scade tra %s",
                        "%s後に失効", "%s 후 만료"}},
    {"r_claim_legend", {"实线＝知道它什么时候作废；虚线＝只知道它什么时候出现",
                        "Solid = an expiry is known · dashed = only when it appeared",
                        "Durchgehend = Ablauf bekannt · gestrichelt = nur das Erscheinen",
                        "Pieno = scadenza nota · tratteggiato = solo la comparsa",
                        "実線＝失効時刻まで判明／破線＝出現時刻のみ",
                        "실선 = 만료 시각 확인 · 점선 = 등장 시각만"}},
    {"r_claim_last",   {"上次读到可领 %s", "Last ready %s", "Zuletzt bereit %s",
                        "Ultimo pronto %s", "最後に受取可 %s", "마지막 수령 가능 %s"}},
    {"r_claim_seen",   {"读数 %s", "Reading %s", "Messwert %s", "Lettura %s", "読取 %s", "읽은 값 %s"}},
    // 这一行说的是「那家自己什么时候写的盘」，与上一行（它读数里的时刻）和页脚（我们什么时候
    // 读的）是三件事。分开的理由：只有这一行能回答「我们没刷，还是那家没写」。
    {"r_claim_src",    {"本机文件 %s", "File %s", "Datei %s", "File %s", "ファイル %s", "파일 %s"}},
    {"r_claim_alerted", {"上次提醒 %s", "Last alert %s", "Letzte Meldung %s",
                         "Ultimo avviso %s", "前回の通知 %s", "마지막 알림 %s"}},
    {"r_claim_never",  {"还没有提醒过", "No alert yet", "Noch keine Meldung", "Nessun avviso",
                        "通知はまだありません", "알림 없음"}},
    {"r_claim_refresh", {"刷新", "Refresh", "Aktualisieren", "Aggiorna", "更新", "새로고침"}},
    {"r_claim_refreshed", {"已重读本机读数", "Local readings re-read", "Lokale Werte neu gelesen",
                           "Lettura locale aggiornata", "ローカル値を再読み込み", "로컬 값 재확인"}},
    {"r_claim_foot",   {"只读：不代领，不碰登录态", "Read-only: never claims, never reads your login",
                        "Nur lesend: fordert nichts an, liest kein Login",
                        "Sola lettura: non riscuote nulla, non legge il login",
                        "読み取り専用：代行なし・ログイン情報なし",
                        "읽기 전용: 대리 수령 없음, 로그인 정보 접근 없음"}},
    // 2026-10-30 用户：「双击为啥没反应呢，只是提示吗，需要去 agent 领，是吗」。
    // 权益卡原来一个命中区都没有，这三条是接上之后屏上要说的话：
    // open_zone 是那颗命中区的名字（日志与取证序列按它寻址），后两条是点完的回执主行＋副行。
    // 主行复用落点层现成的 land_app／land_none（「只把 X 带到了前台」／「这一跳没落到实处」），
    // 副行必须说清「领」这个动作不在我们手里 —— 与页脚那句只读是同一件事的两种说法。
    {"r_claim_open_zone", {"打开 %s 领", "Open %s to claim", "%s öffnen und abholen",
                           "Apri %s e riscuoti", "%s を開けて受け取る", "%s 열어 수령"}},
    {"r_claim_land_sub", {"领取仍要你自己在那家 App 里点 — 这一层不代领",
                          "Claim it inside that app yourself — this layer never claims for you",
                          "Prämie selbst in der App abholen — diese Ebene fordert nichts an",
                          "Riscuoti tu dentro l'app — questo livello non riscuote nulla",
                          "受け取りはアプリ内であなた自身で — この層は代行しません",
                          "수령은 해당 앱에서 직접 하세요 — 이 계층은 대리 수령하지 않습니다"}},
    {"r_claim_land_none_sub", {"本机没有它的 App，或它没应答 — 这一屏只读磁盘上的读数",
                               "Its app isn't installed here, or it didn't answer — this screen "
                               "only reads what is on disk",
                               "Seine App fehlt hier oder antwortete nicht — diese Ansicht liest "
                               "nur, was auf der Platte steht",
                               "L'app non è installata qui o non risponde — questa schermata legge "
                               "solo ciò che è su disco",
                               "このマシンにその App が無い、または応答しませんでした — この画面はディスク上の値だけ読みます",
                               "이 기기에 해당 앱이 없거나 응답하지 않았습니다 — 이 화면은 디스크 값만 읽습니다"}},
    // 权益卡上那句「差在哪一档」的文案（#132：原来是采集层写死的中文，五语界面上也跟着显示
    // 中文）。采集层只给下面这些键，翻译在这里做。Qoder 那条是 head＋缺口两段式，
    // 模板里的 %s 由 note_arg_key 填。
    {"cl_note_wb_nolog", {"本机没有 ~/.workbuddy/logs/main.log",
                          "No ~/.workbuddy/logs/main.log on this machine",
                          "~/.workbuddy/logs/main.log fehlt auf diesem Rechner",
                          "Nessun ~/.workbuddy/logs/main.log su questa macchina",
                          "このマシンに ~/.workbuddy/logs/main.log がありません",
                          "이 기기에 ~/.workbuddy/logs/main.log 가 없습니다"}},
    {"cl_note_wb_noline", {"main.log 里没有 [Checkin] 这一行（它只在窗口聚焦／页面可见时刷新，开了客户端不等于刷过）",
                           "main.log has no [Checkin] line (it only refreshes while its window is focused or visible — having the client open is not a check-in)",
                           "main.log enthält keine [Checkin]-Zeile (sie wird nur bei fokussiertem oder sichtbarem Fenster aktualisiert — offen heißt nicht eingecheckt)",
                           "main.log non ha righe [Checkin] (si aggiorna solo con la finestra a fuoco o visibile: averlo aperto non è un check-in)",
                           "main.log に [Checkin] の行がありません（ウインドウが前面か表示中のときだけ更新されます。起動している＝チェックイン済みではありません）",
                           "main.log 에 [Checkin] 줄이 없습니다(창이 활성 상태이거나 보일 때만 갱신됩니다. 앱을 켠 것과 체크인은 다릅니다)"}},
    {"cl_note_wb_badjson", {"[Checkin] 那行解析不了", "The [Checkin] line doesn't parse",
                            "Die [Checkin]-Zeile lässt sich nicht lesen",
                            "La riga [Checkin] non è leggibile",
                            "[Checkin] の行を解釈できません", "[Checkin] 줄을 해석할 수 없습니다"}},
    {"cl_note_wb_nofield", {"[Checkin] 那行没有 today_checked_in",
                            "The [Checkin] line has no today_checked_in",
                            "Der [Checkin]-Zeile fehlt today_checked_in",
                            "Nella riga [Checkin] manca today_checked_in",
                            "[Checkin] の行に today_checked_in がありません",
                            "[Checkin] 줄에 today_checked_in 이 없습니다"}},
    {"cl_note_wb_done", {"今天已领 · 下一期 00:00 重新出现（连看三晚都是 00:00 后翻回未领，但没观察到它作废）",
                         "Claimed today · the next round appears at 00:00 (three nights watched: it flips back just after 00:00, and it was never seen expiring)",
                         "Heute abgeholt · die nächste Runde erscheint um 00:00 (drei Nächte beobachtet: kurz nach 00:00 springt es zurück; ein Ablauf war nie zu sehen)",
                         "Riscosso oggi · il prossimo giro appare alle 00:00 (tre notti osservate: torna disponibile subito dopo le 00:00, senza scadenza visibile)",
                         "本日受取済み · 次の回は 00:00 に再表示（3 晩観測：00:00 直後に未受取へ戻る。失効は未観測）",
                         "오늘 수령 완료 · 다음 회차는 00:00 에 다시 나타납니다(3일 밤 관찰: 00:00 직후 미수령으로 돌아가며, 만료는 관측되지 않음)"}},
    {"cl_note_wb_ready", {"今天还没领", "Not claimed yet today", "Heute noch nicht abgeholt",
                          "Non ancora riscosso oggi", "本日はまだ未受取", "오늘 아직 수령하지 않음"}},
    {"cl_note_wb_inactive", {"签到活动当前不是 active", "The check-in campaign is not active right now",
                             "Die Check-in-Aktion ist derzeit nicht aktiv",
                             "La campagna di check-in non è attiva ora",
                             "チェックイン企画は現在 active ではありません",
                             "체크인 이벤트가 현재 active 상태가 아닙니다"}},
    {"cl_note_qd_nodir", {"本机没有 Qoder 的启动日志目录",
                          "No Qoder launch-log directory on this machine",
                          "Kein Qoder-Startlog-Verzeichnis auf diesem Rechner",
                          "Nessuna cartella dei log di avvio di Qoder su questa macchina",
                          "このマシンに Qoder の起動ログフォルダがありません",
                          "이 기기에 Qoder 시작 로그 폴더가 없습니다"}},
    {"cl_note_qd_noline", {"本机 Qoder 日志这一轮没有 [Campaign] 任何一行",
                           "No [Campaign] line in Qoder's logs this round",
                           "In Qoders Logs fand sich diesmal keine [Campaign]-Zeile",
                           "Nessuna riga [Campaign] nei log di Qoder in questo giro",
                           "今回の Qoder ログに [Campaign] の行がありません",
                           "이번 Qoder 로그에 [Campaign] 줄이 없습니다"}},
    {"cl_note_qd_ready", {"它说有得领", "It reports a claim is available",
                          "Es meldet eine verfügbare Prämie", "Segnala un premio disponibile",
                          "受取可能だと報告", "수령 가능하다고 보고"}},
    {"cl_note_qd_done", {"服务端清单说这一期的卡都已领完",
                         "Its server-side list says every card this period is claimed",
                         "Die Serverliste sagt: alle Karten dieser Runde sind abgeholt",
                         "L'elenco lato server dice che tutte le carte di questo periodo sono riscosse",
                         "サーバー側の一覧では今期のカードはすべて受取済み",
                         "서버 목록은 이번 기간 카드를 모두 수령했다고 말합니다"}},
    {"cl_note_qd_none_seen", {"它这一轮说没有可领的，不是本机没读到",
                              "It says there is nothing to claim this round — this machine did read its state",
                              "Es meldet diesmal nichts Verfügbares — der Rechner hat seinen Zustand gelesen",
                              "Dice che non c'è nulla da riscuotere in questo giro: la macchina ha letto il suo stato",
                              "今回は受取可能なしと報告（本機が読めていないわけではありません）",
                              "이번에는 수령 가능한 것이 없다고 보고합니다(이 기기가 못 읽은 것이 아님)"}},
    {"cl_note_qd_none_never", {"这一轮日志里它一直报「没有可领的」",
                               "Every reading in this round says there is nothing to claim",
                               "Jede Meldung dieser Runde sagt: nichts verfügbar",
                               "Ogni lettura di questo giro dice che non c'è nulla da riscuotere",
                               "今回のログでは一貫して「受取可能なし」",
                               "이번 로그는 계속 '수령 가능한 것 없음'을 보고합니다"}},
    {"cl_note_qd_gap", {"%s；卡面文案与面值它本机不写，拿不到",
                        "%s; card copy and face value aren't written locally, so neither can be shown",
                        "%s; Karten-Text und Nennwert schreibt es nicht lokal, daher unbekannt",
                        "%s; testo e valore della carta non sono scritti in locale, quindi non si vedono",
                        "%s。カードの文言と額面は本機に書かれず、取得できません",
                        "%s. 카드 문구와 액면가는 로컬에 기록되지 않아 알 수 없습니다"}},
    {"cl_note_qd_gap_open", {"%s；卡面文案与面值它本机不写，拿不到。你点开过它的活动面板，不再催",
                             "%s; card copy and face value aren't written locally, so neither can be shown. You opened its panel, so it won't be reminded again",
                             "%s; Karten-Text und Nennwert schreibt es nicht lokal, daher unbekannt. Du hast sein Panel geöffnet — keine erneute Meldung",
                             "%s; testo e valore della carta non sono scritti in locale, quindi non si vedono. Hai aperto il suo pannello: nessun altro avviso",
                             "%s。カードの文言と額面は本機に書かれず、取得できません。企画パネルを開いたため、再通知はしません",
                             "%s. 카드 문구와 액면가는 로컬에 기록되지 않아 알 수 없습니다. 활동 패널을 열었으므로 다시 알리지 않습니다"}},
    {"cl_note_zc_nodir", {"本机没有 ZCode 的 app 日志目录",
                          "No ZCode app-log directory on this machine",
                          "Kein ZCode-App-Log-Ordner auf diesem Rechner",
                          "Nessuna cartella di log dell'app ZCode su questa macchina",
                          "このマシンに ZCode のアプリログフォルダがありません",
                          "이 기기에 ZCode 앱 로그 폴더가 없습니다"}},
    {"cl_note_zc_noline", {"它的 app 日志里没有 billing/balance 那一行：这一版不落权益响应",
                           "No billing/balance line in its app log — this build doesn't write the reward response",
                           "Keine billing/balance-Zeile im App-Log — diese Version schreibt die Antwort nicht",
                           "Nessuna riga billing/balance nel log dell'app: questa build non scrive la risposta",
                           "アプリログに billing/balance の行がありません。この版は権限応答を書き込みません",
                           "앱 로그에 billing/balance 줄이 없습니다. 이 버전은 응답을 기록하지 않습니다"}},
    {"cl_note_zc_done", {"面值是它自己响应里的 grant_units（本期发的总额），不是剩余额度；作废时刻同一条给",
                         "Face value is grant_units from its own response (this period's grant), not what's left; the same line gives the expiry",
                         "Der Nennwert ist grant_units aus seiner Antwort (diese Periode), nicht der Rest; dieselbe Zeile nennt den Ablauf",
                         "Il valore è grant_units nella sua risposta (di questo periodo), non il residuo; la stessa riga dà la scadenza",
                         "額面は自身の応答の grant_units（今期の発行総額）で、残高ではありません。失効時刻も同じ行が与えます",
                         "액면가는 응답의 grant_units(이번 주기 지급 총액)이며 잔액이 아닙니다. 만료 시각도 같은 줄에 있습니다"}},
    {"cl_note_zc_gone", {"本机最近一次响应里没有活期（上一行是最后一次读到活期的时刻）；还没领的那一期不写这份日志，所以「有没有券待领」这一路读不到",
                         "No live period in its newest response (the line above is the last one that had one); a period you haven't claimed never reaches this log, so \"is there a coupon?\" is unreadable here",
                         "Kein laufender Plan in der neuesten Antwort (die Zeile oben ist die letzte mit einem); ein noch nicht abgeholter Plan landet nie in diesem Log — ob ein Gutschein wartet, ist hier nicht lesbar",
                         "Nessun periodo attivo nell'ultima risposta (la riga sopra è l'ultima che ne aveva uno); un periodo non ancora riscosso non arriva a questo log: \"c'è un buono?\" qui non è leggibile",
                         "最新の応答に有効な期間はありません（上の行が最後に有効期を読めた時刻）。未受領の期間はこのログに書かれないため、「受け取り可能な券があるか」は判定できません",
                         "최신 응답에 활성 기간이 없습니다(위 줄이 마지막으로 활성 기간을 읽은 시각). 아직 수령하지 않은 기간은 이 로그에 남지 않으므로 '받을 쿠폰이 있는지'는 읽을 수 없습니다"}},
    {"cl_note_zc_empty", {"本机读到的每一条响应里清单都是空的 —— 从没读到过它有额度",
                          "Every response read on this machine lists no plan — a grant has never been seen here",
                          "Jede lokal gelesene Antwort listet keinen Plan — hier wurde nie ein Gutschein gesehen",
                           "Ogni risposta letta su questa macchina non elenca piani: qui non si è mai visto un premio",
                          "このマシンで読んだ応答はすべてリストが空です。額度のある応答は一度もありません",
                          "이 기기에서 읽은 응답은 모두 목록이 비어 있습니다. 한도가 부여된 읽기를 한 번도 못 했습니다"}},
    {"cl_note_zc_other", {"清单里有期，但状态不是本机见过的 active —— 不据此判它现在可领",
                          "A plan is listed, but its status isn't the 'active' seen on this machine — not counted as claimable",
                          "Ein Plan ist gelistet, aber sein Status ist nicht das hier bekannte 'active' — nicht als ausbuchbar gewertet",
                          "Un piano è elencato ma il suo stato non è l''active' visto su questa macchina: non lo contiamo come riscuotibile",
                          "リストに企画がありますが状態はこのマシンで確認済みの active ではないため、受取可とは判定しません",
                          "목록에 계획이 있지만 상태가 이 기기에서 확인된 active가 아니므로 수령 가능으로 판단하지 않습니다"}},
    // 券到账横幅的三段：标题的状态词、正文（有数字／没数字）、落点说明。
    // 与会话横幅同一做法：alert 层不给文案，六种语言都在这张表里现做。
    {"claim_word",     {"有券可领", "Reward ready", "Gutschein verfügbar", "Premio disponibile",
                        "受け取れる特典", "쿠폰 수령 가능"}},
    {"claim_credit",   {"%lld credits 待领", "%lld credits to claim", "%lld Credits abzuholen",
                        "%lld credit da riscuotere", "%lld credits を受取可", "%lld 크레딧 수령 대기"}},
    {"claim_open",     {"本期有可领的权益", "A reward is available", "Ein Gutschein ist bereit",
                        "Un premio è disponibile", "受け取れる特典があります", "받을 수 있는 혜택이 있습니다"}},
    // 落点这句必须用各家屏上真有的那个词（r_claim_tab：权益 / Rewards / Vorteile /
    // Vantaggi / 特典 / 혜택）——德语那版原来写 "Vorteile-Übersicht"，屏幕上没有这个词，
    // 而且 29 字符把整条正文挤到省略号（2026-10-30 实拍 banner_de.png 实测）。
    {"claim_goto",     {"点一下进权益屏", "Tap to open Rewards", "Antippen → Vorteile",
                        "Tocca → Vantaggi", "タップして特典画面へ", "누르면 혜택 화면"}},
    // 点完之后的回执，跟上面那句不是一件事：那句是横幅上的引导，这一句是「已经带你到了」。
    // 拿引导语当回执会在屏上留下一句读不通的话（2026-10-30 实拍 banner_after_click.png）。
    {"claim_opened",   {"已进权益屏", "Rewards opened", "Vorteile geöffnet",
                        "Vantaggi aperti", "特典画面を開きました", "혜택 화면을 열었습니다"}},
    // 自绘横幅那张卡的两个词：表头与右侧入口。文案不进 alert 层（那里只给身份）。
    {"banner_head",    {"权益到账", "Rewards ready", "Gutscheine bereit", "Premi disponibili",
                        "特典が届きました", "쿠폰 도착"}},
    {"banner_view",    {"查看", "View", "Ansehen", "Vedi", "見る", "보기"}},
    {"r_claim_hint",   {"只画各家写在自己磁盘上的读数；拿不到的字段整格不画，也不从别处推算。",
                        "Only fields a vendor writes to its own disk are drawn. Anything unavailable stays blank — never inferred.",
                        "Gezeichnet wird nur, was ein Anbieter selbst auf die Platte schreibt. Fehlendes bleibt leer — nie erschlossen.",
                        "Si mostra solo ciò che ogni fornitore scrive sul proprio disco. Ciò che manca resta vuoto, mai dedotto.",
                        "各ベンダーが自身のディスクに書いた値だけを描きます。取れない項目は空欄のままで、推定しません。",
                        "각 벤더가 자기 디스크에 쓴 값만 그립니다. 없는 항목은 비워 두며 추정하지 않습니다."}},
    {"r_today",        {"今日", "Today", "Heute", "Oggi", "本日", "오늘"}},
    {"r_today_usage",  {"今日用量", "Today’s usage", "Heutige Nutzung", "Uso di oggi",
                        "本日の使用量", "오늘 사용량"}},
    {"r_range_empty", {"所选时段没有用量记录。", "No usage recorded in this period.",
                       "Keine Nutzungsdaten in diesem Zeitraum.", "Nessun utilizzo registrato in questo periodo.",
                       "この期間の使用記録はありません。", "선택한 기간에 사용 기록이 없습니다."}},
    {"r_model_days", {"模型记录覆盖 %d 天", "Model records cover %d days",
                      "Modelldaten für %d Tage", "Dati dei modelli per %d giorni",
                      "モデル記録：%d 日分", "모델 기록: %d일"}},
    {"r_quota_current", {"账户最新读数，不随用量时段切换。", "Latest account readings, independent of the usage period.",
                         "Letzter Kontostand, unabhängig vom Nutzungszeitraum.", "Ultime letture dell’account, indipendenti dal periodo d’uso.",
                         "使用期間とは別の、最新のアカウント読み値です。", "사용 기간과 별개인 최신 계정 판독값입니다."}},
    {"r_per_day", {"按日", "Daily", "Täglich", "Per giorno", "日別", "일별"}},
    {"r_per_month", {"按月", "Monthly", "Monatlich", "Per mese", "月別", "월별"}},
    {"r_account_limits",{"账户额度", "Account limits", "Konto-Limits", "Limiti account",
                        "アカウント上限", "계정 한도"}},
    {"r_5h",           {"5 小时剩余", "5h remaining", "5 Std. übrig", "5h rimanenti",
                        "5時間残り", "5시간 남음"}},
    {"r_week",         {"周余额", "Weekly remaining", "Wochenrest", "Settimana rimanente",
                        "週間残り", "주간 남음"}},
    // 胶囊里的周窗短标签：会话卡右上角只有 ~200pt，全称加进去会把 5 小时窗挤掉。
    {"r_week_short",   {"本周", "wk", "Woche", "sett.", "週間", "주간"}},
    {"r_after_reset",  {"%s 后重置", "%s to reset", "Reset in %s", "Reset tra %s",
                        "リセットまで %s", "%s 후 재설정"}},
    {"r_last_reading", {"上次读数 · 尚未刷新", "Last reading · not refreshed",
                        "Letzter Stand · nicht aktualisiert", "Ultima lettura · non aggiornata",
                        "前回の読み値 · 未更新", "마지막 판독 · 새로고침 안 됨"}},
    {"r_stale_note",   {"额度更新失败；以上为上次成功读数，不代表当前可用量。",
                        "Refresh failed. Last known readings may not reflect available quota.",
                        "Aktualisierung fehlgeschlagen. Der letzte Stand kann von der aktuellen Quote abweichen.",
                        "Aggiornamento non riuscito. L’ultima lettura può non riflettere la quota attuale.",
                        "更新に失敗しました。前回の読み値は現在の残量とは限りません。",
                        "업데이트 실패. 마지막 판독값이 현재 잔량과 다를 수 있습니다."}},
    {"r_stale",        {"待更新", "Stale", "Veraltet", "Da aggiornare", "未更新", "이전 값"}},
    {"r_quota_status", {"额度状态", "Quota status", "Kontingentstatus", "Stato quota", "上限の状態", "한도 상태"}},
    {"r_limit_not_reached", {"未触及上限", "No limit reached", "Kein Limit erreicht", "Limite non raggiunto", "上限未到達", "한도 미도달"}},
    {"r_modes_limited", {"%d 个模式触及上限", "%d modes at limit", "%d Modi am Limit", "%d modalità al limite", "%d モードが上限到達", "%d개 모드 한도 도달"}},
    {"r_limit_only", {"日志仅提供上限状态，具体余量未知。", "The log reports limits only; remaining quota is unknown.",
                      "Das Log meldet nur Limits; das Restkontingent ist unbekannt.", "Il log indica solo i limiti; la quota residua è sconosciuta.",
                      "ログは上限の状態のみ提供します。具体的な残量は不明です。", "로그는 한도 상태만 제공합니다. 구체적인 잔량은 알 수 없습니다."}},
    {"r_pool_gemini", {"Gemini 共享额度", "Shared Gemini quota", "Geteiltes Gemini-Kontingent",
                       "Quota Gemini condivisa", "Gemini 共有額度", "Gemini 공유 한도"}},
    {"r_pool_covers", {"%d 个模型档位共用这份额度", "%d model configs share this quota",
                       "%d Modellkonfigurationen teilen dieses Kontingent",
                       "%d configurazioni modello condividono questa quota",
                       "%d 件のモデル設定がこの額度を共有", "모델 구성 %d개가 이 한도를 공유"}},
    {"r_pool_tiers", {"%d 个推理档位读数一致", "%d thinking tiers report the same reading",
                      "%d Denkstufen melden denselben Stand",
                      "%d livelli di ragionamento riportano la stessa lettura",
                      "思考レベル %d 档の読み値が一致", "추론 단계 %d개의 판독값이 동일"}},
    {"r_pool_split", {"同组读数不一致，按读数分行", "Readings differ in this group; listed per reading",
                      "Abweichende Stände in dieser Gruppe; nach Stand getrennt",
                      "Lettura discordante nel gruppo: righe separate",
                      "同一組の読み値が不一致、読み値ごとに分割", "같은 조의 판독값이 달라 판독별로 나뉨"}},
    {"r_pool_missing", {"另 %d 条无读数", "%d more without a reading", "%d weitere ohne Stand",
                        "altre %d senza lettura", "読み値なしが他に %d 件", "판독값 없는 항목 %d개"}},
    {"r_pool_no_reading", {"无读数", "No reading", "Kein Stand", "Nessuna lettura",
                           "読み値なし", "판독값 없음"}},
    {"r_pool_gemini_basis",
                       {"合并依据：官方说明付费档的第一方 Gemini 模型共用同一份 Gemini 额度。",
                        "Merged because the docs state paid-tier first-party Gemini models share one Gemini quota.",
                        "Zusammengefasst, weil laut Doku die Gemini-eigenen Modelle der Bezahltstufe ein Kontingent teilen.",
                        "Unite perché la documentazione indica che i modelli Gemini first-party a pagamento condividono una quota.",
                        "統合根拠：公式ドキュメント上、有料プランのファーストパーティ Gemini モデルは同一の Gemini 額度を共有します。",
                        "통합 근거: 공식 문서상 유료 등급의 자체 Gemini 모델은 하나의 Gemini 한도를 공유합니다."}},
    {"r_pool_tier_basis",
                       {"按端点自己的模型目录合并同一基模型的推理档位；端点未给独立额度池标识。",
                        "Thinking tiers of one base model are merged per the endpoint's own catalog; no separate pool id is given.",
                        "Denkstufen desselben Basismodells gemäß Katalog des Endpunkts zusammengefasst; keine eigene Pool-Kennung.",
                        "I livelli di ragionamento dello stesso modello base sono uniti dal catalogo dell'endpoint; nessun ID pool separato.",
                        "エンドポイントのモデル目録に従い同一ベースモデルの思考レベルを統合。独立したプール識別子はなし。",
                        "엔드포인트 모델 카탈로그에 따라 동일 기반 모델의 추론 단계를 통합했습니다. 별도 풀 식별자 없음."}},
    // 池行的展开说明：数字来自哪个接口、明细是什么口径，都得写出来让人核对。
    {"r_pool_summary_basis",
                       {"额度池与时间窗照抄 Antigravity 自己的汇总接口（含周窗）。展开是它逐条模型配置报的读数，共 %d 条，只对应 5 小时窗。",
                        "Pool and window are copied from Antigravity's own summary endpoint, weekly window included. Expanded below are its per-model-config readings — %d of them, which cover the 5-hour window only.",
                        "Pool und Fenster stammen unverändert aus Antigravitys eigenem Summary-Endpunkt, inklusive Wochenfenster. Aufgeklappt die Einzelablesungen der Modellkonfigurationen – %d Stück, die nur das 5-Stunden-Fenster betreffen.",
                        "Pool e finestra sono ripresi dall'endpoint di riepilogo di Antigravity, finestra settimanale inclusa. Qui sotto le letture per configurazione modello: %d, riferite solo alla finestra di 5 ore.",
                        "プールと時間枠は Antigravity 自身のサマリーエンドポイントの原文（ウィークリー枠を含む）。展開先はモデル設定ごとの読み値 %d 件で、5 時間枠にのみ対応します。",
                        "풀과 시간 창은 Antigravity 자체 요약 엔드포인트 원문입니다(주간 창 포함). 펼쳐 보면 모델별 설정 판독값 %d개이고, 5시간 창에만 해당합니다."}},
    // 周行没有逐条读数，但这一格管哪些模型必须说得出，且要说清名字的出处。
    {"r_pool_scope_basis",
                       {"展开是端点在这一组的描述里自己列出的成员模型。这一窗它只给整池一个比例，不逐条报数。",
                        "Expanded are the member models the endpoint itself lists in this group's description. This window gives one fraction for the whole pool, not per-config readings.",
                        "Aufgeklappt die Modellnamen, die der Endpunkt in der Gruppenbeschreibung selbst nennt. Dieses Fenster nennt nur einen Anteil für den ganzen Pool – keine Einzelstände.",
                        "Espansi i modelli che l'endpoint elenca nella descrizione di questo gruppo. Questa finestra dà un solo rapporto per tutto il pool, non letture per configurazione.",
                        "展開先はエンドポイントがこのグループの説明で自ら挙げた対象モデルです。この時間枠はプール全体に対する割合のみで、設定別の読み値はありません。",
                        "펼치면 엔드포인트가 이 그룹 설명에 직접 적은 대상 모델입니다. 이 창은 풀 전체 비율만 주고 설정별 판독값은 없습니다."}},
    {"r_pool_names_only", {"该窗不逐条报数", "no per-config reading here", "kein Einzelstand",
                           "nessuna lettura per configurazione", "この枠は設定別なし", "이 창은 항목별 판독 없음"}},
    {"r_remaining",    {"剩余额度", "Remaining balance", "Restguthaben", "Saldo residuo",
                        "残り枠", "남은 한도"}},
    {"r_ends_at",      {"%s 到期", "ends %s", "endet %s", "scade %s", "%s で終了", "%s 만료"}},
    {"r_used_up",      {"已用尽", "Used up", "Aufgebraucht", "Esaurito", "使い切り", "소진됨"}},
    {"r_last_read_at", {"上次读数 %s", "last read %s", "Letzter Stand %s", "ultima lettura %s",
                        "前回の読み値 %s", "마지막 판독 %s"}},
    {"r_balance_stale_note",
                       {"日志里最后一次账户读数，此后日志里没有再写新的余额。",
                        "Last account reading in the log; no newer balance has been logged since.",
                        "Letzter Kontostand im Log; seither wurde kein neuerer Stand protokolliert.",
                        "Ultima lettura dell’account nel log; da allora non è stato registrato un saldo più recente.",
                        "ログ内の最後のアカウント読み値です。以降、新しい残高は記録されていません。",
                        "로그에 기록된 마지막 계정 판독값입니다. 이후 새로운 잔액은 기록되지 않았습니다."}},
    {"r_beyond",       {"已超过今日最长已完成会话", "Beyond today’s longest completed session",
                        "Länger als die längste heutige Sitzung", "Oltre la sessione più lunga di oggi",
                        "本日最長の完了セッションを超過", "오늘 가장 긴 완료 세션 초과"}},
    {"r_turn",         {"第 %d 轮", "Turn %d", "Runde %d", "Turn %d", "%d ターン", "%d번째 턴"}},
    {"r_longest",      {"今日最长 %d 轮", "Longest today %d", "Längste heute %d",
                        "Più lunga oggi %d", "本日最長 %d ターン", "오늘 최장 %d턴"}},
    {"r_session_total",{"会话累计", "Session total", "Sitzung gesamt", "Totale sessione",
                        "セッション合計", "세션 합계"}},
    {"r_turn_explain", {"轮次对照，不代表完成百分比；右端是今天已完成会话的最大轮次。",
                        "A turn comparison, not completion progress. The reference is today’s longest completed session.",
                        "Ein Rundenvergleich, kein Fortschritt. Vergleichswert ist die längste heutige abgeschlossene Sitzung.",
                        "Confronto di turni, non avanzamento. Il riferimento è la sessione completata più lunga di oggi.",
                        "ターン数の比較であり、進捗率ではありません。右端は本日完了セッションの最大ターン数です。",
                        "턴 수 비교일 뿐 완료율이 아닙니다. 오른쪽은 오늘 완료된 세션의 최대 턴 수입니다."}},
    {"r_needs_you",    {"待处理", "Needs you", "Wartet auf dich", "In attesa di te",
                        "対応待ち", "처리 대기"}},
    {"r_longest_first",{"等待最久优先", "Longest waiting first", "Längste Wartezeit zuerst",
                        "Attesa più lunga prima", "待ち時間の長い順", "오래 기다린 순"}},
    {"r_nothing",      {"这边没有待处理事项", "Nothing waiting here", "Hier wartet nichts",
                        "Niente in attesa", "ここには何もありません", "대기 중인 항목 없음"}},
    {"r_try_other",    {"切换工具，或查看今天的完成记录。", "Try another tool or review today’s completed sessions.",
                        "Wechsle das Tool oder sieh dir die heutigen Abschlüsse an.",
                        "Prova un altro strumento o rivedi le sessioni completate oggi.",
                        "別のツールに切り替えるか、本日の完了記録を見てください。",
                        "다른 도구로 전환하거나 오늘 완료 기록을 확인하세요."}},
    {"r_no_match",     {"没有匹配的待处理会话", "No matching requests", "Keine passenden Anfragen",
                        "Nessuna richiesta corrispondente", "一致する待ちはありません",
                        "일치하는 대기 항목 없음"}},
    {"r_search_none",  {"没有匹配的会话", "No matching sessions", "Keine passenden Sitzungen",
                        "Nessuna sessione corrispondente", "一致するセッションはありません",
                        "일치하는 세션 없음"}},
    {"r_search_none_hint",{"换个关键词，或查看全部会话。", "Try another keyword or show all sessions.",
                        "Versuch ein anderes Suchwort oder zeig alle Sitzungen.",
                        "Prova un’altra parola chiave o mostra tutte le sessioni.",
                        "別のキーワードを試すか、すべてのセッションを表示してください。",
                        "다른 검색어를 입력하거나 모든 세션을 표시하세요."}},
    {"r_no_sessions",  {"目前没有会话", "No sessions yet", "Noch keine Sitzungen",
                        "Nessuna sessione", "まだセッションがありません", "아직 세션이 없습니다"}},
    {"r_no_sessions_hint",{"开始使用编码工具后，会话会出现在这里。",
                        "Start a coding session and it will appear here.",
                        "Starte eine Coding-Sitzung, dann erscheint sie hier.",
                        "Avvia una sessione di coding e apparirà qui.",
                        "コーディングを始めると、ここにセッションが表示されます。",
                        "코딩 세션을 시작하면 여기에 표시됩니다."}},
    {"r_done_today",   {"今日完成", "Done today", "Heute erledigt", "Completate oggi",
                        "本日完了", "오늘 완료"}},
    // 队列里那一行不是「在等你回答」，而是「跑完了你还没看过」——状态字必须说清是后者，
    // 否则它和上面那几条真正卡住的请求读起来一模一样。
    {"r_unseen_done",  {"待查看", "Unseen", "Ungesehen", "Da vedere", "未確認", "확인 전"}},
    {"r_view_done",    {"查看今天的完成记录 %d", "Review today’s %d completed sessions",
                        "Heute %d abgeschlossene Sitzungen ansehen",
                        "Rivedi le %d sessioni completate oggi",
                        "本日の完了記録 %d 件を見る", "오늘 완료 기록 %d개 보기"}},
    {"r_show_all",     {"查看全部会话", "Show all sessions", "Alle Sitzungen zeigen",
                        "Mostra tutte le sessioni", "すべてのセッションを表示", "모든 세션 보기"}},
    {"r_search",       {"搜索会话", "Search sessions", "Sitzungen suchen", "Cerca sessioni",
                        "セッションを検索", "세션 검색"}},
    {"r_search_ph",    {"搜索项目、工具或问题", "Search project, tool or request",
                        "Projekt, Tool oder Anfrage suchen", "Cerca progetto, strumento o richiesta",
                        "プロジェクト・ツール・リクエストを検索", "프로젝트, 도구 또는 요청 검색"}},
    {"r_clear",        {"清除搜索", "Clear search", "Suche löschen", "Cancella ricerca",
                        "検索をクリア", "검색 지우기"}},
    {"r_filter_tool",  {"按工具筛选", "Filter by tool", "Nach Tool filtern", "Filtra per strumento",
                        "ツールで絞り込む", "도구로 필터"}},
    {"r_all_sessions", {"全部会话", "All sessions", "Alle Sitzungen", "Tutte le sessioni",
                        "すべてのセッション", "모든 세션"}},
    {"r_scroll_more",  {"滚动到更多工具", "Scroll to more tools", "Zu weiteren Tools scrollen",
                        "Scorri ad altri strumenti", "他のツールへスクロール", "더 많은 도구로 스크롤"}},
    {"r_all_tools_list",{"全部工具列表", "All tools list", "Alle Tools", "Elenco strumenti",
                        "ツール一覧", "도구 목록"}},
    {"r_all_tools",    {"全部工具", "All tools", "Alle Tools", "Tutti gli strumenti",
                        "すべてのツール", "모든 도구"}},
    {"r_tools_n",      {"%d 个工具", "%d tools", "%d Tools", "%d strumenti",
                        "%d 個のツール", "%d개 도구"}},
    {"r_search_tools", {"搜索工具名称", "Search tools", "Tools suchen", "Cerca strumenti",
                        "ツールを検索", "도구 검색"}},
    {"r_tools_word",   {"工具", "tools", "Tools", "strumenti", "ツール", "도구"}},
    {"r_sessions_n",   {"%d 条会话", "%d sessions", "%d Sitzungen", "%d sessioni",
                        "%d セッション", "%d개 세션"}},
    {"r_waiting_n",    {"%d 条待处理", "%d waiting", "%d wartend", "%d in attesa",
                        "%d 件待ち", "%d개 대기"}},
    {"r_no_tools",     {"没有找到工具", "No matching tools", "Keine passenden Tools",
                        "Nessuno strumento corrispondente", "一致するツールがありません",
                        "일치하는 도구 없음"}},
    {"r_try_tool",     {"试试工具名或 CLI、IDE。", "Try a tool name, CLI or IDE.",
                        "Versuche einen Toolnamen, CLI oder IDE.", "Prova un nome, CLI o IDE.",
                        "ツール名や CLI・IDE で試してください。", "도구 이름이나 CLI, IDE로 검색해 보세요."}},
    {"r_total_today",  {"今日总用量", "Total tokens today", "Token gesamt heute",
                        "Token totali oggi", "本日の総使用量", "오늘 총 사용량"}},
    {"r_tools_log",    {"%d 个工具 · 本地记录统计", "%d tools · local log statistics",
                        "%d Tools · lokale Log-Statistik", "%d strumenti · statistiche log locali",
                        "%d ツール · ローカルログ集計", "%d개 도구 · 로컬 로그 집계"}},
    {"r_usage_by",     {"按工具查看", "Usage by tool", "Nach Tool", "Per strumento",
                        "ツール別", "도구별"}},
    {"r_data_note",    {"余额属于工具账户，多条会话共用；不同工具的余额不相加。未取得的额度不显示为 0。",
                        "Limits are shared across an account’s sessions, not added across tools. Missing quota is never shown as zero.",
                        "Limits gelten pro Konto und werden nicht über Tools addiert. Fehlende Quoten werden nie als 0 angezeigt.",
                        "I limiti sono per account e non si sommano tra strumenti. Una quota mancante non viene mostrata come 0.",
                        "上限はアカウント単位で、ツール間で合算しません。取得できない上限は 0 と表示しません。",
                        "한도는 계정 단위이며 도구 간에 합산하지 않습니다. 없는 할당량은 0으로 표시하지 않습니다."}},
    {"r_no_usage",     {"这份快照没有用量明细", "No usage breakdown in this snapshot",
                        "Keine Nutzungsdetails in diesem Stand", "Nessun dettaglio d’uso in questo snapshot",
                        "このスナップショットに使用明細はありません", "이 스냅샷에는 사용 내역이 없습니다"}},
    {"r_no_usage_hint",{"只展示来源记录已有的字段，不从 tokens 推算订阅余额。",
                        "Only source fields are shown. Token counts do not imply subscription quota.",
                        "Nur vorhandene Quellenfelder werden gezeigt. Token-Zahlen sind keine Abo-Quote.",
                        "Solo i campi della fonte. I token non indicano la quota dell’abbonamento.",
                        "記録にある項目だけを表示します。tokens から購読残量は推定しません。",
                        "기록에 있는 항목만 표시합니다. 토큰 수로 구독 잔량을 추정하지 않습니다."}},
    {"r_no_usage_src", {"这个来源今天没有用量或额度记录", "No usage or quota for this source today",
                        "Heute keine Nutzung oder Quote für diese Quelle",
                        "Nessun uso o quota oggi per questa fonte",
                        "このソースには本日の使用量・上限の記録がありません",
                        "이 출처에는 오늘 사용량 또는 할당량 기록이 없습니다"}},
    {"r_personal",     {"个人账户", "Personal account", "Privates Konto", "Account personale",
                        "個人アカウント", "개인 계정"}},
    {"r_local_usage",  {"本地会话用量", "Local session usage", "Lokale Sitzungsnutzung",
                        "Uso sessioni locali", "ローカルセッション使用量", "로컬 세션 사용량"}},
    {"r_total_usage",  {"总用量", "Total usage", "Gesamtnutzung", "Uso totale",
                        "総使用量", "총 사용량"}},
    {"r_consumed",     {"消耗 %s Credits", "Consumed %s Credits", "Verbraucht %s Credits",
                        "Consumati %s Credits", "消費 %s Credits", "소비 %s Credits"}},
    // 会话行/在跑卡上的用量是「已用」，每段带前缀，和右边胶囊的「剩余 / 余额」分得开。
    {"r_used_tokens",  {"已用 %s tokens", "Used %s tokens", "Genutzt %s tokens",
                        "Usati %s tokens", "使用済み %s tokens", "사용 %s tokens"}},
    {"r_used_credits", {"已用 %s Credits", "Used %s Credits", "Genutzt %s Credits",
                        "Usati %s Credits", "使用済み %s Credits", "사용 %s Credits"}},
    {"r_tool_sessions",{"查看此工具的会话", "View this tool’s sessions", "Sitzungen dieses Tools",
                        "Sessioni di questo strumento", "このツールのセッション", "이 도구의 세션"}},
    {"r_activity",     {"用量分布", "Usage activity", "Nutzungsverlauf",
                        "Andamento dell’uso", "使用量の推移", "사용량 추이"}},
    {"r_hourly",       {"按小时", "Hourly", "Stündlich", "Ogni ora", "時間別", "시간별"}},
    {"r_input",        {"输入", "Input", "Eingabe", "Input", "入力", "입력"}},
    {"r_output",       {"输出", "Output", "Ausgabe", "Output", "出力", "출력"}},
    {"r_cache_read",   {"缓存读取", "Cache read", "Cache-Lesen", "Lettura cache",
                        "キャッシュ読取", "캐시 읽기"}},
    {"r_cache_write",  {"缓存写入", "Cache write", "Cache-Schreiben", "Scrittura cache",
                        "キャッシュ書込", "캐시 쓰기"}},
    {"r_by_model",     {"按模型", "By model", "Nach Modell", "Per modello", "モデル別", "모델별"}},
    {"r_models_n",     {"%d 个", "%d", "%d", "%d", "%d 件", "%d개"}},
    {"r_model_note",   {"总用量 = 输入 + 输出 + 缓存读取 + 缓存写入；不同工具接入时须先统一口径。",
                        "Total = input + output + cache read + cache write. Tool-specific counters must be normalized.",
                        "Gesamt = Eingabe + Ausgabe + Cache-Lesen + Cache-Schreiben. Zähler müssen normalisiert sein.",
                        "Totale = input + output + lettura cache + scrittura cache. I contatori vanno normalizzati.",
                        "総使用量 = 入力 + 出力 + キャッシュ読取 + キャッシュ書込。ツール間で口径を揃える必要があります。",
                        "총 사용량 = 입력 + 출력 + 캐시 읽기 + 캐시 쓰기. 도구별 기준을 통일해야 합니다."}},
    {"r_no_account",   {"没有账户用量数据", "No account usage data", "Keine Kontonutzungsdaten",
                        "Nessun dato d’uso dell’account", "アカウント使用量データなし",
                        "계정 사용량 데이터 없음"}},
    {"r_no_account_hint",{"当前快照未包含这些字段。", "These fields are not included in the current snapshot.",
                        "Diese Felder sind im aktuellen Stand nicht enthalten.",
                        "Questi campi non sono nello snapshot attuale.",
                        "現在のスナップショットにこれらの項目はありません。",
                        "현재 스냅샷에 이 항목이 없습니다."}},
    {"r_original",     {"原始请求", "Original request", "Ursprüngliche Anfrage",
                        "Richiesta originale", "元のリクエスト", "원래 요청"}},
    {"r_record",       {"会话记录", "Session record", "Sitzungsprotokoll", "Registro sessione",
                        "セッション記録", "세션 기록"}},
    {"r_options",      {"待回答选项", "Response options", "Antwortoptionen",
                        "Opzioni di risposta", "回答候補", "응답 옵션"}},
    {"r_boundary",     {"请在原工具中处理请求；这里不执行授权或提交答案。",
                        "Handle the request in its original tool. This panel does not grant permissions or submit answers.",
                        "Bearbeite die Anfrage im Original-Tool. Dieses Panel erteilt keine Rechte und sendet keine Antworten.",
                        "Gestisci la richiesta nello strumento originale. Questo pannello non concede permessi né invia risposte.",
                        "元のツールで処理してください。ここでは許可や回答の送信は行いません。",
                        "원래 도구에서 처리하세요. 이 패널은 권한을 부여하거나 답변을 제출하지 않습니다."}},
    {"r_truncated",    {"来源记录本身已截断，无法在此恢复完整内容。",
                        "The source record is truncated; the full text is not available.",
                        "Der Quelleneintrag ist gekürzt; der vollständige Text ist nicht verfügbar.",
                        "Il record di origine è troncato; il testo completo non è disponibile.",
                        "記録自体が切り詰められており、全文は復元できません。",
                        "원본 기록이 잘려 있어 전체 내용을 복원할 수 없습니다."}},
    {"r_copy_request", {"复制请求原文", "Copy original request", "Anfrage kopieren",
                        "Copia richiesta", "リクエストをコピー", "요청 복사"}},
    {"r_open_session", {"前往会话", "Open session", "Sitzung öffnen", "Apri sessione",
                        "セッションを開く", "세션 열기"}},
    {"r_open_zcode",   {"打开 ZCode", "Open ZCode", "ZCode öffnen", "Apri ZCode",
                        "ZCode を開く", "ZCode 열기"}},
    {"r_completed_at", {"这条会话于 %s 完成，共 %d 轮。", "Completed at %s, after %d turns.",
                        "Abgeschlossen um %s nach %d Runden.", "Completata alle %s dopo %d turni.",
                        "%s に完了、全 %d ターン。", "%s에 완료, 총 %d턴."}},
    {"r_running_none", {"会话正在运行；没有待处理的请求。",
                        "The session is running, with no pending request.",
                        "Die Sitzung läuft; keine offene Anfrage.", "La sessione è in esecuzione; nessuna richiesta in sospeso.",
                        "セッションは実行中で、待機中のリクエストはありません。",
                        "세션이 실행 중이며 대기 중인 요청이 없습니다."}},
    {"r_completed_today",{"今日完成", "Completed today", "Heute abgeschlossen", "Completate oggi",
                        "本日完了", "오늘 완료"}},
    {"r_no_completed", {"没有完成记录", "No completed sessions", "Keine abgeschlossenen Sitzungen",
                        "Nessuna sessione completata", "完了記録なし", "완료 기록 없음"}},
    {"r_no_completed_hint",{"完成的会话会显示在这里。", "Completed sessions will appear here.",
                        "Abgeschlossene Sitzungen erscheinen hier.", "Le sessioni completate appariranno qui.",
                        "完了したセッションがここに表示されます。", "완료된 세션이 여기에 표시됩니다."}},
    {"r_running",      {"运行中", "Running", "Läuft", "In esecuzione", "実行中", "실행 중"}},
    {"r_details",      {"明细", "Details", "Details", "Dettagli", "詳細", "상세"}},
    {"r_back_sessions",{"会话总览", "Sessions", "Sitzungen", "Sessioni", "セッション概要", "세션 개요"}},
    {"r_back_usage",   {"用量与额度", "Usage & limits", "Nutzung & Limits", "Uso e limiti",
                        "使用量と上限", "사용량 및 한도"}},
    {"r_back_account", {"工具用量", "Tool usage", "Tool-Nutzung", "Uso strumenti",
                        "ツール使用量", "도구 사용량"}},
    {"r_back_detail",  {"会话详情", "Session details", "Sitzungsdetails", "Dettagli sessione",
                        "セッション詳細", "세션 상세"}},
    {"r_mode_live",    {"实时", "Live", "Live", "Live", "ライブ", "실시간"}},
    {"r_updated",      {"%s 更新", "updated %s", "%s aktualisiert", "aggiornato %s",
                        "%s 更新", "%s 업데이트"}},
    {"r_next_expiry",  {"最近 %s 后到期", "Next expiry in %s", "Nächster Ablauf in %s",
                        "Prossima scadenza tra %s", "次の期限まで %s", "%s 후 만료"}},
    {"r_last_refresh", {"上次读数 %s", "Last reading %s", "Letzter Stand %s",
                        "Ultima lettura %s", "前回の読み値 %s", "마지막 판독 %s"}},
    {"r_local_data",   {"本机数据", "Local data", "Lokale Daten", "Dati locali",
                        "ローカルデータ", "로컬 데이터"}},
    {"r_sample_data",  {"样例数据", "Sample data", "Beispieldaten", "Dati di esempio",
                        "サンプルデータ", "샘플 데이터"}},
    {"r_fail_short",   {"失败", "Failed", "Fehler", "Errore", "失敗", "실패"}},
    {"r_ask_short",    {"回答", "Question", "Frage", "Domanda", "質問", "질문"}},
    {"r_perm_short",   {"授权", "Permission", "Freigabe", "Permesso", "許可", "권한"}},
    {"r_queue_short",  {"排队", "Queued", "Wartend", "In coda", "待機", "대기"}},
    {"r_back_history", {"完成记录", "History", "Verlauf", "Cronologia",
                        "完了記録", "완료 기록"}},
    {"r_local_log",    {"本机记录", "Local logs", "Lokale Logs", "Log locali",
                        "ローカル記録", "로컬 기록"}},
    {"r_not_billing",  {"不代表订阅实付", "Not subscription charges",
                        "Keine Abo-Abrechnung", "Non è l’addebito dell’abbonamento",
                        "サブスクの実費ではありません", "구독 실결제가 아닙니다"}},
    {"r_no_trunc",     {"来源记录未标截断", "Source record not marked truncated",
                        "Quelle nicht als gekürzt markiert", "Fonte non indicata come troncata",
                        "記録に切り詰めの印なし", "원본에 잘림 표시 없음"}},
    {"r_children",     {"%d 条子对话", "%d sub-agents", "%d Unteragenten", "%d sotto-agenti",
                        "%d 件のサブ会話", "%d개 하위 대화"}},
    // N1 循环证据 chip：日志尾部 ≥3 条相同 tool_use 原文（事实，非推断）。六语都一行以内。
    {"r_loop",         {"循环 ×%d", "loop ×%d", "Schleife ×%d", "ciclo ×%d",
                        "ループ ×%d", "반복 ×%d"}},
    // v3 第一批 · 详情屏与哨兵。逐条只摆证据不下判断，与稿子同一口径。
    {"r_loop_evd",     {"循环证据", "Loop evidence", "Schleifen-Belege", "Evidenza ciclo",
                        "ループ証拠", "반복 증거"}},
    {"r_loop_same",    {"同一命令连续 %d 次", "same command %d times in a row",
                        "derselbe Befehl %d× hintereinander", "stesso comando %d volte di fila",
                        "同一コマンドが連続 %d 回", "같은 명령 %d회 연속"}},
    {"r_ops",          {"操作记录（今日）", "Actions (today)", "Aktionen (heute)",
                        "Azioni (oggi)", "操作記録（今日）", "작업 기록 (오늘)"}},
    {"r_ops_files",    {"改过的文件 · %d", "files touched · %d", "Dateien · %d",
                        "file modificati · %d", "編集ファイル · %d", "수정한 파일 · %d"}},
    {"r_ops_cmds",     {"命令 · %d 条，最近一条", "commands · %d, latest", "Befehle · %d, letzte",
                        "comandi · %d, ultimo", "コマンド · %d 件・直近", "명령 · %d건, 최근"}},
    {"r_relay",        {"任务接力", "Task relay", "Aufgabenübergabe", "Passaggio di consegne",
                        "タスク引継ぎ", "작업 인계"}},
    {"r_relay_hint",   {"换个工具不断任务：简报只摘本机日志原文，粘贴进目标工具即可。",
                        "Switch tools without losing the task: the brief only quotes local logs.",
                        "Werkzeug wechseln ohne Aufgabenverlust: nur Zitate aus lokalen Logs.",
                        "Cambia strumento senza perdere il compito: solo citazioni dai log locali.",
                        "ツールを変えてもタスクは続く：簡報はローカルログ原文のみ。",
                        "도구를 바꿔도 작업은 이어진다: 요약은 로컬 로그 원문뿐."}},
    {"r_relay_copy",   {"复制接力简报", "Copy relay brief", "Übergabe kopieren",
                        "Copia brief", "引継ぎメモをコピー", "인계 요약 복사"}},
    {"r_export",       {"导出摘要 .md", "Export summary .md", "Zusammenfassung als .md",
                        "Esporta .md", "概要を .md 書き出し", "요약 .md 내보내기"}},
    {"r_procdie",      {"进程已死", "process gone", "Prozess weg", "processo assente",
                        "プロセス終了", "프로세스 없음"}},
    // v3 第二批 · 用量屏：时间维度 / 趋势（估算）/ 用尽注记 / 命中率。全部只摆可复核的读数。
    {"r_useg_yest",    {"昨天", "Yesterday", "Gestern", "Ieri", "昨日", "어제"}},
    {"r_useg_week",    {"本周", "This week", "Diese Woche", "Questa settimana", "今週", "이번 주"}},
    {"r_useg_month",   {"本月", "This month", "Diesen Monat", "Questo mese", "今月", "이번 달"}},
    {"land_term",      {"已在终端打开这条会话", "Opened in a new terminal tab",
                        "Im Terminal geöffnet", "Aperto nel terminale",
                        "ターミナルで開いた", "터미널에서 열었음"}},
    {"land_term_sub",  {"窗口已带到前台 — 会话就在这个窗口里",
                        "The window is in front — the session lives in it",
                        "Das Fenster ist vorn — die Sitzung lebt darin",
                        "La finestra è davanti — la sessione vive lì",
                        "ウィンドウは前面 — セッションはその中",
                        "창이 앞에 — 세션은 그 안에"}},
    {"land_termlive",  {"终端正在跑这条会话，已切到前台",
                        "That session is running in a terminal — brought to front",
                        "Diese Sitzung läuft in einem Terminal — nach vorn geholt",
                        "Sessione in un terminale — portata in primo piano",
                        "ターミナルで実行中 — 前面に切り替えた",
                        "터미널에서 실행 중 — 앞으로 가져옴"}},
    {"land_termlive_sub", {"没有新开窗口 — 它本来就在那儿",
                        "No new window — it was already there",
                        "Kein neues Fenster — war schon da",
                        "Nessuna nuova finestra — era già lì",
                        "新しい窓は開かない — もともとそこに",
                        "새 창 없음 — 원래 거기 있었음"}},
    {"r_scan_at",      {"扫描 %s", "Scanned %s", "Scan %s", "Scansione %s",
                        "スキャン %s", "스캔 %s"}},
    {"r_useg_lastweek",{"上周", "Last week", "Letzte Woche", "Settimana scorsa",
                        "先週", "지난주"}},
    {"r_useg_year",    {"本年", "This year", "Dieses Jahr", "Quest'anno",
                        "今年", "올해"}},
    {"r_useg_last7",   {"近 7 天", "Last 7 days", "Letzte 7 Tage", "Ultimi 7 giorni",
                        "直近7日", "최근 7일"}},
    {"r_useg_peak",    {"峰值 %s", "peak %s", "Spitze %s", "picco %s", "最大 %s", "최고 %s"}},
    // 分 agent 消耗区：量纲各归各（tokens/Credits 不同行），时段切换跟着换。
    {"r_seg_noperagent", {"按工具的分段记录从 11-12 起积累，此前只有全局合计",
                          "per-tool segment history starts 11-12; earlier days are totals only",
                          "Pro-Tool-Segmente erst ab 11-12; vorher nur Summen",
                          "storico per strumento dall'11-12; prima solo totali",
                          "ツール別の区分履歴は 11-12 以降。それ以前は合計のみ",
                          "도구별 구간 기록은 11-12부터. 이전은 합계만"}},
    {"r_trend5",       {"近 1h −%d%% · 估算", "−%d%% in 1h · est.", "−%d%% in 1 Std. · gesch.",
                        "−%d%% in 1h · stima", "直近1h −%d%%・推定", "최근 1h −%d%% · 추정"}},
    {"r_trend_up",     {"近 1h +%d%% · 估算", "+%d%% in 1h · est.", "+%d%% in 1 Std. · gesch.",
                        "+%d%% in 1h · stima", "直近1h +%d%%・推定", "최근 1h +%d%% · 추정"}},
    {"r_exhausted",    {"余额用尽（它自己报的）", "balance exhausted (its own report)",
                        "Guthaben aufgebraucht (eigene Meldung)", "saldo esaurito (suo report)",
                        "残高を使い切り（自己申告）", "잔액 소진(본인 보고)"}},
    {"r_relay_goto",   {"去会话列表接力 ›", "relay from the session list ›",
                        "aus der Sitzungsliste übergeben ›", "passa dalla lista sessioni ›",
                        "セッション一覧から引継ぎ ›", "세션 목록에서 인계 ›"}},
    // N5 等待镜子：量「让它等了多久」，await 闭合到人接话为止；转 resting（人没来）不记。
    {"r_cell_hit",     {"缓存命中", "Cache Hit", "Cache-Treffer", "Cache hit",
                        "キャッシュヒット", "캐시 히트"}},
    {"r_ctx_use",      {"上下文占用", "Context used", "Kontextnutzung", "Uso contesto",
                        "コンテキスト使用", "컨텍스트 사용"}},
    {"r_think",        {"思考/推理", "Thinking", "Denken", "Pensiero", "思考/推論", "추론"}},
    {"r_cell_cr",      {"Credits", "Credits", "Credits", "Credits", "Credits", "Credits"}},
    {"r_cell_dur",     {"回合时长中位", "Median turn time", "Mediane Rundenzeit",
                        "Durata mediana turno", "ターン時間中央値", "턴 시간 중앙값"}},
    {"r_cell_spd",     {"输出速度", "Output speed", "Ausgabetempo", "Velocità output",
                        "出力速度", "출력 속도"}},
    {"r_sub_notlogged",{"日志未写", "not in logs", "nicht in Logs", "non nei log",
                        "ログに未記録", "로그에 없음"}},
    {"r_sub_ctx",      {"日志未写", "not in logs", "nicht in Logs", "non nei log",
                        "ログに未記録", "로그에 없음"}},
    {"r_sub_nodur",    {"无时长字段", "no duration field", "kein Zeitfeld",
                        "nessun campo durata", "時間フィールドなし", "시간 필드 없음"}},
    {"r_sub_noest",    {"不估算", "not estimated", "nicht geschätzt", "non stimato",
                        "推定しない", "추정 안 함"}},
    {"r_mirror_line",  {"等待镜子（本周）：平均让它等 %s · 最长 %s · %d 次",
                        "Waiting mirror (week): avg wait %s · longest %s · %d times",
                        "Wartespiegel (Woche): Ø %s · max %s · %d-mal",
                        "Specchio attesa (sett.): media %s · max %s · %d volte",
                        "待ち時間ミラー（今週）：平均 %s · 最長 %s · %d 件",
                        "대기 거울(이번 주): 평균 %s · 최장 %s · %d회"}},
    {"r_mirror_note",  {"await 起到下一条人类指令 · 本地记录 · 人没来不算闭合",
                        "from await until the next human message · local · abandoned waits don't count",
                        "ab await bis nächste menschliche Nachricht · lokal",
                        "dall'attesa al messaggio umano · locale",
                        "await から次の指示まで・ローカル記録",
                        "await부터 다음 인간 메시지까지 · 로컬 기록"}},
    {"r_hitrate",      {"缓存命中率（今日）", "Cache hit rate (today)", "Cache-Trefferquote (heute)",
                        "Tasso cache (oggi)", "キャッシュ命中率（今日）", "캐시 적중률 (오늘)"}},
    {"r_hitrate_note", {"命中率＝缓存读÷(输入+缓存读)，四档用量是各家日志里的现成字段。",
                        "hit = cache read ÷ (input + cache read), straight from usage fields.",
                        "Quote = Cache-Lesung ÷ (Input + Cache-Lesung), direkt aus den Feldern.",
                        "hit = lettura cache ÷ (input + lettura cache), dai campi d'uso.",
                        "命中率＝キャッシュ読み÷(入力+キャッシュ読み)、ログ既存フィールド。",
                        "적중률=캐시 읽기÷(입력+캐시 읽기), 로그 기존 필드."}},
     // 用量大数字的四档拆分：大数字=四档之和，拆分行让它可对账——缓存读按原值计入
     // 会让总量看着虚高（官方 App 多半只显示输入），拆开摆比换口径诚实。
     {"r_usage_break", {"输入 %s · 输出 %s · 缓存读 %s", "input %s · output %s · cache read %s",
                        "Input %s · Output %s · Cache-Lesung %s",
                        "input %s · output %s · lettura cache %s",
                        "入力 %s · 出力 %s · キャッシュ読み %s",
                        "입력 %s · 출력 %s · 캐시 읽기 %s"}},
    // v5 · 双量纲账 / 分时段柱图 / 额度卡时段行。两本账各计小计，永不合加。
    {"r_ledger_tk",    {"tokens 账", "tokens ledger", "tokens-Konto", "conto tokens",
                        "tokens 勘定", "tokens 장부"}},
    {"r_ledger_cr",    {"Credits 账", "Credits ledger", "Credits-Konto", "conto Credits",
                        "Credits 勘定", "Credits 장부"}},
    {"r_ledger_none_tk", {"本段没有 tokens 记录。", "No tokens recorded in this segment.",
                          "In diesem Abschnitt keine tokens.",
                          "Nessun tokens in questo intervallo.",
                          "この期間に tokens の記録はありません。",
                          "이 구간에 tokens 기록이 없습니다."}},
    {"r_ledger_none_cr", {"本段没有 Credits 记录。", "No Credits recorded in this segment.",
                          "In diesem Abschnitt keine Credits.",
                          "Nessun Credits in questo intervallo.",
                          "この期間に Credits の記録はありません。",
                          "이 구간에 Credits 기록이 없습니다."}},
    {"r_seg_idle",     {"本段无活动：", "Idle this segment: ", "Ohne Aktivität: ",
                        "Inattivi: ", "本セグメント未活動：", "이번 구간 활동 없음: "}},
    {"r_ledger_foot",  {"tokens 账 %d 工具 · Credits 账 %d 工具 · 本地记录统计",
                        "tokens %d tool(s) · Credits %d tool(s) · local records",
                        "tokens %d Tool(s) · Credits %d Tool(s) · lokale Aufzeichnung",
                        "tokens %d strumento/i · Credits %d strumento/i · record locali",
                        "tokens %d ツール · Credits %d ツール · ローカル記録",
                        "tokens %d개 도구 · Credits %d개 도구 · 로컬 기록"}},
    {"r_hit_short",    {"命中 %d%%", "%d%% hit", "Treffer %d%%", "hit %d%%",
                        "命中 %d%%", "적중 %d%%"}},
    {"r_parts_missing", {"本段只有合计，没有四档明细（日聚合扩列从今天起）。",
                         "Totals only — four-part detail starts today.",
                         "Nur Summe — Vierfach-Detail erst ab heute.",
                         "Solo totale — dettaglio a quattro voci da oggi.",
                         "合計のみ。四区分の明細は今日から。",
                         "합계만. 네 항목 상세는 오늘부터."}},
    {"r_parts_note",   {"命中率＝缓存读÷(输入+缓存读) · 四档来自用量明细",
                        "hit = cache read ÷ (input + cache read) · four parts from usage detail",
                        "Quote = Cache-Lesen ÷ (Input + Cache-Lesen) · Vier Teile aus den Nutzungsdetails",
                        "hit = lettura cache ÷ (input + lettura cache) · quattro voci dal dettaglio d'uso",
                        "命中率＝キャッシュ読み÷(入力+キャッシュ読み) · 四区分は利用明細から",
                        "적중률=캐시 읽기÷(입력+캐시 읽기) · 네 항목은 사용 내역에서"}},
    {"r_credit_src",   {"来源：日志逐条 credits · 本段 %d 天有记录 · tokens 另进 tokens 账，两账永不合加。",
                        "Source: per-entry credits in logs · %d days in this segment · tokens go to the tokens ledger; units are never added.",
                        "Quelle: credits je Log-Eintrag · %d Tage in diesem Abschnitt · tokens laufen ins tokens-Konto; Einheiten werden nie addiert.",
                        "Fonte: credits per voce nei log · %d giorni in questo intervallo · i tokens vanno nel conto tokens; mai sommati tra unità.",
                        "出所：ログの credits 逐条 · この期間に %d 日分 · tokens は tokens 勘定へ。単位をまたいで合算しません。",
                        "출처: 로그의 credits 항목 · 이 구간 %d일 기록 · tokens는 tokens 장부로. 단위를 넘어 합산하지 않습니다."}},
    {"r_chart_today_hours", {"今天 · 按小时", "Today · hourly", "Heute · stündlich",
                             "Oggi · per ora", "本日 · 時間別", "오늘 · 시간별"}},
    {"r_chart_yday_hours",  {"昨天 · 按小时", "Yesterday · hourly", "Gestern · stündlich",
                             "Ieri · per ora", "昨日 · 時間別", "어제 · 시간별"}},
    {"r_chart_week_days",   {"本周 · 按日（周一起，已过 %d 天）",
                             "This week · daily (from Mon, %d days elapsed)",
                             "Diese Woche · täglich (ab Mo, %d Tage)",
                             "Questa settimana · per giorno (da lun, %d giorni)",
                             "今週 · 日別（月曜から %d 日経過）",
                             "이번 주 · 일별 (월요일부터 %d일 경과)"}},
    {"r_chart_month_days",  {"本月 · 按日", "This month · daily", "Dieser Monat · täglich",
                             "Questo mese · per giorno", "今月 · 日別", "이번 달 · 일별"}},
    {"r_chart_peak_hour",   {"峰值 %02d 时 · %s", "peak %02d:00 · %s", "Spitze %02d Uhr · %s",
                             "picco %02d · %s", "最大 %02d 時 · %s", "최고 %02d시 · %s"}},
    {"r_chart_peak_day",    {"峰值 %s · %s", "peak %s · %s", "Spitze %s · %s",
                             "picco %s · %s", "最大 %s · %s", "최고 %s · %s"}},
    {"r_chart_coverage",    {"有记录 %d / %d 天 · 圆点表示 0，空白表示无记录",
                             "%d / %d days recorded · dot: zero; blank: no record",
                             "%d / %d Tage erfasst · Punkt: null; leer: keine Daten",
                             "%d / %d giorni registrati · punto: zero; vuoto: nessun dato",
                             "%d / %d 日分の記録 · 点は 0、空白は記録なし",
                             "%d / %d일 기록 · 점: 0, 공백: 기록 없음"}},
    {"r_chart_nohours",     {"此时段没有小时明细。",
                             "No hourly breakdown for this period.",
                             "Keine Stundendaten für diesen Zeitraum.",
                             "Nessun dettaglio orario per questo periodo.",
                             "この期間の時間別内訳はありません。",
                             "이 기간의 시간별 내역이 없습니다."}},
    {"r_window_traj",  {"7 日窗口轨迹", "7-day window track", "7-Tage-Fensterverlauf",
                        "traccia finestra 7 giorni", "7 日ウィンドウ軌跡", "7일 창 궤적"}},
    {"r_roll_period",  {"滚动窗读数 · 非时段累计 · %s已耗 %s · 日聚合",
                        "rolling-window reading · not period total · %s used %s · daily rollup",
                        "Rollierendes Fenster · keine Periodensumme · %s verbraucht %s · Tages-Rollup",
                        "lettura a finestra · non cumulo del periodo · %s usati %s · rollup giornaliero",
                        "ローリング窓の読み · 期間累計ではありません · %s 消費 %s · 日次集計",
                        "롤링 창 판독 · 기간 누적 아님 · %s 사용 %s · 일별 집계"}},
    {"r_bal_period_cr", {"%s已耗 %s Credits · 日聚合 credits 列",
                         "%s used %s Credits · daily credits column",
                         "%s verbraucht %s Credits · Tages-credits-Spalte",
                         "%s usati %s Credits · colonna credits giornaliera",
                         "%s 消費 %s Credits · 日次 credits 列",
                         "%s 사용 %s Credits · 일별 credits 열"}},
    {"r_bal_period_tk", {"%s已耗 %s tokens · 日聚合 tokens 列",
                         "%s used %s tokens · daily tokens column",
                         "%s verbraucht %s tokens · Tages-tokens-Spalte",
                         "%s usati %s tokens · colonna tokens giornaliera",
                         "%s 消費 %s tokens · 日次 tokens 列",
                         "%s 사용 %s tokens · 일별 tokens 열"}},
    {"r_seg_note",     {"%s；列表与柱图跟时段、跟量纲一起换。",
                        "%s; lists and chart follow the segment and unit.",
                        "%s; Listen und Diagramm folgen Zeitraum und Einheit.",
                        "%s; liste e grafico seguono periodo e unità.",
                        "%s。一覧とグラフは期間・単位に追従。",
                        "%s. 목록과 차트는 구간·단위를 따릅니다."}},
    {"set_quit",       {"退出", "Quit", "Beenden", "Esci", "終了", "종료"}},
    {"set_quit_sub",   {"退出 Agent Ping · 停止本机提醒",
                        "Quit Agent Ping · stops local alerts",
                        "Agent Ping beenden · keine Hinweise mehr",
                        "Esci da Agent Ping · nessun avviso locale",
                        "Agent Ping を終了 · 本機の通知を停止",
                        "Agent Ping 종료 · 로컬 알림 중지"}},
    // 右缘手柄的预览卡：表头右端那句排序口径复用 r_longest_first（同一句话不存两份），
    // 这里只补脚注的新鲜度与入口、行悬停时顶掉年龄的动作。
    // 卡宽只有 300，六语都压到一行以内（德语最长，实测 21 字符仍塞得下）。
    // edge_ghost 只有一个 ‹：它必须进表，AddChromeText 才会把这一码点烘进图集。
    {"edge_ghost",     {"‹", "‹", "‹", "‹", "‹", "‹"}},
    {"edge_updated",   {"更新于 %s", "Updated %s", "Stand %s", "Aggiornato %s",
                        "更新 %s", "업데이트 %s"}},
    {"edge_all",       {"查看全部 %d 条 ›", "View all %d ›", "Alle %d ansehen ›", "Vedi tutti %d ›",
                        "すべて %d 件 ›", "전체 %d개 ›"}},
    {"edge_open",      {"打开 ›", "Open ›", "Öffnen ›", "Apri ›", "開く ›", "열기 ›"}},
    // F 窄柱（2026-11-07 拍板）：预览卡按「待处理／待查看」分两类，钢蓝那类的排序口径
    // 与页脚入口各有一句自己的话；「在跑」一字同时给卡上的跑条与柱上那枚薄荷剪影用。
    {"edge_newest",    {"最新完成优先", "Newest first", "Neueste zuerst", "Più recenti prima",
                        "新しい完了順", "최신 완료 우선"}},
    {"edge_run",       {"在跑", "Running", "Läuft", "In corso", "実行中", "실행 중"}},
};
static const char* T(const char* key, int loc) {
    for (const auto& s : kStr) if (!strcmp(s.k, key)) return s.t[loc];
    return "??";
}

// 「多久以前」翻成该语言的说法。窗口只回话到「天」，更久的面板不展示。
static std::string Ago(double age_sec, int loc) {
    if (age_sec < 60) return T("just_now", loc);
    char buf[64];
    if (age_sec < 3600) { snprintf(buf, sizeof buf, T("min_ago", loc), (int)(age_sec / 60)); return buf; }
    if (age_sec < 86400) { snprintf(buf, sizeof buf, T("hour_ago", loc), (int)(age_sec / 3600)); return buf; }
    snprintf(buf, sizeof buf, T("day_ago", loc), (int)(age_sec / 86400));
    return buf;
}

/// 同一段时间，只念时长，句子里的「等」「最久」「…前」由调用方自己写。
/// 与 Ago 分开是有原因的：Ago 的六语都自带「前 / ago」，接在「等」后面会念成「等 5 分钟前」。
/// 单位用 r20 的紧凑写法（49m / 15h / 1h 07m）：`.wt`/`.rt`/`.l3` 都是等宽 9.5–10.5，
/// 「4 小时 12 分钟」那种长句会把整行挤爆；六语共用同一套 ASCII 单位，不必各翻一遍。
static std::string Dur(double age_sec, int loc) {
    (void)loc;
    char buf[32];
    if (age_sec < 0) age_sec = 0;
    if (age_sec < 60) { snprintf(buf, sizeof buf, "%ds", (int)age_sec); return buf; }
    if (age_sec < 3600) { snprintf(buf, sizeof buf, "%dm", (int)(age_sec / 60)); return buf; }
    if (age_sec < 86400) {
        const int h = (int)(age_sec / 3600), m = (int)((age_sec - h * 3600) / 60);
        if (m > 0) snprintf(buf, sizeof buf, "%dh %02dm", h, m);
        else snprintf(buf, sizeof buf, "%dh", h);
        return buf;
    }
    snprintf(buf, sizeof buf, "%dd", (int)(age_sec / 86400));
    return buf;
}

// ─────────────────────────────────────────────────────────────────────────────
// 字体：按 cmap 覆盖率分档 + 逐 run 回退。ImGui 没有这个能力，得自己搭。
// ─────────────────────────────────────────────────────────────────────────────
static std::vector<unsigned int> DecodeUTF8(const char* s) {
    std::vector<unsigned int> out;
    while (*s) {
        unsigned char c = (unsigned char)*s++;
        unsigned int cp = c; int extra = 0;
        if (c >= 0xF0) { cp &= 0x07; extra = 3; }
        else if (c >= 0xE0) { cp &= 0x0F; extra = 2; }
        else if (c >= 0xC0) { cp &= 0x1F; extra = 1; }
        for (int i = 0; i < extra && *s; i++) cp = (cp << 6) | ((unsigned char)*s++ & 0x3F);
        out.push_back(cp);
    }
    return out;
}

enum Face { LATIN, SC, JP, KR, MONO_SB, MONO_R, FACE_N };
// 稿子的 --font-mono 首选就是 JetBrains Mono（OFL-1.1，已连许可证一起进包），
// 所以等宽档不是近似，是照抄；粗体留给 num-xl 的 font-weight:600。
static const char* kFace[FACE_N] = {"NotoSans.ttf", "NotoSansSC.ttf", "NotoSansJP.ttf", "NotoSansKR.ttf",
                                    "JetBrainsMono-SemiBold.ttf", "JetBrainsMono-Regular.ttf"};

// 一档 = 稿子里一处真实字号声明（px，与 340pt 面板宽同一尺度），外加它的 family/weight。
// 「等宽/粗细」不能由字号推：同一档尺寸在稿子里既可能写 class="mono" 也可能跟正文走
// （9.5pt：状态胶囊名是 sans，「多久以前」是 mono；10.5pt：失败原文是 mono，「稍后」按钮不是）。
// 于是同尺寸拆成两档，谁 mono 直接照 SessionRow.trim.mjs / render.mjs 的 className 抄。
// JetBrains Mono 的 cmap 只有拉丁，mono 档里的中文照样按 run 回退到 SC —— 它只决定拉丁那半截。
enum Tier { T_NUM, T_TITLE, T_CHIP, T_TURNS, T_FAIL, T_BTN, T_GLYPH, T_GLYPH_SM, T_SM, T_PILL,
            T_TIME, T_MICRO,
            // 设置屏（r14/settings.html）另有的四处字号声明，逐条对着稿子的 class 抄：
            // T_MLBL 节头/chips/数据源格/脚注的 mono 10；T_SEG 分段控件的 mono 11；
            // T_LABEL 开关行文案的 sans 11.5；T_TOOL 工具名的 sans 12；
            // T_GLYPH9 20pt 头像里的首字母 9（稿子 font-size:9px;font-weight:600 ——
            // NotoSans 系只有常规字重，这一档按常规画，与 T_GLYPH 同一笔已知差异）。
            T_MLBL, T_SEG, T_LABEL, T_TOOL, T_GLYPH9,
            // 详情屏的提问原文（r20 `.qbig` 15px）：正文档最大的一号，单独一档，
            // 这样它跟着 340pt 的尺度走，而不是借用 26pt 的数字档。
            T_HERO,
            // r20 新增四档：13.5＝总览里的一条提问（.qt）；17＝历史导轨那个大数（.rh .n）；
            // 10＝节头文字与关于卡（.slabel .tx / .about）；8.5＝历史刻度的时标（.track .lb）。
            T_QT, T_NUM17, T_10S, T_TICK,
            // T_H3＝空态那句标题（r20 `.empty h3` 14px/1.4，font-weight:600）。
            // 与 T_HERO(15) 差 1pt，两处都是稿子里写死的声明，不能共用一档。
            T_H3,
            // r20 的正文里 10.5/9.5 各有两个 family：10.5 既有 mono（已由 T_FAIL 承担）
            // 也有 sans（.live .st / .opt .ds / .hint），9.5 既有 mono（T_PILL）也有
            // sans（.codebox .cp）。同尺寸不同 family 必须拆档，否则 opt 说明会被画成等宽。
            T_S105, T_S95,
            // 同尺寸再按字重拆：`.dhead .tt`/`.src .a` 是 600 12，而 `.prow .pj`/`.gobtn`
            // 是 500 12；`.opt .lb` 是 500 12.5，`.head .word`/`.live .proj` 是 600 12.5。
            // 10 这一档同样是三种：节头 600 sans、导轨单位 400 sans、`.opt .k` 500 mono。
            // T_S115＝接线屏 hero 那句 11.5/1.6 sans 400（同尺寸的 T_LABEL 是 500 行文案）。
            T_S12B, T_S125, T_M10B, T_S10, T_S115,
            // .codebox .cb-h .f 是 mono 500 9.5（与同尺寸的 T_TIME 400 不同档）。
            T_FHEAD,
            // r31 的八处新声明：8.5/9/10/11 已有的档不够用，因为 R31 在同一尺寸上用了
            // 更多字重（500/600/650）。逐条对着 app.css 的真实 font-size/weight 抄：
            //   T_S9   9/400（行用量、脚注）
            //   T_S11B 11/600（节头、详情标签）
            //   T_S12  12/400（标签页、正文）
            //   T_S13B 13/600（行标题、工具名）
            //   T_S14  14/400（提问原文全文）
            //   T_S14B 14/650（产品名、详情提问）
            //   T_S17  17/500（详情身份名、会话累计大数）
            //   T_S20  20/600（账户页标题）
            //   T_S22  22/600（详情页项目标题）
            //   T_N23  23/500（账户 peek 的大数）
            //   T_N28  28/500（额度数字）
            //   T_N35  35/550（今日总用量）
            //   T_N39  39/500（账户总用量）
            T_S9, T_S11B, T_S12, T_S13B, T_S14, T_S14B, T_S17, T_S20, T_S22,
            T_N23, T_N28, T_N35, T_N39,
            // r31 第二轮补齐四处同尺寸异字重：T_S10B 10/650（run-labels、tabs 计数）、
            // T_S11 11/500（状态行）、T_S15B 15/620（run-project）、T_S23B 23/600（历史页标题）。
            // r31 第三轮（2026-10-28 geom_1440.json 实测缺口，check_tiers.py 判 MISSING 的五条）：
            //   T_S8   8/400（.daytimes 起止时刻、账户小时图刻度）
            //   T_S9B  9/600（来源导轨「全部」那颗的文字与图标标签）
            //   T_S16B 16/600（空态标题 .empty h2；app.css 覆盖 base 的 17px，脚本看不到）
            //   T_S17B 17/600（详情屏工具名 .detail-identity .agent-name，与 T_S17=17/500 不同档）
            //   T_N20  20/500（账户页拆解大数 .breakdown strong，与 T_S20=20/600 字重不同）
            T_S10B, T_S11, T_S15B, T_S23B, T_S8, T_S9B, T_S16B, T_S17B, T_N20,
            // T_N40 40/600：权益卡的面值。2026-10-30 用户「权益数字要醒目一点，不然都看不出来」，
            // 原 T_N28 与卡上品牌名只差 2.3 倍、又同色同墨，一整块读起来就是一行正文。
            T_N40,
            // F 窄柱的三处新声明（edge2.html dir=f）：徽标数字 8.5/700、预览卡行题 13/500、
            // 跑条 chip 11.5/600。700 与 600 共用同一张轮廓加粗的脸（只有这一档烘焙）。
            T_TICKB, T_S13M, T_S115B, TIER_N };
static const float kTierPx[TIER_N]   = {26.0f, 12.5f, 11.0f, 11.0f, 10.5f, 10.5f, 10.0f, 6.0f,
                                        10.0f, 9.5f, 9.5f, 9.0f,
                                        10.0f, 11.0f, 11.5f, 12.0f, 9.0f, 15.0f,
                                        13.5f, 17.0f, 10.0f, 8.5f, 14.0f, 10.5f, 9.5f,
                                        12.0f, 12.5f, 10.0f, 10.0f, 11.5f, 9.5f,
                                        9.0f, 11.0f, 12.0f, 13.0f, 14.0f, 14.0f, 17.0f,
                                        20.0f, 22.0f, 23.0f, 28.0f, 35.0f, 39.0f,
                                        10.0f, 11.0f, 15.0f, 23.0f,
                                        8.0f, 9.0f, 16.0f, 17.0f, 20.0f, 40.0f,
                                        8.5f, 13.0f, 11.5f};
static const bool  kTierMono[TIER_N] = {true,  false, false, true,  true,  false, false, false,
                                        true,  false, true,  true,
                                        true,  true,  false, false, false, false,
                                        false, true,  false, true,  false, false, false,
                                        false, false, true,  false, false, true,
                                        false, false, false, false, false, false, false,
                                        false, false, false, false, false, false,
                                        false, false, false, false,
                                        false, false, false, false, false, false,
                                        false, false, false};
static const bool  kTierBold[TIER_N] = {true,  false, false, true,  false, false, false, false,
                                        false, false, false, false,
                                        false, false, false, false, false, false,
                                        false, true,  false, false, false, false, false,
                                        false, false, false, false, false, false,
                                        false, false, false, false, false, false, false,
                                        false, false, false, false, false, false,
                                        false, false, false, false,
                                        false, false, false, false, false, false,
                                        false, false, false};
// 0＝400 / 1＝500 / 2＝600，使用 Noto 可变字体的命名实例。
static const unsigned char kTierW[TIER_N] = {0, 2, 0, 0, 0, 1, 1, 1,
                                             0, 1, 0, 0,
                                             1, 0, 1, 1, 1, 2,
                                             1, 0, 2, 0, 2, 0, 1,
                                             2, 1, 1, 0, 0, 1,
                                             0, 2, 0, 2, 0, 2, 1, 2, 2, 1, 1, 1, 1,
                                             2, 1, 2, 2,
                                             0, 2, 2, 2, 1, 2,
                                             2, 1, 2};
static bool MonoTier(int t) { return kTierMono[t]; }
static int  MonoFace(int t) { return kTierBold[t] ? MONO_SB : MONO_R; }
// 这张脸在这一档有没有可能被选中：mono 档只可能用到「它那一号等宽脸 + 四张正文脸」
// （等宽档里的中文按 run 退到正文脸），sans 档则永远碰不到等宽脸。
// 12×6 全烘是 72 张 ImFont，其中 18 张一次都不会被读，所以按这条筛掉（实际烘了多少张
// 由下面的 [字形] 行报出来，别照注释推算）。
static bool FaceUsed(int t, int f) {
    if (f == MONO_SB || f == MONO_R) return MonoTier(t) && MonoFace(t) == f;
    return true;
}
static ImFont* g_font[TIER_N][FACE_N] = {};
static ImFont* g_fontB[TIER_N][FACE_N] = {};
static ImFont* FaceFont(int tier, int face) {
    ImFont* b = g_fontB[tier][face];
    return b ? b : g_font[tier][face];
}
static std::set<unsigned int> g_cover[FACE_N];   // 该字体 cmap 实际有的码点
// ImGui/stb 的 size_pixels 不是 CSS 的 font-size：它按「行高」解释，
// 即 (hhea.ascender - hhea.descender) / unitsPerEm 个 em。不换算的话同一份稿子
// 里的 26px 会被画成 26/1.29=20px，整屏文字小一圈（实测 0.74 倍）。
static float g_line[FACE_N] = {1};
// 同档字混排时 CSS 只有一条基线（行框由 font-family 里第一个可用字体决定）。
// 各脸的 ascender/upem 不一样（拉丁 1.069、中文 1.069、等宽 1.011…），
// 所以逐 run 画之前要把 y 按各自基线挪一次，否则中英夹排会上下错开。
static float g_asc[FACE_N] = {1};

static void LoadCoverage(FT_Library ft, const char* dir) {
    char path[1024];
    for (int f = 0; f < FACE_N; f++) {
        snprintf(path, sizeof path, "%s/%s", dir, kFace[f]);
        FT_Face face = nullptr;
        if (FT_New_Face(ft, path, f <= KR ? (4L << 16) : 0, &face)) { fprintf(stderr, "打不开 %s\n", path); continue; }
        for (unsigned long cp = 0x20; cp < 0x2FFFF; cp++)
            if (FT_Get_Char_Index(face, (FT_ULong)cp)) g_cover[f].insert((unsigned int)cp);
        // 只给宽度：FreeType 会把 y_scale 取成 x_scale，于是 ascender/descender
        // 直接是「每 em 多少」，量出来的就是 stb 用的那个 (asc-desc)/upem。
        // 给高度的话它会把 (asc-desc) 强行归一到那个高度，量出来恒等于 1。
        FT_Set_Char_Size(face, 1000 * 64, 0, 72, 72);
        g_line[f] = (float)((face->size->metrics.ascender - face->size->metrics.descender)
                            / (double)(1000 * 64));
        g_asc[f] = (float)(face->size->metrics.ascender / (double)(1000 * 64));
        FT_Done_Face(face);
    }
}

// 这一档字号、这一张脸，真正要烘/要传的 size_pixels
static float Bake(int tier, int face) { return kTierPx[tier] * g_line[face]; }
// 该脸的基线到 ImGui 行框顶的距离（AddText 的 y 就是行框顶）
static float AscentPx(int tier, int face) { return kTierPx[tier] * g_asc[face]; }
// 决定行框的那张脸 = 该档 CSS font-family 的第一位：
// .num-xl/.micro-label/.mono 都写死 var(--font-mono)，其余走 var(--font-sans)。
static int RefFace(int tier, int loc) {
    if (MonoTier(tier)) return MonoFace(tier);
    return (loc == 4) ? JP : (loc == 5) ? KR : (loc == 0) ? SC : LATIN;
}
// 把一行字居中进高 boxH 的行框：CSS 的半 leading 与 ImGui 行框顶正好抵消，
// 化简后只剩 (行框高 - 基准脸的像素行高)/2 —— 用 kTierPx 会整体偏下约 0.2em。
static float TextTop(float box_top, float boxH, int tier, int loc) {
    return box_top + (boxH - Bake(tier, RefFace(tier, loc))) * 0.5f;
}
static float TextMid(float cy, int tier, int loc) {
    return cy - Bake(tier, RefFace(tier, loc)) * 0.5f;
}

// 这个码点该由哪档字体画：先 locale 主字体，缺就按 SC→KR→拉丁退。
// 等宽面不参与退体链 —— 只有 MonoTier 的档在 SplitRuns 里显式优先它。
static int PickFace(unsigned int cp, int locale) {
    int primary = (locale == 4) ? JP : (locale == 5) ? KR : (locale == 0) ? SC : LATIN;
    int order[4] = {primary, SC, KR, LATIN};
    for (int f : order) if (g_cover[f].count(cp)) return f;
    return primary;
}

// 把一段 UTF-8 文本按"同一档字体"切成 run
struct Run { int face; std::string text; };
static std::vector<Run> SplitRuns(const char* text, int locale, int tier) {
    bool mono = MonoTier(tier);
    int monoFace = MonoFace(tier);   // num-xl / 「N 轮」是 600，其余 mono 档是常规
    std::vector<Run> runs;
    const unsigned char* p = (const unsigned char*)text;
    while (*p) {
        const unsigned char* start = p;
        unsigned char c = *p;
        int len = (c >= 0xF0) ? 4 : (c >= 0xE0) ? 3 : (c >= 0xC0) ? 2 : 1;
        unsigned int cp = DecodeUTF8(std::string((const char*)p, (size_t)len).c_str())[0];
        int face = (mono && g_cover[monoFace].count(cp)) ? monoFace : PickFace(cp, locale);
        while (*p) {
            unsigned char d = *p;
            int l2 = (d >= 0xF0) ? 4 : (d >= 0xE0) ? 3 : (d >= 0xC0) ? 2 : 1;
            unsigned int cp2 = DecodeUTF8(std::string((const char*)p, (size_t)l2).c_str())[0];
            int f2 = (mono && g_cover[monoFace].count(cp2)) ? monoFace : PickFace(cp2, locale);
            if (f2 != face) break;
            p += l2;
        }
        if (!runs.empty() && runs.back().face == face) runs.back().text.append((const char*)start, (size_t)(p - start));
        else runs.push_back({face, std::string((const char*)start, (size_t)(p - start))});
    }
    return runs;
}

// 微标签是大写体（draft 的 .micro-label 带 text-transform:uppercase）；
// 六语里只有拉丁文有大小写，中文/韩文原样返回。
static std::string UpAscii(const std::string& s) {
    std::string out = s;
    for (auto& c : out) if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    return out;
}

// 一行混排的真实宽度（逐 run 量，跨档字体才不会拿错字号去估）。
// track 是「字距」，draft 用 em 表达（微标签 +0.16em、大数字 −0.03em）。
static float TextWidth(const std::string& text, int locale, int tier, float track = 0.0f) {
    float w = 0;
    for (const auto& r : SplitRuns(text.c_str(), locale, tier)) {
        float px = Bake(tier, r.face);
        w += FaceFont(tier, r.face)->CalcTextSizeA(px, 1e9f, 0.0f, r.text.c_str()).x + track;
    }
    if (!text.empty()) w -= track;
    return w > 0 ? w : 0;
}

static float TextHeight(int tier) { return kTierPx[tier] * 1.2f; }

// 绝对定位写一行：混排下 ImGui 的 SameLine 会把 x 记账搞乱（实测字形重叠），
// 而且这一版面板要画卡框/胶囊/条码，本来就得自己管坐标。
static float DrawTextRun(ImDrawList* dl, float x, float y, const std::string& text, int locale,
                         ImU32 col, int tier, float track = 0.0f) {
    float cx = x;
    float ref_asc = AscentPx(tier, RefFace(tier, locale));
    for (const auto& r : SplitRuns(text.c_str(), locale, tier)) {
        ImFont* f = FaceFont(tier, r.face);
        float px = Bake(tier, r.face);
        ImVec2 sz = f->CalcTextSizeA(px, 1e9f, 0.0f, r.text.c_str());
        // 行框顶对齐到整点：字形的横向零头随 advance 走，起笔落在整点上才不会被图集重采样一次。
        const float bx = (float)(int)cx, by = (float)(int)(y + ref_asc - AscentPx(tier, r.face));
        dl->AddText(f, px, ImVec2(bx, by), col, r.text.c_str());
        cx += sz.x + track;
    }
    if (!text.empty()) cx -= track;
    return cx;
}

// 右对齐画一行，返回起笔 x（好让调用方接着在左边摆别的）
static float DrawTextRight(ImDrawList* dl, float x1, float y, const std::string& text, int locale,
                           ImU32 col, int tier, float track = 0.0f) {
    return DrawTextRun(dl, x1 - TextWidth(text, locale, tier, track), y, text, locale, col, tier, track);
}

// ── 配色：逐条抄 r20/interaction.src.html 的 :root token（面板 340×640 的那一版）。
//    旧的 r14 那套 oklch 值全部退休：琥珀/青/红三支换了色相，底与墨也整体提了一档。
//    改颜色请先改稿子，这里只跟。────────────────────────────────────────────────
static const ImU32 kBg       = IM_COL32(13, 16, 21, 255);    // --bg #0D1015
static const ImU32 kSurf     = IM_COL32(18, 22, 28, 255);    // --surf #12161C（live/src/rail/aglist 的底）
static const ImU32 kSurf2    = IM_COL32(22, 27, 34, 255);    // --surf2 #161B22（opt 悬停 / gobtn / sel）
static const ImU32 kRecess   = IM_COL32(10, 13, 17, 255);    // --recess #0A0D11（term / codebox）
static const ImU32 kLine     = IM_COL32(255, 255, 255, 19);  // --line  white 7.5%
static const ImU32 kLine2    = IM_COL32(255, 255, 255, 31);  // --line2 white 12%
static const ImU32 kT1       = IM_COL32(232, 236, 241, 255); // --t1 #E8ECF1
static const ImU32 kT2       = IM_COL32(183, 191, 200, 255); // --t2 #B7BFC8
static const ImU32 kT3       = IM_COL32(138, 147, 157, 255); // --t3 #8A939D
static const ImU32 kT4       = IM_COL32(97, 106, 116, 255);  // --t4 #616A74
static const ImU32 kT5       = IM_COL32(69, 77, 86, 255);    // --t5 #454D56
static const ImU32 kAmber    = IM_COL32(232, 163, 61, 255);  // --amber #E8A33D
static const ImU32 kCyan     = IM_COL32(95, 198, 218, 255);  // --cyan #5FC6DA
static const ImU32 kCyanHi   = IM_COL32(127, 220, 236, 255); // 彗尾最亮那一段（稿子 rgba(127,220,236)）
static const ImU32 kGreen    = IM_COL32(87, 179, 104, 255);  // --green #57B368
static const ImU32 kRed      = IM_COL32(217, 105, 90, 255);  // --red #D9695A
static const ImU32 kInk      = IM_COL32(10, 13, 17, 255);    // 反色字落在浅底上
// 旧名字保留为别名：几十处调用还在用它们，语义与 r20 那支一一对应。
static const ImU32 kFg        = kT1;
static const ImU32 kMutedFg   = kT3;
static const ImU32 kStAwait   = kAmber;
static const ImU32 kStRun     = kCyan;
static const ImU32 kStQueue   = kT3;
static const ImU32 kStFail    = kRed;
static const ImU32 kStDone    = kGreen;
static const ImU32 kHair      = kLine;
static const ImU32 kSurface1  = kSurf;
static const ImU32 kSurface2  = kSurf2;
static const ImU32 kPrimary   = kCyan;
static const ImU32 kPrimaryFg = kInk;
static const ImU32 kStIdle    = kT4;
static const ImU32 kBorder    = kLine2;
static const ImU32 kInput     = kLine2;
// 白墨分档（draft 用 white/xx 表达层级）
static ImU32 W(int a255) { return IM_COL32(255, 255, 255, a255); }
static const ImU32 kTitle      = kT1;
static const ImU32 kMicro      = kT4;
static const ImU32 kProject    = kT3;
static const ImU32 kTime       = kT4;
// 给色带上透明度（状态胶囊边框 40%、底 16%、光晕 60%…）
static ImU32 WithA(ImU32 c, int a255) { return (c & 0x00FFFFFFu) | ((ImU32)a255 << 24); }

// 每个采集器一个色相，卡片的头像环 / 项目点 / 筛选胶囊共用。
// Qoder(200) 与 Claude(46) 是稿子里写死的两个，其余三个是同 L/C 档上挑的相邻色相。
static ImU32 HueFor(const std::string& name) {
    if (name == "Qoder CLI")  return IM_COL32(0, 209, 219, 255);    // oklch(.78 .14 200)
    if (name == "Claude Code") return IM_COL32(226, 139, 98, 255);  // oklch(.72 .12 46)
    if (name == "Codex")      return IM_COL32(104, 156, 232, 255);  // oklch(.74 .13 250)
    if (name == "ZCode")      return IM_COL32(104, 205, 130, 255);  // oklch(.77 .13 152)
    if (name == "WorkBuddy")  return IM_COL32(222, 116, 137, 255);  // oklch(.68 .14 17)
    if (name == "Pi")         return IM_COL32(186, 150, 232, 255);  // 紫：与现有五路错开
    if (name == "QwenWork")   return IM_COL32(120, 180, 240, 255);  // 蓝：千问办公
    if (name == "Gemini")     return IM_COL32(141, 168, 244, 255);
    if (name == "Antigravity") return IM_COL32(132, 207, 179, 255);
    return kMutedFg;
}

// 头像取名的首字母（稿子里 Q / C 就是这么来的），CJK 名取第一个码点。
static std::string InitialOf(const std::string& name) {
    if (name.empty()) return "?";
    unsigned int cp = DecodeUTF8(name.c_str())[0];
    std::string s;
    if (cp < 0x80) s = std::string(1, (char)std::toupper((int)cp));
    else {
        unsigned char c0 = (unsigned char)(0xC0 | (cp >> 6)), c1 = (unsigned char)(0x80 | (cp & 0x3F));
        if (cp > 0x7FF) { s += (char)(0xE0 | (cp >> 12)); s += (char)c0; } else s += (char)c0;
        s += (char)c1;
    }
    return s;
}

// 截到 n 个码点（按字节截会把 UTF-8 中间砍断，实测会画出半个字）
static std::string TakeCP(const std::string& s, int n) {
    const unsigned char* p = (const unsigned char*)s.c_str();
    size_t off = 0; int i = 0;
    while (p[off] && i < n) {
        unsigned char c = p[off];
        size_t l = (c >= 0xF0) ? 4 : (c >= 0xE0) ? 3 : (c >= 0xC0) ? 2 : 1;
        if (off + l > s.size()) break;
        off += l; i++;
    }
    return s.substr(0, off);
}
static int CPCount(const std::string& s) { return (int)DecodeUTF8(s.c_str()).size(); }

// 会话标题来自磁盘，长度不设防。超出可用宽度就按码点二分截断 + 省略号。
static std::string ClipToWidth(const std::string& s, float maxw, int locale, int tier,
                               float track = 0.0f) {
    if (TextWidth(s, locale, tier, track) <= maxw) return s;
    const char* ell = g_cover[LATIN].count(0x2026) ? "\xE2\x80\xA6" : "...";
    int total = CPCount(s);
    int lo = 0, hi = total, best = 0;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (TextWidth(TakeCP(s, mid) + ell, locale, tier, track) <= maxw) { best = mid; lo = mid + 1; }
        else hi = mid - 1;
    }
    const std::string out = TakeCP(s, best) + ell;
    // 覆盖语言轮次里最怕的事不是版面丑，而是「德文那一行被悄悄截成半句」。
    // AGENTPING_OVERFLOW=1 时把每次真截断的原文与可用宽度打到 stderr，配着图一起读。
    static const bool log_clip = getenv("AGENTPING_OVERFLOW") != nullptr;
    if (log_clip) fprintf(stderr, "[裁切] %.0fpt｜%s\n", (double)maxw, s.c_str());
    return out;
}

/// 路径太长时保住文件名：显示成 ~/…/hook.sh，而不是 ~/Library/Applica…。
/// 六种语言的「写入器」标签宽度不同，全路径在德/日/韩会被整段裁掉尾巴，
/// 而尾巴恰好是唯一能认出这是哪份脚本的部分。
static std::string MiddleClipPath(const std::string& s, float maxw, int locale, int tier) {
    if (TextWidth(s, locale, tier) <= maxw) return s;
    if (s.find('/') == std::string::npos) return ClipToWidth(s, maxw, locale, tier);
    std::vector<std::string> comps;
    std::size_t p0 = 0;
    for (std::size_t i = 0; i <= s.size(); i++)
        if (i == s.size() || s[i] == '/') {
            if (i > p0) comps.push_back(s.substr(p0, i - p0));
            p0 = i + 1;
        }
    if (comps.empty()) return ClipToWidth(s, maxw, locale, tier);
    const std::string head = s[0] == '/' ? "/" : "~/";
    const char* ell = g_cover[LATIN].count(0x2026) ? "\xE2\x80\xA6" : "...";
    // 从文件名往回整段地加，塞不下就停：~/Application Support/… → ~/…/AgentPing/hooks/hook.sh。
    // 只留文件名（旧写法）会把唯一有信息量的上级目录也扔掉。
    std::string fit = comps.back();
    bool took = false;
    for (int i = (int)comps.size() - 2; i >= 0; i--) {
        const std::string cand = comps[(std::size_t)i] + "/" + fit;
        if (TextWidth(head + ell + "/" + cand, locale, tier) <= maxw) { fit = cand; took = true; }
        else break;
    }
    if (!took) return ClipToWidth(comps.back(), maxw, locale, tier);
    return head + ell + "/" + fit;
}

// 从可执行文件位置反推 Contents/Resources；不在 .app 里则返回空
static std::string BundleResources() {
    std::string exe;
#ifdef __APPLE__
    char buf[2048];
    uint32_t n = sizeof buf;
    if (_NSGetExecutablePath(buf, &n) != 0) return {};
    exe = buf;
#else
    char buf[2048];
    ssize_t r = readlink("/proc/self/exe", buf, sizeof buf - 1);
    if (r <= 0) return {};
    buf[r] = 0;
    exe = buf;
#endif
    size_t slash = exe.rfind('/');
    if (slash == std::string::npos) return {};
    std::string bin_dir = exe.substr(0, slash);                  // .../Contents/MacOS
    size_t up = bin_dir.rfind('/');
    if (up == std::string::npos) return {};
    std::string parent = bin_dir.substr(0, up);
    // 资源可以是两种布局：
    //   ① .app 包：<...>.app/Contents/MacOS/agent-ping → <...>.app/Contents/Resources
    //   ② cmake --install：<prefix>/bin/agent-ping      → <prefix>/share/agent-ping
    // 先试 ②，没有再退回 ①。两种判断都是纯路径存在性检查，所以不按平台分叉：
    // .app 里根本没有 Contents/share/agent-ping，永远落到 ①，行为与从前一致。
    const char* env = getenv("AGENTPING_RESOURCES");
    if (env && *env) return env;
    struct stat st;
    const std::string shared = parent + "/share/agent-ping";
    if (!stat(shared.c_str(), &st) && S_ISDIR(st.st_mode)) return shared;
    return parent + "/Resources";
}

// 双击 .app 启动时没有参数：字体跟着包走
static std::string BundleFontDir() {
    std::string fonts = BundleResources() + "/fonts";
    FT_Library ft;
    if (FT_Init_FreeType(&ft)) return {};
    FT_Face face = nullptr;      // 打不开时 FreeType 不写回这个出参，留栈上垃圾就会在 FT_Done_Face 里段塞
    bool ok = FT_New_Face(ft, (fonts + "/" + kFace[SC]).c_str(), 0, &face) == 0;
    if (face) FT_Done_Face(face);
    FT_Done_FreeType(ft);
    return ok ? fonts : std::string();
}

static void AddChromeText(ImFontGlyphRangesBuilder& rb);

// ─────────────────────────────────────────────────────────────────────────────
// 活数据：后台线程扫，主线程只读一份发布出来的快照。
// 扫描会读几十上百个文件（本机实测冷扫 0.54s），绝不能放在渲染帧里。
// ─────────────────────────────────────────────────────────────────────────────
static const int kPanelW = 416;                 // r31 #win{width:416px}
static const double kScanEvery = 3.0;

// 几何逐条抄 r14/pin.html：main padding 12/12/16、区块 gap 12、行 py-8 pl-11 pr-8、
// rail w-3px 上下各缩 6、头像 22、列间 gap-2=8、表头三格 gap-2.5=10。
static const float kPadX = 12.0f, kPadTop = 12.0f, kPadBottom = 16.0f;
static const float kSectionGap = 12.0f, kGroupGap = 16.0f, kLabelRowGap = 6.0f;
static const float kRowGap = 6.0f;              // 每组 space-y-1.5：组头与行、行与行之间都是 6
static const float kRailW = 3.0f, kRowPl = 11.0f, kRowPr = 8.0f, kRowPadY = 8.0f;
static const float kAvatarD = 22.0f, kColGap = 8.0f;
// 行框高度不是拍的，是稿子的 line-height 乘以字号：body 1.5、leading-tight 1.25、
// leading-snug 1.375、leading-none 1。用「字号×1.2」这类估法会把每行都压掉 2~3pt，
// 六行一组差出来就是整屏比稿子矮。
static const float kTitleLine = kTierPx[T_TITLE] * 1.25f;                 // 15.625
static const float kMetaGap = 4.0f;                                       // mt-[4px]
static const float kMetaLine = kTierPx[T_SM] * 1.5f;                       // 15
static const float kDetailLine = kTierPx[T_CHIP] * 1.375f, kDetailPadY = 4.0f, kDetailGap = 6.0f;
static const float kBarH = 6.0f;
static const float kCanvasH = 850.0f;   // r31 .panel{height:850px}

// ── r20 的公共骨架（interaction.src.html 里 .head/.tabs/.dhead 三块）──────────
// 面板固定 640 高：内容不足 640 时底部标签栏挂在 640 的下沿，与稿子逐像素同构；
// 内容超过 640（接线屏那种长页）就让面板长高，标签栏跟着下移——浮层没有滚动条，
// 硬裁会把摆不下的行变成看不见也点不到，比「比稿子高一点」更坏。
static const float kHeadH = 42.0f;            // .head{height:42px}
static const float kTabsH = 44.0f;            // .tabs{height:44px}
static const float kDHeadH = 40.0f;           // .dhead{height:40px}
static const float kBodyPadTop = 4.0f;        // .inner{padding:4px 0 14px}
static const float kBodyPadBot = 14.0f;
static const float kMarginX = 14.0f;          // 稿子的左右 14px
static const float kSlTop = 12.0f, kSlBottom = 7.0f;   // .slabel padding:12px 14px 7px
static const float kSlLine = 10.0f;           // .tx font-size:10px / line-height 1
static const float kLogoD = 18.0f;

// 设置屏的几何，逐条抄 r14/settings.html 里 SettingsPopover.tsx 跑出来的 DOM class：
//   section = rounded-xl(12px 圆角) + border 1 + bg-surface-1 + p-3(12)
//   节头    = mono 10px + .16em + uppercase + text-st-idle，行框＝10×1.5＝15
//   节头到内容 mt-2＝8；内容行之间 space-y-1.5＝6；脚注 mt-2＝8 + 10px leading-snug(1.375)
//   开关行  = flex items-center：左 label 11.5px（行框 17.25）、右轨 18×32 → 行高取 18
//   工具行  = li flex items-center gap-2 px-2 py-1.5 + 20px 头像 → 20+12+2border＝34
//   胶囊    = mono 10px px-1.5 py-0.5 + 未选中那两条各 1px 边 → 15+4+2＝21
//   分段    = mono 11px px-2 py-0.5 + 边 1 → 16.5+4+2＝22.5
//   格子    = mono 10px leading-tight px-1.5 py-1.5 + 边 1 → 12.5+12+2＝26.5
// 稿子 #win 是 420×660，正文区＝420-2(卡边)-24(main padding)＝394，节内＝394-2-24＝368。
static const float kSecPad = 12.0f, kSecR = 12.0f, kSecHeadGap = 8.0f, kSecRowGap = 6.0f;
static const float kHead10Line = kTierPx[T_MLBL] * 1.5f;        // 15
static const float kNoteLine   = kTierPx[T_MLBL] * 1.375f;      // 13.75
static const float kLabelLine  = kTierPx[T_LABEL] * 1.5f;       // 17.25
static const float kToolNameLine = kTierPx[T_TOOL] * 1.5f;      // 18
static const float kToggleH = 18.0f, kToggleW = 32.0f, kKnobD = 12.0f;
static const float kChipH = kHead10Line + 2 * 2.0f + 2 * 1.0f;  // 21
static const float kSegLine = kTierPx[T_SEG] * 1.5f;            // 16.5
static const float kSegH = kSegLine + 2 * 2.0f + 2 * 1.0f;      // 22.5
static const float kTileLine = kTierPx[T_MLBL] * 1.25f;         // 12.5（leading-tight）
static const float kTileH = kTileLine + 2 * 6.0f + 2 * 1.0f;    // 26.5
static const float kToolLiH = 20.0f + 2 * 6.0f + 2 * 1.0f;      // 34

static std::mutex g_mtx;
static ap::Snapshot g_snap;          // 只在 g_mtx 下读写
static std::atomic<long> g_seq{0};   // 每发布一轮 +1
static std::atomic<bool> g_quit{false};

static void ScanLoop() {
    while (!g_quit.load()) {
        ap::Snapshot s = ap::scan_all(std::time(nullptr));
        { std::lock_guard<std::mutex> lk(g_mtx); g_snap = std::move(s); }
        g_seq.fetch_add(1);
        for (int i = 0; i < (int)(kScanEvery * 20) && !g_quit.load(); i++)
            usleep(50000);
    }
}

// ─────────────────────────────────────────────────────────────────────────────
// 面板一行「摆好的样子」：只存数据与口径，截断和翻译留到渲染时按 locale 现做
// （同一份数据要摆六种语言，写死一种截法另外五种就越界）。
// ─────────────────────────────────────────────────────────────────────────────
struct UIRow {
    int state;
    std::string title, project, agent, initial, detail, question, tool;
    std::vector<std::string> options;
    std::vector<std::string> option_desc;   // 与 options 并行；缺项＝这条选项没有说明
    int turns = 0, queue_pos = 0;
    double age;
    bool inferred;
    bool is_new = false;                 // 稿子 collect.py:413：age_s < 900 → 标题前挂辉光点
    std::vector<int> spark;              // 24 格 × 15 分钟的活跃度，稿子 run 行的 Spark 输入
    ImU32 hue;
    /// 一行的身份：agent id + 该 agent 里的会话 id。已读/稍后/落点都按这个键记，
    /// 单独用会话 id 会跨采集器撞名（两家都用 uuid，但不同家同名 uuid 不是没可能）。
    std::string key, agent_id, native_id;
    /// 这一行的会话形态签原文（IDE／CLI）。空＝采集层没给出正证，那一格整格不画。
    /// 值只由 ClientTagOf 给；不再按 agent 名字硬编码，否则 App 里开的会话会被写成 CLI。
    std::string client;
    /// 今天这一段的跨度（秒）：`.live` 的「连续 4h 12m」。起点不在今天就是 0，界面不画。
    double span_sec = 0;
    /// `.live` 的 `$ cmd`：尾部最后一条 tool_use 的真命令；空＝整行不画。
    std::string last_cmd;
    /// N1 循环证据（尾部 ≥3 条相同 tool_use 原文）。<3＝没有，chip 整格不画。
    int loop_count = 0;
    /// 重复段起点时刻，0＝没有。与 at 相减即「重复了多久」。
    double loop_from = 0;
    /// N2 循环证据逐条 (时刻, 命令原文)：详情屏「循环证据」卡的直接输入。
    std::vector<std::pair<double, std::string>> loop_events;
    /// N3 操作记录（今日）：详情屏「操作记录」卡与 N6 接力简报共用的一条管道。
    std::vector<std::string> op_files, op_cmds;
    int op_files_more = 0, op_cmds_more = 0;
    /// 首条 user 指令（接力简报的「任务」行）。
    std::string first_prompt;
    /// N7 进程哨兵：回合未收尾但该路 CLI 无同名进程。灰 chip，只标不响。
    bool proc_dead = false;
    /// 授权详情「触发说明」：hook 原文；空＝退回「工具」那一行。
    std::string trigger;
    /// 这一行的「等你」证据出自哪条通道（ap::AwaitSrc）：详情屏「来源」那一格按它选措辞。
    int await_src = ap::QS_LOG;
    /// R31 每行那一小截用量：只摆来源真给了的字段。Qoder 的 JSONL 没有 token
    /// 明细（全 0），所以 has_tokens 为假时整行不画——不拿 0 冒充读数。
    long tokens = 0;
    double credits = 0;
    bool has_tokens = false, has_credits = false;
    std::string model;
    std::string cwd;                       // 会话的工作区绝对路径：ZCode 落点要开到工作区窗口
    /// 这一条建出来的时刻（采集层给的 time_created，0＝这一路没给）。
    /// ZCode 落点用它分清「侧栏藏在显示更多后面」和「它这次运行压根没列」两种没点中。
    double created = 0;
    std::vector<ap::Session::Child> children;   // 子代理对话：主任务下可展开的那层
    /// 完成了但你还没看过（完成时刻 > 已读水位线）。只有完成态才有点；
    /// 双击跳过去或 ⓘ 看过详情就推进水位线，点消失。
    bool unseen = false;

    double at = 0;                       // 这条会话最后有动静的时刻（日轨要按它落点）
    /// 「已读」＝本进程内不再催；「稍后」＝20 分钟后自动恢复（settings.html:「20 分钟后恢复」）。
    bool acked = false, snoozed = false;
    bool muted() const { return acked || snoozed; }
};

/// 「停下来问你」的两种形态：带候选选项/AskUserQuestion 的是提问，其余是授权确认。
/// 详情路由、自动选行、状态胶囊都走这一个判据，三处不许各判一套。
static bool RowAsksQuestion(const UIRow& r) {
    return !r.options.empty() || r.tool == "AskUserQuestion";
}
/// 详情屏「来源」那一格的措辞：三条通道各有各的字，不许一律念 hook ——
/// ZCode/WorkBuddy/OpenCode 实测没有 hook 通道（--hook-status supported=0），
/// 把它们的问题说成「hook 收件箱」就是界面在编一个本机不存在的文件。
static const char* SourceKeyOf(const UIRow& r) {
    return r.await_src == ap::QS_HOOK ? "det_source_val"
         : r.await_src == ap::QS_DB   ? "det_source_val_db"
                                      : "det_source_val_log";
}
struct Chip { std::string name, initial; int n; ImU32 hue; };
/// 设置屏「监听工具」一行的数据源：本轮 scan 真返回的采集器，一个不多一个不少。
/// 三个布尔互斥（本机没有／读不通／今天没动静），全 false 才是「正常在听」。
struct Tool {
    std::string id, name, initial;
    bool available = false, unreadable = false, quiet = false;
    int rows = 0;
    ImU32 hue;
    // R31：来源自己写下的用量。没有 token 明细的采集器（Qoder）has_tokens 为假，
    // 面板就不摆 token 那一列；余额也不跨工具相加（每格是它自己账户的口径）。
    ap::UsageParts usage;
    double credits = 0;
    /// M2 趋势（估算）：5h 窗剩余%的差分速率（每小时百分点，负=在耗）。known=false 整行不画。
    bool trend_known = false;
    double trend_pct_per_hour = 0;
    std::vector<double> trend_recent;
    bool has_credits = false;
    std::vector<ap::ModelUse> models;
    std::array<long, 24> hourly{};
    std::array<long, 24> yday_hourly{};
    std::array<double, 24> credits_hourly{};
    std::array<double, 24> yday_credits_hourly{};
    ap::Quota quota;
    /// 这一路的会话形态（IDE／CLI）。空＝没有正证，那一格整格不画。
    /// 值一律由 ClientTagOf 给，不在这里按名字猜。
    std::string client;
    int wait_n = 0;
    bool present() const {
        return rows > 0 || usage.total() > 0 || has_credits || quota.known || available;
    }
};
struct PanelData {
    std::vector<UIRow> rows;
    std::vector<Chip> chips;             // 每个采集器一格（数字＝本轮真摆出来的行）
    std::vector<Tool> tools;             // 全部采集器，含本机没有的那几路
    std::vector<ap::Claim> claims;       // 权益领取：各家写在自己磁盘上的读数（只读层）
    std::vector<std::string> quiet;      // 今天没活动的采集器名
    std::vector<std::string> errors;     // 「某采集器：读失败原因」
    int hook_live = 0;                   // Hook 收件箱里这轮真数得到的信号文件数（数据源那一格）
    int needs = 0, run = 0;              // 顶栏两个数（needs＝介入+失败，run＝运行+排队）
    int await_n = 0, fail_n = 0;         // 状态项那三个数：介入与失败各算一档，不并成 needs
    int unseen_n = 0;                    // 今天完成但还没看过的条数（待处理清单的第二段）
    int queue_n = 0;                     // run 里有多少条其实在排队——悬停说明要摊开这一层
    double credits = 0;
    double yday_credits = 0;             // 昨天同窗用量，只为第三格的「较昨日」环比
    long today_tokens = 0;               // 今日 token 汇总（scan_all 已按今天窗口算过）
    bool has_today_tokens = false;
    int live = 0;                        // 状态项上的数字：非静置会话数
    int hero = -1;                       // 总览顶部「在跑」卡指的那一行（最近有动静的运行/排队会话）
    double now = 0, window_start = 0;    // 历史屏要按「今天零点→现在」算时刻，只此一处带过来
    /// M9 日聚合（最近 8 天，旧→新）与周/月累计；第一天上线只有一行，柱图如实少几根。
    std::vector<ap::Snapshot::DayUse> daily;
    long week_tokens = 0, month_tokens = 0;
    long yday_tokens = 0;
    /// 按工具的日聚合：今日一份 + 整份历史（分工具的时段消耗从这来，11-12 起积累）。
    std::map<std::string, ap::Snapshot::DayUse> agent_today;
    std::map<long, std::map<std::string, ap::Snapshot::DayUse>> agent_daily;
    std::map<long, std::map<std::string, std::map<std::string, ap::ModelUse>>> model_daily;  // v8·M16
    /// N5 等待镜子（本周）：闭合等待的次数/平均/最长（秒）。
    /// 与上面状态项计数 await_n 同名不同义——镜像这三枚带 mirror 前缀。
    long mirror_n = 0;
    double mirror_avg = 0, mirror_max = 0;
};
static PanelData g_pd;
static long g_pd_seq = -1;
/// 详情屏看的是哪一行。按 key 从本轮的 g_pd.rows 取最新一版；那一行被重扫挤掉时退回
/// 点下去时的那一份（屏幕上不能因为 3 秒重扫就突然空白）。
static std::string g_sel_key;
static int g_sel_kind = 0;               // 1＝问答详情，2＝授权详情
static UIRow g_sel_copy;
/// 接线状态缓存：探一次要读两份配置，2 秒一探足够（点「写入」之后立刻重探）。
static std::vector<ap::HookAgent> g_hooks;
static double g_hooks_at = -1;
/// 最近一次界面动作的回执（复制／接线／失败），2.5 秒后自己消失。
static std::string g_toast, g_toast_sub;
static double g_toast_at = 0;
/// r20 的 toast 在「详情屏里复制」这一路会多挂一颗「返回总览」（稿子 showToast 的 act 参数）。
/// 这是它唯一带动作的回执，所以不做成通用机制，只留一个开关：那颗按钮走 HIT_BACK。
static bool g_toast_go = false;
/// toast 左边那颗图标：3＝复制（RI_COPY），4＝跳转（RI_JUMP）。稿子按回执类型给图。
static int g_toast_icon = 3;
/// 历史屏翻到第几页（按从最新往旧的顺序）。只在一屏里有效，切走不重置也行。
static int g_hist_page = 0;
/// 上一帧历史屏真摆了几行：翻页入口的步长，与 pin 那套 g_shown 同一口径。
static int g_hist_shown = 0;

// ── R31 的界面状态 ─────────────────────────────────────────────────────────
// 与稿子的 fresh() 一一对应，只是把「返回栈」压成一层：稿子最多同时叠两屏
// （总览 → 账户 → 会话），返回一次就够，所以存「来时的屏」而不是完整历史。
static std::string g_r31_src = "all";      // 来源筛选：all 或 tool id
static bool g_r31_search = false;          // 总览里那条搜索框是否展开
static std::string g_r31_query;            // 会话搜索（项目 / 工具 / 客户端 / 问题）
static std::string g_r31_toolq;            // 工具列表搜索
static int g_r31_focus = 0;                // 0＝没有输入框在收字，1＝会话搜索，2＝工具搜索
// 原生输入框（platform/textfield*）：聚焦的那颗框把矩形与占位句登记给桥，桥负责
// NSTextField 的 show/跟帧/摘除。中文与组词全走原生输入法——这是 10-28 那次
// 「关 IME 上下文」绕法的正解（当时搜狗组词挂死，ASCII 直进队列、中文只剩 ⌘V）。
static float g_r31_field_rect[4] = {0, 0, 0, 0};
static bool g_r31_field_rect_ok = false;   // 上一帧真画过这颗框才允许字段定位
static int g_r31_field_tag = 0;            // 字段当前挂的框（0＝没挂）
static std::string g_r31_field_ph;         // 占位句随框登记（带语言）
static int g_r31_rail = 0;                 // 来源导轨从第几颗开始摆（横向滚动）
static std::string g_r31_account;          // 账户页看的是哪一路（空＝该路没有账户数据）
static bool g_r31_models = false;          // 账户页「按模型」是否展开
static bool g_r31_explain = false;         // 运行卡「今日最长」的说明是否展开
static std::vector<int> g_r31_trail;       // 返回栈：来时的 view
static int g_r31_detail_kind = 0;          // 1＝问答 2＝授权 3＝已完成
static std::string g_r31_detail_key;       // 详情屏那一行的 key（活数据按 key 重取）
static std::string g_r31_relay;            // 详情屏「任务接力」模式看哪一行（key）；空＝常规详情
static std::string g_r31_relay_brief;      // 接力简报原文（屏上预览/复制/导出共用这一份）
static int g_r31_useg = 0;                 // M9 用量屏时段：0今天 1昨天 2本周 3本月
static int g_r31_useg_unit = 0;            // v5 柱图量纲：0 tokens 1 Credits（两本账不合加）
static int g_r31_mfilter = -1;            // v8·M16 模型屏工具筛选：-1 全部，否则 tools 下标
static int g_r31_msort = 0;               // v8·M16 模型排序：0 按量 1 按命中 2 按名
static std::set<std::string> g_r31_mexp;  // v8·M16 模型行展开：seg:tool:model
static std::set<std::string> g_r31_useg_open;   // v5 账本里展开着的行：seg:ledger:tool
static std::set<std::string> g_r31_subopen; // 展开着子对话列表的行（key），跨屏保留
static bool g_lang_menu = false;            // 设置屏语言下拉是否展开
static int g_r31_hist_n = 12;               // 完成记录已加载到第几条（懒加载页大小 12）
static bool g_r31_queue_all = false;        // 首页队列是否展开全部（默认只摆前 8 行）

static const UIRow* SelectedRow(const std::string& key) {
    // 空键不能落到 g_sel_copy 上：那个默认行的 key 也是空串，会把一张「空头像＋等待确认」
    // 的鬼卡画出来（空收件箱时详情屏实测就是这样，而不是空态文案）。
    if (key.empty()) return nullptr;
    for (const auto& r : g_pd.rows) if (r.key == key) return &r;
    return g_sel_copy.key == key ? &g_sel_copy : nullptr;
}
/// 按「采集器 id + 该采集器里的会话 id」找行（横幅点击只带得到这两个，没有 key 可用）。
/// key 的两种拼法（采集器用 /、hook 收件箱用 :）不在这里兜——两处 key 各自稳定，
/// 而横幅带来的这对值就是行上的那两列，直接比它们最省事。
static const UIRow* RowOf(const std::string& agent_id, const std::string& native_id) {
    if (agent_id.empty() || native_id.empty()) return nullptr;
    for (const auto& r : g_pd.rows)
        if (r.agent_id == agent_id && r.native_id == native_id) return &r;
    return nullptr;
}
static bool g_relayout = false;
static bool g_panelVisible = true;
static GLFWwindow* g_win = nullptr;      // 点击要跳走时得先把这块面板收起来
/// 出图模式：这一轮是给取证的，点完不许真把窗口藏了（那样拍不到点击后的状态），也不许跳走。
static const char* g_shot_to = getenv("AGENTPING_SHOT");
/// 离屏探针轮：AGENTPING_CLICK 在这一轮是合成的，落点必须走假档（AGENTPING_LAND_SHOT 指定），
/// 否则「给六语并排图取证」会把他的桌面一家家点开。g_shot_to 在这一轮是空的，所以它拦不住。
static bool g_probe_round = false;

// ── 右缘窄柱（F 定稿：44pt 点名柱 + 300pt 分类预览卡）──────────────────────────
// 稿子＝2026-11-07 用户拍板的 F 方向（edge2.html dir=f，「这个好，这个非常好」）。
// 同一块窗口换一副形态：面板收着时缩成屏幕右缘的 440×工作区，窄柱常驻在工作区竖直
// 中线（不跟指针上下跑），指针落到柱上立刻往左展开预览卡。柱上只有两类微计数
// （待处理／待查看，0 的那类不画）＋每家 agent 一枚剪影徽标；有会话在跑时柱体换薄荷
// 描边加呼吸晕，在跑的那家剪影套旋转弧。窄柱期间窗口默认「鼠标穿透」，只有指针落在
// 柱或卡上才收回穿透——否则这条 440pt 宽的透明窗会把桌面右侧的点击全吃掉。
static const int kEdgeW = 440;          // 卡 300 + 缝 12 + 柱 44 + 右缩进 6 + 左留 78
                                        // 左留的 78 不是富余：卡的落影 σ=19，3.6σ≈68 才淡到底，
                                        // 柱的呼吸晕 σ=16 还要再外扩 58——少一格就在窗口沿切出直边
static const float kEdgeInset = 6.0f;   // 窄柱离屏幕右沿（稿子 .colv{right:6px}）
static const float kEdgeRevealX = 34.0f;   // 逻辑指针离屏幕右沿多远就长出胶囊
static const float kEdgeRevealY = 80.0f;   // 上下各让这么多 pt：在右缘别处来回走不算要唤出
static int g_waX = 0, g_waY = 0, g_waW = 0, g_waH = 0;   // 主屏工作区（y 向下）
static bool g_waKnown = false;
static bool g_edgeOff = false;          // AGENTPING_EDGE_OFF：整条关掉，退回「收面板就收窗」
enum WinMode { WIN_PANEL = 0, WIN_BANNER, WIN_EDGE, WIN_HIDDEN };
static int g_winMode = WIN_PANEL;
static bool g_modeDirty = true;
static int g_panelX = 0, g_panelY = 0;
static bool g_panelPosKnown = false;
static bool g_focusNext = false;        // 下一次进面板形态要不要抢键盘（从手柄唤出＝要）
static bool g_edgeShown = false;
static bool g_edgePass = true;          // 窗口当前是不是鼠标穿透（每次真改才更新）
#ifdef __APPLE__
static const bool g_edgeHost = true;
#else
// X11 这一档要有「能穿透」这条真路才敢亮这条带：路不通就整条不出现，建窗后问过系统再定
// （见 main 里那次 ap_mouse_passthrough_supported）。默认关，不给「没问就算有」留口子。
static bool g_edgeHost = false;
#endif

enum EdgeState { EDGE_IDLE = 0, EDGE_PEEK = 1 };
static int g_edgeState = EDGE_IDLE;
static double g_edgeStateAt = 0;        // 这一态进场时刻：只喂 140ms 的入场动画
static double g_edgeHideAt = 0;         // 离开后收起预览卡的到点（0＝没收）
static double g_edgeAnimUntil = 0;
static double g_edgeBeatAt = 0;         // 静置心跳：每 2 秒至少重画一帧（数据变了要跟上）
static float g_edgeHy = -1.0f;          // 舱位中心（窗口本地 y）
static int g_edgeRow = -1;              // 预览卡里指针停在哪一行
static bool g_edgeDownPrev = false;
static int g_edgeForce = -1;            // AGENTPING_EDGE：取证时钉死一态
static bool g_edgeEmpty = false;        // AGENTPING_EDGE_EMPTY：只验空态版面
static bool g_edgeNoRun = false;        // AGENTPING_EDGE_NORUN＝把「有在跑」压成 0，只验「光只跟着在跑走」
static bool g_edgeTrace = false;
// 「没有待介入」那一档不再常驻一块灰：静止时只是贴屏幕右沿的一道细线，指针推到跟前才长成胶囊。
// 11-01 用户实拍：浅色桌面上那颗常驻小条被压成 #787a7e 的死灰块，外面还糊一圈投影。
static float g_edgeReveal = 0.0f;         // 0＝细线，1＝胶囊
static float g_edgeRevealTo = 0.0f;       // 上一帧算出的目标：主循环拿它判「动画是否已收口」
static bool g_edgeNear = false;           // 逻辑指针在右缘唤出带里
static double g_edgeRevealAt = -1;        // 上一次推进动画的时刻（用它算帧间隔，循环会跳帧）
static double g_edgeRevealUntil = 0;      // 动画还在跑：这一时刻前每帧都得重画
static int g_edgeRevealForce = -1;        // AGENTPING_EDGE=nub|sliver：取证时钉死这一档
static float g_edgeCurX = 0, g_edgeCurY = 0;   // AGENTPING_EDGE_CURSOR：逻辑指针（绝对屏幕坐标）
static bool g_edgeCurSet = false;
// AGENTPING_EDGE_CURSOR 的换位写法 "x1,y1>x2,y2@t"：进手柄后 t 秒把逻辑指针挪到第二点。
// 只用来验「从 9pt 热区横移到签上」这条路径——静态点永远走不出这段位移。
// t 从第一帧手柄算起，不从进程启动算：烘字形要几百毫秒，按绝对时钟会踩空。
static float g_edgeCur2X = 0, g_edgeCur2Y = 0;
static double g_edgeCur2At = 0;
static bool g_edgeCur2Arm = false;
static double g_edgeFirstAt = -1;
static int g_edgeRowForce = -1;         // AGENTPING_EDGE_ROW
static int g_edgeClickRow = -1;         // AGENTPING_EDGE_CLICK：对预览卡第 N 行发一次合成点击
// F 窄柱的取证开关：预览卡当前摆哪一类（0＝待处理琥珀，1＝待查看钢蓝）。
// 种类在启动时由 AGENTPING_EDGE_KIND 钉一次，之后跟着悬停/清空走，不是每帧钉死——
// 否则「点一条待查看→它从清单消失」这条账永远拍不出来。
static int g_edgeKind = 0;
static int g_edgeMark = -1;             // 指针停在柱上第几枚剪影（-1＝没有）
static int g_edgeChip = -1;             // 指针停在跑条第几颗 chip（-1＝没有）
static bool g_edgeColHot = false;       // 指针在柱体上（描边受光升一档）
static int g_edgeMarkForce = -1;        // AGENTPING_EDGE_MARK：钉死剪影悬停
static int g_edgeMarkClick = -1;        // AGENTPING_EDGE_MARK_CLICK：对第 N 枚剪影发一次合成点击
static int g_edgeChipForce = -1;        // AGENTPING_EDGE_CHIP：钉死 chip 悬停
static int g_edgeChipClick = -1;        // AGENTPING_EDGE_CHIP_CLICK：对第 N 颗 chip 发一次合成点击

// ── 设置屏接的三个活口子 ────────────────────────────────────────────────────
// g_cfg 是「屏幕上那一屏」与 alert.cpp 的持久化之间唯一的桥：启动时 load、每次点击 save。
// 面板不再每轮 load（原来 RunAlertRound 每 3s 读一次盘）——那样设置屏上刚点下去的档
// 会被下一轮读盘盖掉，屏幕上亮着、账上却没改，是最难查的一种分叉。
static ap::AlertCfg g_cfg;
/// 0＝pin 列表，1＝设置屏。同一块窗口换内容，不另开窗口（另开就得多块卡框、多处收窗）。
static int g_view = 0;
/// 底部标签栏当前选中的那一格，用 g_view 的同一套编号（0 总览 / 5 历史 / 1 设置）。
/// 稿子 `data-act="back"` 是 `state.view = state.tab`：从详情返回要回到「你刚才所在的那一屏」，
/// 不是一律回总览。接线屏不是标签（它由设置屏的「打开」进去），所以它不改 g_tab。
static int g_tab = 0;
/// r20 的面板是固定 640 高、`.body{overflow-y:auto}` 且滚动条隐藏，所以长页（接线屏）
/// 在 C++ 这边只能自己算滚动：每屏一格偏移、一格上限、一格外框。
/// 上限由绘制那一趟量出来给下一帧用（单趟绘制），外框供 HandleInput 判「滚轮落不落在正文里」。
/// 这三样必须声明在 HandleInput 之前，而 r20 的绘制层是在文件后半段 include 进来的。
static float g_scroll[10] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
static float g_scrollTarget[10] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0};   // 滚轮写目标，帧间缓动过去（丝滑）
static float g_scrollMax[10] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
static ImVec2 g_bodyTop[10], g_bodyBot[10];
static bool g_bodyValid[10] = {false, false, false, false, false, false, false, false, false, false};
static float g_contentH[10] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
/// App 图标（assets/icon-1024.png 重采样成 RGBA 存进 brand_icon.h）上传后的纹理 id。
/// 稿子的 .mark 是同一张图，这里不许重画星芒，只能贴真像素。
static ImU64 g_brandTex36 = 0, g_brandTex68 = 0;
/// 稿子里 `.ag img` / `.m1 img` 用的是各家 logo；两张 64px 位图存在 agent_icons.h。
static ImU64 g_agentTexQoder = 0, g_agentTexClaude = 0;
/// r31 来源导轨要摆全部六路：后三路的官方像素存在 agent_icons31.h。
static ImU64 g_agent31TexZCode = 0, g_agent31TexWorkBuddy = 0, g_agent31TexOpenCode = 0;
static ImU64 g_agent31TexQwenWork = 0, g_agent31TexPi = 0, g_agent31TexCodex = 0;
/// DeepSeek Harness 的瓷贴（品牌蓝底＋白鲸），与上面几路同一格式。
static ImU64 g_agent31TexDeepSeek = 0;
static ImU64 g_agentTexGemini = 0, g_agentTexAntigravity = 0;
/// 右缘窄柱那几枚剪影（edge_marks.h，白底＋形状覆盖度当 alpha）：稿子的
/// `.cv-a .g i{background-color:…;mask:url(...)}` 只有贴纹理才认，画的时候乘墨色。
static ImU64 g_markTexQoder = 0, g_markTexWorkBuddy = 0, g_markTexZCode = 0, g_markTexClaude = 0, g_markTexQwenWork = 0, g_markTexCodex = 0;
static ImU64 g_markTexDeepSeek = 0;
static ImU64 g_markTexGemini = 0, g_markTexAntigravity = 0;
// ── 自绘横幅：券到账时在桌面弹一块小卡（2026-10-30 用户拍板「我们自己画一块横幅窗」）──
// 为什么不走系统横幅：那条通道先要过「系统设置→通知→Agent Ping」这道闸，本机实测档位是
// 「被关着」，ap_notify_post 于是只返回 1（兜底出声）——人眼前什么都没有。自己画不欠授权。
// 它吃同一颗开关（AlertCfg::claims）与同一颗免打扰：关掉＝真不弹，不是弹了不响。
struct BannerItem {
    std::string agent;   // 厂商 id：Brand31 认它，落点也按它认
    std::string key;     // 整条券键 claim:<vendor>:<日期>
    std::string title;   // 「WorkBuddy · 有券可领」
    std::string body;    // 「100 credits 待领 · 点横幅进权益屏」
};
static std::vector<BannerItem> g_banners;
static bool g_bannerActive = false;   // 本帧画的是横幅而不是面板
static bool g_bannerShown = false;    // 窗口因横幅被叫醒：收起时要还它睡回去
static float g_bannerH = 0.0f;        // 绘制那一趟量出来的卡高，供 WantedWindowH 下一帧用
// 没有倒计时：2026-10-30 用户拍板「弹的话不点就常驻，点了才没」。收起只有三条路——
// 点那一行（进权益屏）、表头 ✕（整块收掉）、以及那张券自己不再可领（见 RunAlertRound 的撤账）。
/// 一批横幅的卡高：绘制层和「叫醒窗口那一帧的尺寸」用同一条式子。
/// 第一帧还没量过时若按 0 开窗，窗口会先是一条空白再被 settle 拉长。
static float BannerHeight(int n) { return 38.0f + 62.0f * (float)n + 10.0f; }

/// 换屏。r20 每屏各有自己的滚动位置，切过去必须从头顶开始——稿子每次 render() 重建 DOM，
/// `.body` 的 scrollTop 自然归零；这边不清就会把上一屏滚到 halfway 的偏移带过去。
/// 同一屏内的位置要留着（滚下去点一行再返回，不该被弹回头顶），所以只清目标屏那一格。
/// 屏号不连续：权益屏占的是 9（4 号在 r20 就空出来了），只按「最大号」写死会把新屏的
/// 一次切换静默吃掉——实测点「权益」标签，命中区、DoAction 全走通了，屏却没换。
static void GotoView(int v) {
    if (v < 0 || v > 9) return;
    g_view = v;
    g_scroll[v] = 0.0f;
    g_scrollTarget[v] = 0.0f;
    g_relayout = true;
}
/// 这一轮界面用哪一语（kStr 六列的下标）。优先级从低到高：平台层探测 → settings.txt
/// 的 lang（设置屏那颗 .sel 写的）→ AGENTPING_LANG（取证口，必须盖得过他存的偏好，
/// 否则同一份设置只能拍出一种语言）。取值口径见 [语言] 那行打印。六语的界面固定文案
/// 在启动时就全烘进图集（AddChromeText 遍历 kLocales），会话标题那类活文本由这一版 ImGui
/// 按需栅格化，所以运行时改口不会出现半屏旧字半屏新字。
/// 改完必须 g_relayout：RefFace 决定行框高，换语等于换度量。
/// 初值只在「main 还没跑到检测」时生效。
static int g_loc = AP_LANG_ZH;
/// 上一轮「还在动」（非静置）的会话身份键。设置屏打开「已完成」那一档后，只有
/// 从这条集合里掉出来的会话才允许响 —— 没有它，第一次打开就会把几十条几天前静置的
/// 会话当成跳变，连吵十几轮（alert.h 里同一条门）。
static std::set<std::string> g_active;
static const int kSetW = 340;            // r20 里设置屏与总览同宽（稿子不再有 420 那版）

// ─────────────────────────────────────────────────────────────────────────────
// 画原子：全部是 r14/pin.html 里那一套（胶囊 / 头像环 / 左侧状态条 / 引用块）
// ─────────────────────────────────────────────────────────────────────────────
static const float kPillH = kTierPx[T_PILL] + 2 * 2.0f + 2 * 1.0f;   // 15.5：leading-none 的 9.5 + py-[2px] + 上下 1px 边
static const float kCardR = 14.0f;   // r20 #win{border-radius:14px}

static void PillRect(ImDrawList* dl, float x, float y, float w, float h, ImU32 fill, ImU32 border, float r) {
    dl->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), fill, r);
    dl->AddRect(ImVec2(x + 0.5f, y + 0.5f), ImVec2(x + w - 0.5f, y + h - 0.5f), border, r, 0, 1.0f);
}

// 稿子的胶囊/头像底不是纯色，是 background-image:linear-gradient(180deg, A, B)。
// ImGui 没有「圆角 + 渐变」这一档：AddRectFilledMultiColor 只能画直角四角渐变，
// 圆形/胶囊若拆成半盘 + 中段，接缝会落在圆心变成硬边。这里按竖向切带，
// 每带的左右边界由圆角方程解出，带色取该带中心的插值 —— 15pt 高切 20 带足够连续。
static ImU32 MixA(ImU32 a, ImU32 b, float t) {
    auto ch = [&](int i) {
        int av = (a >> (i * 8)) & 0xFF, bv = (b >> (i * 8)) & 0xFF;
        return (int)(av + (bv - av) * t + 0.5f);
    };
    return IM_COL32(ch(0), ch(1), ch(2), ch(3));
}

// 把带 alpha 的 CSS 色合成到不透明底上，拿回一个不透明色。设置屏满屏都是
// 「bg-primary/25」「border-hairline」这类半支，而两端的过渡（transition-colors）要按
// 颜色插值：直接 MixA 两支带 alpha 的色会把透明度也从 9% 插到 50%，Chrome 不是这么算的
// —— 它先把两支各自拍到底上，再在拍好的结果之间插。底取节的 kSurface1，与屏幕上真叠的那层一致。
static ImU32 Over(ImU32 base, ImU32 src) {
    const float a = (float)(src >> 24) / 255.0f;
    return MixA(base, (src & 0x00FFFFFFu) | (255u << 24), a);
}

// 圆角矩形 + 竖向渐变。
// 旧版用 20 条横带近似：带宽 h/20 只要大于圆角半径，带心就落在圆角区之外，整条第一带
// 会被当成直边填满 —— 850 高的面板是 42pt/带、23pt 圆角，四角直接成了直角（实测窗
// 左上像素＝面板色，光边弧露在方角里侧）。横带在几何上就写不准：圆顶处切线与 x 轴
// 平行，带高再小，那条带的横向偏差仍是 √(2r·带高)，20 带缩到 200 带也还有 3pt 方肩。
// 这里按角度铺圆角、整条轮廓一次填：顶点色由 y 插值（线性函数在三角形内插值仍是同一
// 函数，渐变是精确的），抗锯齿沿用 ImGui 自己的做法 —— 内圈顶点沿内法线缩半个 fringe、
// 外圈顶点外扩半个 fringe 且 alpha=0。
static void GradRound(ImDrawList* dl, float x, float y, float w, float h, float r,
                      ImU32 rgbTop, ImU32 rgbBot, ImU32 border) {
    if (w <= 0.0f || h <= 0.0f) return;
    float rr = r;
    if (rr > h * 0.5f) rr = h * 0.5f;
    if (rr > w * 0.5f) rr = w * 0.5f;
    if (rr < 0.0f) rr = 0.0f;
    auto colAt = [&](float yy) {
        float t = (yy - y) / h;
        t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
        return MixA(rgbTop, rgbBot, t);
    };
    if (rr < 0.75f) {
        dl->AddRectFilledMultiColor(ImVec2(x, y), ImVec2(x + w, y + h),
                                    rgbTop, rgbTop, rgbBot, rgbBot);
    } else {
        const float kPi = 3.14159265358979f;
        int seg = (int)(rr * 1.6f) + 2;               // 每 90°：r=23 → 38 段，弦高 < 0.01pt
        if (seg < 6) seg = 6;
        if (seg > 48) seg = 48;
        enum { kMaxPts = 4 + 4 * 49 };
        ImVec2 pts[kMaxPts];
        int n = 0;
        auto arc = [&](float cx, float cy, float a0, float a1) {
            for (int i = 0; i <= seg && n < kMaxPts; i++) {
                const float a = a0 + (a1 - a0) * (float)i / (float)seg;
                const ImVec2 p(cx + std::cos(a) * rr, cy + std::sin(a) * rr);
                // 舱与小条都是 w＝2r 的跑道形：相邻两段弧在顶/底正中交接出**同一个点**。
                // 零长度边的法线互相抵消，那一格的内外圈顶点重合、抗锯齿带翻折回形体内部，
                // 实测在胶囊里留下一个叠了三层底色的暗点（11-01 实拍 1px @dev 911,1007）。
                if (n > 0 && std::fabs(p.x - pts[n - 1].x) < 1e-4f &&
                    std::fabs(p.y - pts[n - 1].y) < 1e-4f) continue;
                pts[n++] = p;
            }
        };
        arc(x + rr, y + rr, kPi, kPi * 1.5f);             // 左上 → 上沿起点
        arc(x + w - rr, y + rr, kPi * 1.5f, kPi * 2.0f);  // 右上 → 右沿起点
        arc(x + w - rr, y + h - rr, 0.0f, kPi * 0.5f);    // 右下 → 下沿起点
        arc(x + rr, y + h - rr, kPi * 0.5f, kPi);         // 左下 → 回到起点
        if (n > 1 && std::fabs(pts[n - 1].x - pts[0].x) < 1e-4f &&
            std::fabs(pts[n - 1].y - pts[0].y) < 1e-4f) n--;   // 正圆：首尾也重合
        const float aa = dl->_FringeScale * 0.5f;
        dl->PrimReserve((n - 2) * 3 + n * 6, n * 2);
        const unsigned int base = dl->_VtxCurrentIdx;
        const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
        for (int i = 0; i < n; i++) {
            const ImVec2& p0 = pts[(i + n - 1) % n];
            const ImVec2& p1 = pts[i];
            const ImVec2& p2 = pts[(i + 1) % n];
            // 顶点法线取前后两条边的外法线均值（顺时针路径里 (dy,-dx) 朝外）。
            float nx = 0.0f, ny = 0.0f;
            for (int k = 0; k < 2; k++) {
                const ImVec2& a = k == 0 ? p0 : p1;
                const ImVec2& b = k == 0 ? p1 : p2;
                float ex = b.y - a.y, ey = -(b.x - a.x);
                const float d2 = ex * ex + ey * ey;
                const float inv = d2 > 1e-6f ? 1.0f / std::sqrt(d2) : 0.0f;
                nx += ex * inv;
                ny += ey * inv;
            }
            const float d2 = nx * nx + ny * ny;
            const float inv = d2 > 1e-6f ? aa / std::sqrt(d2) : 0.0f;
            nx *= inv;
            ny *= inv;
            const ImU32 ci = colAt(p1.y);
            dl->PrimWriteVtx(ImVec2(p1.x - nx, p1.y - ny), uv, ci);                 // 内圈
            dl->PrimWriteVtx(ImVec2(p1.x + nx, p1.y + ny), uv, ci & 0x00FFFFFFu);   // 外圈 alpha=0
        }
        for (int i = 2; i < n; i++) {
            dl->PrimWriteIdx((ImDrawIdx)base);
            dl->PrimWriteIdx((ImDrawIdx)(base + ((i - 1) << 1)));
            dl->PrimWriteIdx((ImDrawIdx)(base + (i << 1)));
        }
        for (int i = 0; i < n; i++) {
            const int i0 = i, i1 = (i + 1) % n;
            dl->PrimWriteIdx((ImDrawIdx)(base + (i1 << 1)));
            dl->PrimWriteIdx((ImDrawIdx)(base + (i0 << 1)));
            dl->PrimWriteIdx((ImDrawIdx)(base + (i0 << 1) + 1));
            dl->PrimWriteIdx((ImDrawIdx)(base + (i0 << 1) + 1));
            dl->PrimWriteIdx((ImDrawIdx)(base + (i1 << 1) + 1));
            dl->PrimWriteIdx((ImDrawIdx)(base + (i1 << 1)));
        }
    }
    if (border)
        dl->AddRect(ImVec2(x + 0.5f, y + 0.5f), ImVec2(x + w - 0.5f, y + h - 0.5f), border, rr, 0, 1.0f);
}

// 圆形头像底：稿子是 22px 圆 + linear-gradient(180deg, hue 26%, hue 8%) + 55% 描边。
static void GradCircle(ImDrawList* dl, ImVec2 c, float r, ImU32 rgbTop, ImU32 rgbBot, ImU32 border) {
    GradRound(dl, c.x - r, c.y - r, 2.0f * r, 2.0f * r, r, rgbTop, rgbBot, 0);
    if (border) dl->AddCircle(c, r - 0.5f, border, 24, 1.0f);
}

// CSS 的 box-shadow = 元素形状（按 spread 外扩）被 σ=blur/2 的各向同性高斯核模糊。
// ImGui 没有模糊，只能沿「到原形边缘的距离」把浓度曲线切成一圈一圈画上去。两处都得讲对：
// ① 浓度必须取**模糊后的轮廓覆盖率**，不能取半平面解 0.5·erfc(d/(σ√2))。那条式子只在
//    「原形比 σ 大得多」时成立，而稿子里这些发光体全都比 σ 小——5px 点半径 2.5pt 对 σ=2pt、
//    3pt 宽的竖条对 σ=3pt。拿半平面去套会把边缘第一带算到 0.241，稿子实测只有 0.157；
//    旧版为此把 σ 手工放大到 0.64·blur 去凑，凑出来的结论「Chrome 比自己的规范画得肥」
//    是模型错，不是浏览器错。换成精确轮廓后没有自由参数：σ 就是 blur/2、spread 就是 CSS 写的值。
// ② 画的方式是「从外向内叠不透明实心形 + 每层浓度按还差多少补多少」，不是等宽描边圆环：
//    环宽 0.5pt 在 Retina 上只有 1 个设备像素，会被路径抗锯齿吃掉一半。
// 用稿子渲出的 2× 图核对：5px 元信息点（blur 4、α60%）12 个半径点最大偏差 0.0055、rms 0.0041；
// 3pt 竖条（blur 6、α55%）前 6 个点最大偏差 0.006。
static const float kSqrt2 = 1.41421356f;

// 宽度 2·halfW 的实心长条，一维高斯模糊后在带外距 d 处的覆盖率。halfW→∞ 退化成半平面。
static float SlabCov(float d, float halfW, float sig) {
    return 0.5f * ((float)std::erf((2.0f * halfW + d) / (sig * kSqrt2)) -
                   (float)std::erf(d / (sig * kSqrt2)));
}

static float BesselI0(float x) {
    float s = 1.0f, t = 1.0f;
    for (int k = 1; k < 64; ++k) {
        t *= (x * x) / (4.0f * k * k);
        s += t;
        if (t < 1e-7f * s) break;
    }
    return s;
}

// 半径 R 的实心圆，二维高斯模糊后在距圆心 r 处的覆盖率（先对角度积掉，剩这条一维积分）。
static float DiscCov(float r, float R, float sig) {
    const int n = 128;                       // Simpson 步数
    const float h = R / n, s2 = sig * sig, rr = r * r;
    float acc = 0.0f;
    for (int i = 0; i <= n; ++i) {
        float rho = i * h;
        float f = (rho / s2) * std::exp(-(rho * rho + rr) * (0.5f / s2)) * BesselI0(rho * r / s2);
        acc += f * ((i == 0 || i == n) ? 1.0f : (i % 2 ? 4.0f : 2.0f));
    }
    return acc * h / 3.0f;
}

static int GlowDisc(ImDrawList* dl, ImVec2 c, float R, float blur, float spread, ImU32 col,
                    float min_inc = 0.0f) {
    const float sig = blur * 0.5f;
    const float a0 = (float)(col >> 24) / 255.0f;
    if (sig < 0.3f || a0 <= 0.0f) return 0;
    const float Rs = R + spread;
    const float step = 0.5f;
    int nf = 0;                                 // 真画了几层，给成本读数用（不是推算）
    // 从最外圈往里画**实心**圆盘，每圈的 alpha 取「目标覆盖 − 已画覆盖」/(1 − 已画覆盖)，
    // 于是一个像素上从外到内的所有次混合正好凑成模糊后的轮廓覆盖率。
    // 不用描边圆环：环宽 0.5pt 在 Retina 上只有 1 个设备像素，ImGui 的路径抗锯齿两边各
    // 羽化 1px，实测峰值只有该带应有浓度的一半（5px 点左沿第一像素量到 0.066，目标 0.152）。
    float done = 0.0f;
    for (float e = 3.5f * sig; e > 0.0f; e -= step) {
        float t = a0 * DiscCov(R + e + step * 0.5f, Rs, sig);
        if (t <= done) continue;
        float inc = (t - done) / (1.0f - done);
        // 攒到 ≥min_inc 再画：8 位帧缓冲下，一层只有 1/255 时每个通道各被舍向 0，叠 35 层
        // 也攒不出一个 LSB，且「哪条通道先饿死」取决于色值——实测把这支青光的红通道整个吃掉
        // （稿子头 Δ(+33,+66,+70) → 画成 (+3,+50,+63)，舱外读成纯青 #00ACAC）。
        if (inc < min_inc) continue;
        int a = (int)(255.0f * inc + 0.5f);
        if (a <= 0) continue;
        dl->AddCircleFilled(c, R + e + step * 0.5f, (col & 0x00FFFFFFu) | ((ImU32)a << 24), 0);
        nf++;
        done += (1.0f - done) * ((float)a / 255.0f);   // 按真画上去的浓度反算，量化偏差不累积
    }
    if (R > 0.0f) {
        dl->AddCircleFilled(c, R, col, 0);             // 原形内部，随后被实心元素盖住
        nf++;
    }
    return nf;
}

// 同一条曲线，原形换成长方条。取短边算覆盖率：稿子的 Rail 是 3pt 宽、39pt 高，
// 长边方向 σ(=3pt) 远小于半边长 19.5pt，那一维的覆盖率在所有画得出的带上都≈1。
static void GlowRect(ImDrawList* dl, ImVec2 pmin, ImVec2 pmax, float rounding, float blur,
                     float spread, ImU32 col) {
    const float sig = blur * 0.5f;
    const float a0 = (float)(col >> 24) / 255.0f;
    if (sig < 0.3f || a0 <= 0.0f) return;
    const float halfW = std::min(pmax.x - pmin.x, pmax.y - pmin.y) * 0.5f + spread;
    const float step = 0.5f;
    float done = 0.0f;
    for (float e = 3.5f * sig; e > 0.0f; e -= step) {
        float t = a0 * SlabCov(e + step * 0.5f, halfW, sig);
        if (t <= done) continue;
        int a = (int)(255.0f * (t - done) / (1.0f - done) + 0.5f);
        if (a <= 0) continue;
        dl->AddRectFilled(ImVec2(pmin.x - e - step * 0.5f, pmin.y - e - step * 0.5f),
                          ImVec2(pmax.x + e + step * 0.5f, pmax.y + e + step * 0.5f),
                          (col & 0x00FFFFFFu) | ((ImU32)a << 24), rounding + e + step * 0.5f);
        done += (1.0f - done) * ((float)a / 255.0f);
    }
    dl->AddRectFilled(pmin, pmax, col, rounding);
}

// 稿子 .glass-pill 的受光：box-shadow 的 inset 0 1px 0 white/26% + ::after 那条
// 「左右各缩 10%、高 44%、白 30%→0%」的圆角高光带。backdrop-filter 那层在 ImGui 里
// 拿不到（要窗口背后的像素），但让胶囊读起来像玻璃的其实是这两条高光，不是模糊。
static void GlassSheen(ImDrawList* dl, float x, float y, float w, float h) {
    float hy = y + 1.0f, hh = h * 0.44f;
    GradRound(dl, x + w * 0.1f, hy, w * 0.8f, hh, hh * 0.5f,
              IM_COL32(255, 255, 255, 77), IM_COL32(255, 255, 255, 0), 0);
    dl->AddLine(ImVec2(x + 4.0f, y + 0.5f), ImVec2(x + w - 4.0f, y + 0.5f), IM_COL32(255, 255, 255, 66), 1.0f);
    dl->AddLine(ImVec2(x + 4.0f, y + h - 0.5f), ImVec2(x + w - 4.0f, y + h - 0.5f), IM_COL32(0, 0, 0, 66), 1.0f);
}

// 一颗玻璃胶囊：竖向渐变底 + 1px 描边 + 受光。top/bot 是 color-mix 的两个百分比。
static void GlassPill(ImDrawList* dl, float x, float y, float w, float h, float r,
                      ImU32 rgbTop, ImU32 rgbBot, ImU32 border) {
    GradRound(dl, x, y, w, h, r, rgbTop, rgbBot, border);
    GlassSheen(dl, x, y, w, h);
}

// 稿子 .flow-bar：repeating-linear-gradient(115deg, st-run 0 8px, st-run/30% 8px 14px)，
// background-size:28px 100%，pb-flow 0.9s 把 background-position 推到 28px。
// 115° 的渐变轴在屏幕坐标里是 (sin115, -cos115) = (0.906, 0.423)：条纹垂直于轴，
// 所以竖着一格高要水平偏 tan(25°)=0.467 倍；沿轴 14px 的一格换算到水平是 14/0.906=15.45px。
static void FlowStripe(ImDrawList* dl, float x0, float y0, float x1, float y1,
                       ImU32 solid, double tn) {
    const float h = y1 - y0;
    if (x1 - x0 < 1.0f || h < 1.0f) return;
    dl->PushClipRect(ImVec2(x0, y0), ImVec2(x1, y1), true);
    // 缝里不是凹槽底色：稿子的 repeating-gradient 第二段是 st-run 30%，铺满整条。
    dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), WithA(solid, 77));
    const float period = 15.45f;                // 沿轴 8px 实 + 6px 虚 → 水平 8.83 + 6.62
    const float wide = 8.83f;
    const float skew = h * 0.467f;              // 115deg 的水平切变
    float off = (float)std::fmod(tn / 0.9, 1.0) * 28.0f;   // 一格 28px / 0.9s，向右
    for (float sx = x0 - period * 3.0f - off; sx < x1 + period; sx += period) {
        ImVec2 p[4] = { {sx, y1}, {sx + wide, y1}, {sx + wide + skew, y0}, {sx + skew, y0} };
        dl->AddConvexPolyFilled(p, 4, solid);
    }
    dl->PopClipRect();
}

// CSS 的 animation-timing-function 是一条三次贝塞尔，而且**逐关键帧段各套一次**：
// 0%→50%→100% 的往复，上升段 k=ease(p)、下降段 k=1−ease(p2)（不是把整条正弦摊平，
// 也不是 ease(1−p2)——那会把曲线镜像到错误的一侧）。稿子里挂这条曲线的四个原子：
//   .anim-breathe 1.9s ease-out / .anim-halo 1.9s ease-in-out
//   .anim-ping    1.9s ease-out / .typing-dot 1.1s ease-in-out
// 二分 24 次解 x(s)=p，误差 <1e-7，远小于 8bit 量化。
static float CssBezier(float x1, float y1, float x2, float y2, float p) {
    if (p <= 0.0f) return 0.0f;
    if (p >= 1.0f) return 1.0f;
    float lo = 0.0f, hi = 1.0f, s = p;
    for (int i = 0; i < 24; i++) {
        s = (lo + hi) * 0.5f;
        float u = 1.0f - s;
        float bx = 3.0f * u * u * s * x1 + 3.0f * u * s * s * x2 + s * s * s;
        if (bx < p) lo = s; else hi = s;
    }
    float u = 1.0f - s;
    return 3.0f * u * u * s * y1 + 3.0f * u * s * s * y2 + s * s * s;
}

static const float kEaseOut[4] = { 0.0f, 0.0f, 0.58f, 1.0f };
static const float kEaseInOut[4] = { 0.42f, 0.0f, 0.58f, 1.0f };

// 往复包络：tn 落在 [0,period) 的前半段从 0 涨到 1、后半段按同一条曲线落回 0。
static float PingK(double tn, float period, const float* ez) {
    float p = (float)std::fmod(tn < 0 ? 0.0 : tn, period) / period;
    return p < 0.5f ? CssBezier(ez[0], ez[1], ez[2], ez[3], p * 2.0f)
                    : 1.0f - CssBezier(ez[0], ez[1], ez[2], ez[3], (p - 0.5f) * 2.0f);
}

// ─────────────────────────────────────────────────────────────────────────────
// 交互层。稿子里 await 行每个零件都写着它是 <button>（SessionRow.tsx:190 的「已读 / 稍后」、
// :137 的选项按钮），各自带 hover/active 样式；面板这边此前只画不接——一颗都点不动。
// 这里补上「点到了 → 到底做什么」，动作逐条对齐 Swift 已上线的口径（PinBoard.swift:228-250）。
//
// 命中框由「绘制」那一趟顺手登记（g_hits），下一帧拿它判悬停与点击：几何只许一处计算，
// 测量那趟不许另算一套（否则量出来的行框与点下去的框会分叉）。代价是悬停滞后一帧＝16ms，
// 比稿子自己那条 150ms 过渡短一个数量级，看不出来。
// ─────────────────────────────────────────────────────────────────────────────
enum HitAct { HIT_OPEN = 0, HIT_READ = 1, HIT_LATER = 2, HIT_OPTION = 3,
              HIT_SET = 4, HIT_SETTINGS = 5, HIT_BACK = 6, HIT_MORE = 7,
              HIT_BACKOV = 8, HIT_NAVHIST = 9, HIT_NAVSETUP = 10,
              HIT_HOOKINST = 11, HIT_JUMP = 12, HIT_COPY = 13, HIT_HISTMORE = 14,
              // r20 版式新加的四个落点：
              // HIT_LANG    设置屏「语言」那颗 .sel（没有下拉控件，点一下轮换到下一语）
              // HIT_SKIP    接线屏表头的「跳过」（data-act="skip" → 回总览）
              // HIT_TABOV   底部标签栏的「总览」
              // HIT_COPYTEXT 接线屏两个代码框的「复制」：复制 h.title 里装的那段原文
              HIT_LANG = 15, HIT_SKIP = 16, HIT_TABOV = 17, HIT_COPYTEXT = 18,
              // R31 版式新接的落点：
              // HIT_R31BACK 子屏左上那颗「← 来处」；HIT_SRC 来源导轨（key＝tool id / all）；
              // HIT_TAB31 会话/用量两个标签（opt＝0 / 6）；HIT_INFO31 行上的 ⓘ 进详情；
              // HIT_RAILNEXT 导轨箭头；HIT_TOOLS31 全部工具；HIT_ACCOUNT31 账户页；
              // HIT_MODELSTOG 按模型展开；HIT_SEARCHTOG 搜索框；HIT_CLEARQ 清搜索；
              // HIT_GEAR 设置；HIT_EXPLAIN 轮次说明；HIT_ACCTSESS 账户页看会话；
              // HIT_PICKTOOL 工具列表选一路；HIT_SEARCHFIELD 输入框收字。
              // HIT_SHOWALL31 空态「查看全部会话」；HIT_HISTORY31 总览页脚进完成记录。
              HIT_R31BACK = 19, HIT_SRC = 20, HIT_TAB31 = 21, HIT_INFO31 = 22,
              HIT_RAILNEXT = 23, HIT_TOOLS31 = 24, HIT_ACCOUNT31 = 25,
              HIT_MODELSTOG = 26, HIT_SEARCHTOG = 27, HIT_CLEARQ = 28,
              HIT_GEAR = 29, HIT_EXPLAIN = 30, HIT_ACCTSESS = 31,
              HIT_PICKTOOL = 32, HIT_SEARCHFIELD = 33,
              HIT_SHOWALL31 = 34, HIT_HISTORY31 = 35,
              // HIT_SUBTOG 队列行/运行卡上那颗「N 条子对话」的展开开关
              HIT_SUBTOG = 36,
              HIT_H31MORE = 38,      // 完成记录「还有 N 条」补位行（自动续页的兜底入口）
              HIT_QUEUEALL = 39,     // 首页队列「还有 N 条」：展开全部待处理行
              // HIT_AXGO 接线屏第三步那颗「去系统设置」：开到「隐私与安全性 → 辅助功能」
              // HIT_BANNER 自绘横幅上的一行券（key＝券键，opt＝第几条）；HIT_BANNERCLOSE 是右上角✕
              // HIT_CLAIMREFRESH 权益屏表头那颗「刷新」：立刻重读三家落盘读数
              // HIT_CLAIMCARD 权益卡整张：把这家的 App 唤到前台（领取仍归他自己点）
              HIT_AXGO = 40, HIT_BANNER = 41, HIT_BANNERCLOSE = 42, HIT_CLAIMREFRESH = 43,
              HIT_CLAIMCARD = 44,
              // v3 第一批：详情屏「导出摘要 .md」（用户触发的唯一新写盘面）与「任务接力」
              //（详情屏内切到接力简报模式，再点一次返回常规详情）。
              HIT_EXPORTMD = 45, HIT_TASKRELAY = 46,
              // M9 用量屏时间维度那排筛选（今天/昨天/本周/本月），opt＝段号。
              HIT_USEG = 47,
              // v5：柱图量纲切换（opt＝0 tokens / 1 Credits）与账本行展开（key＝seg:ledger:tool）。
              HIT_USEGUNIT = 48, HIT_USEGROW = 49,
              // v8·M16 模型屏的工具筛选 chips（opt＝g_pd.tools 下标，-1 全部）。
              HIT_MFILTER = 50, HIT_MSORT = 51, HIT_MEXP = 52 };
/// 设置屏上每一颗控件的身份。`Hit::row` 装这个，`Hit::opt` 装分段控件的取值。
/// 顺序与设置屏从上到下一致，改了要把 alert.cpp 的 key 表一起看一遍。
/// SC_DND 是 r20 那行「免打扰」：屏上叫免打扰、账上也叫 dnd，同向，所以不像
/// SC_NOTIFY（屏上「系统通知」对账上 dnd 要取反）那样绕一道。
static void Toast(const std::string& a, const std::string& b, bool go = false);   // 定义在 r20 段
static const Tool* AgentTool(const char* id);   // 定义在绘制段；落点回执要先认得出这一路的工具名
/// 面板上念的那个产品名（providers 表）。定义在文件末尾 include 的 r31_views.inc。
/// 权益卡的回执必须与卡头同名。实测点击那一帧 g_pd.tools 还是空的（日志 tools=0），
/// 走 AgentTool 就退回采集器 id，屏幕上成了「只把 workbuddy 带到了前台」。
static std::string R31Agent(const std::string& id, int loc);
enum SetCtl { SC_NEEDS = 0, SC_AWAIT, SC_FAIL, SC_DONE, SC_SOUND, SC_NOTIFY,
              SC_TOP, SC_ROWS, SC_DND, SC_CLAIMS, SC_LAUNCH, SC_QUIT,
              SC_EDGE };   // 右缘侧边栏开／关（11-02 用户要求进设置）。追加在末尾：
                           // 前面这些序号被 Zid() 编进命中区，插中间会让旧命中区错位。
struct Hit {
    float x0, y0, x1, y1;
    int act = 0, row = 0, opt = 0;
    /// 这一颗当前是不是「开着」：开关/胶囊/分段都靠它驱动 150ms 的状态过渡（稿子的
    /// transition-colors / transition-all）。命中区是绘制那一趟登记的，状态也在那一趟给出。
    int state = 0;
    long zid = 0;
    std::string key, agent_id, native_id, label, title;
    std::string cwd;                       // 行的工作区路径：ZCode 那级落点用
    double created = 0;                    // 这条会话建出来的时刻：ZCode 落点据此说清为什么点不到
};
static std::vector<Hit> g_hits;                  // 本帧登记、下一帧消费
static std::set<std::string> g_ack;              // 「已读」：只在内存，与 Swift 的 acknowledged 同一口径
// 组号枚举在 DoAction（点入口时认是哪一组）与绘制两处都要用，定义提到这里；
// 原来只在下半部分，DoAction 够不着（第一次编译就是这么报的 G_N 未声明）。
enum { G_AWAIT, G_RUN, G_QUEUE, G_FAIL, G_DONE, G_N };
/// 面板没有滚动条（挂的是 NoScrollbar），屏幕高度就是硬上限，所以「还有 N 条」不能只是句说明：
/// 点它＝把版面换给那一组（被点名那组之外的组只留「标题＋入口」，点它们各自的入口就换过去），
/// 在同一组里连着点＝往后翻页。翻页步长取上一帧这组真摆出来的条数（g_shown）。
/// 点名那一屏顶部另有一条「返回总览」（HIT_BACKOV，row＝kFoldRow＋G_N）把 focus 清回 -1——
/// 除「那组自己清空」之外，那是回平铺的唯一一条路，所以它必须常驻屏面而不是挤不下就不画。
/// 都只在内存，与 g_ack 同一口径。
static int g_focus = -1;      // 点名要看的那一组，-1＝按稿子顺序平铺
static int g_page = 0;        // 这一组已经翻过去几条
static int g_shown[G_N];      // 上一帧每组真摆了几条（翻页步长）
// 取证口径：「收起来的条数 == 总数 − 摆出来的」这句话外部只能靠命中区表反推，而入口那条
// 的文案只有数字（两组都收 3 条时「还有 3 条」长得一样，钉坐标就分不清点的是哪一组）。
// 所以每帧把这组账写成一行诊断，配合 AGENTPING_HITS 的命中区表一起读。
static char g_fold_diag[256];
static std::map<std::string, double> g_later;    // 「稍后提醒」：会话键 → 恢复时刻（epoch 秒）
// 「看过」按「会话键 → 看过那一轮的完成时刻」记，落盘 seen.txt（一行「键<TAB>时刻」）。
// 两代教训各砍掉一种写法：只存一条时间水位线，点一条会把同批还没看的其它会话一起抹掉
// （2026-10-31 实测「一个 agent 多条待处理，点一条其余全没了」）；只存会话键，同一个会话
// 再跑完第二轮就永远不再出数（2026-11-02 实测：一条 WorkBuddy 会话 15:31 点过一次，之后
// 又跑完 9 轮，右缘灯舱一整天再没出过数）。水位线只留作升级前那批存量的起点。
static std::map<std::string, long long> g_seen;
static std::vector<std::string> g_seen_order;    // 键的首次出现顺序：压缩时按它截断

/// Tailwind 的 transition-* 默认曲线 cubic-bezier(.4,0,.2,1) + duration-150。
static const float kEaseTail[4] = { 0.4f, 0.0f, 0.2f, 1.0f };
struct Tx { float cur = 0, from = 0, target = 0; double t0 = 0, seen = 0; };
static std::map<long, Tx> g_tx;

/// 走完 0.15s 的过渡值：target 变了就从当前值重新起算，不然就是硬开硬关。
static float TxEval(long zid, float target, double now) {
    Tx& x = g_tx[zid];
    if (x.target != target) { x.from = x.cur; x.target = target; x.t0 = now; }
    x.seen = now;
    float p = (float)((now - x.t0) / 0.15);
    if (p < 0) p = 0;
    if (p > 1) p = 1;
    x.cur = x.from + (x.target - x.from) *
          CssBezier(kEaseTail[0], kEaseTail[1], kEaseTail[2], kEaseTail[3], p);
    return x.cur;
}

/// 稿子里 await 行的行框是 `hover:bg-[var(--menu-accent)]`，而 --menu-accent 在
/// meoo-styles.css:4488 是实色 #2f6fed（class 里没有 alpha 修饰），Swift 那边换成了 white/6%。
/// 这里照抄稿子：悬停就是这块菜单选中蓝。
static const ImU32 kHoverRow = IM_COL32(47, 111, 237, 255);
static const int kHoverReadBg = 66;    // 已读 hover:bg-[var(--st-await)]/26 → 26%×255＝66
static const int kHoverLaterBg = 31;   // 稍后 hover:bg-white/12 → 31
static const int kHoverLaterFg = 255;  // 稍后 hover:text-white；常态是 text-white/70 → 179
static const int kOptScaleUp = 104;    // hover:scale-[1.04]
static const int kOptScaleDown = 95;   // active:scale-95

/// 一个可点零件的编号：六语并排时同一行会出现六次，必须带上 locale 才不会串味。
/// 位宽按「act 最多 99、row 最多 9999、opt 最多 999」留：原来 act*100 与 row*1000
/// 是重叠的（act≥10 时 row=0,act=14 与 row=1,act=4 同号），只影响悬停过渡的归属，
/// 但 r20 把落点种类加到 19 个，重叠面变大，这里一次拉宽。
static long Zid(int loc, int row, int act, int opt) {
    return (long)loc * 1000000000L + (long)row * 100000L + (long)act * 1000L + (long)opt;
}
/// 反解 locale：DoAction 里那两处要用它挑文案，位宽跟着 Zid 一起改，别再各写一遍除数。
static int LocOfZid(long zid) { return (int)(zid / 1000000000L) % kLocales; }
/// 设置屏的零件没有 UIRow（一行开关不对应任何会话），所以命中区另走这条：身份字段留空，
/// 只带 label 供 AGENTPING_CLICK 按名字钉。
static void AddHit(std::vector<Hit>& v, float x0, float y0, float x1, float y1,
                   int act, int row, int opt, int loc, const std::string& label, int state) {
    Hit h;
    h.x0 = x0; h.y0 = y0; h.x1 = x1; h.y1 = y1;
    h.act = act; h.row = row; h.opt = opt; h.state = state;
    h.zid = Zid(loc, row, act, opt);
    h.label = label;
    v.push_back(h);
}
static void AddHit(std::vector<Hit>& v, float x0, float y0, float x1, float y1,
                   int act, int row, int opt, const UIRow& r, int loc, const std::string& label) {
    Hit h;
    h.x0 = x0; h.y0 = y0; h.x1 = x1; h.y1 = y1;
    h.act = act; h.row = row; h.opt = opt;
    h.zid = Zid(loc, row, act, opt);
    h.key = r.key; h.agent_id = r.agent_id; h.native_id = r.native_id; h.title = r.title;
    h.cwd = r.cwd;
    h.created = r.created;
    h.label = label;
    v.push_back(h);
}
/// 过渡的当前值（不改动目标）：绘制那一趟只读，目标由输入那一趟按上帧的命中区算。
static float TxPeek(long zid) {
    auto it = g_tx.find(zid);
    return it == g_tx.end() ? 0.0f : it->second.cur;
}
/// 命中区刚出现（切屏、重扫后新增的行）时 g_tx 里还没有这条过渡，TxPeek 回 0 ——
/// 那会让一颗本来就开着的开关入场时从「关」补一段动画，看着像刚被谁点开。给它当前真值。
static float TxPeekNew(long zid, float fresh) {
    auto it = g_tx.find(zid);
    return it == g_tx.end() ? fresh : it->second.cur;
}
/// 过渡的**目标**（0/1）：稿子里有些属性不参与 transition —— 竖轨的 group-hover:opacity-0
/// 那颗 span 只有 pointer-events/absolute/w/rounded，没有 transition-*，行一悬停它就当帧消失。
/// 拿 cur 会跟着行的 150ms 底色一起淡，那是我给一个「瞬时开关」凭空加的过渡。
static bool TxOn(long zid) {
    auto it = g_tx.find(zid);
    return it != g_tx.end() && it->second.target > 0.5f;
}

static bool Inside(const Hit& h, const ImVec2& p) {
    return p.x >= h.x0 && p.x < h.x1 && p.y >= h.y0 && p.y < h.y1;
}

// ─────────────────────────────────────────────────────────────────────────────
// 设置屏（r14/settings.html 那一屏，DOM 由稿子组件 SettingsPopover.tsx 在 Node 里跑出来）。
// 五个原子各对应稿子里一节 DOM，class 逐条抄在上面的几何常量里：
//   toolRow = :38 的采集器 <li>（20px 头像 + truncate 名字 + 右侧那颗图标按钮）
//   chipRow = :82 的「需要提醒的状态」一排胶囊        toggle = :146/:148/:149 的开关行
//   segRow  = :99 的 3/5/8 分段                      tile   = :113 的「数据源」网格
// 两处方向相反的动作，都记在这里：
// ① 稿子那些开关是 React 的本地 state，刷新就回默认档 —— 这里每一颗都真写进
//    ap::AlertCfg 并落盘（settings.txt），下一轮重扫、下一次重启都按屏幕上亮着的那样生效。
// ② 稿子里我们没有对应通路的东西一律不画：自定义工具名 + 色卡 + 「添加」、「模拟断开连接」、
//    「模拟事件流」、「插件上报 · 未启用」、「Webhook · 未启用」。摆上去就是一格假的。
//    代价是这屏比稿子少四处表面，且「数据源」从三列变成两列。
// ─────────────────────────────────────────────────────────────────────────────
static const int kNavRow = 90;    // 屏头那两颗导航胶囊占的 row 位：不挤 SetCtl 的 0..7，Zid 才不撞号
static const int kFoldRow = 80;   // 「还有 N 条」占 80..84（一组一颗），85＝返回总览，与 kNavRow=90 错开

struct SecBox { float x0, y0, x1, y1; };   // 一节「rounded-xl border bg-surface-1 p-3」占的方框

/// 卡框 + 节底，全部提交到 background 层（它在所有窗口之前合成，所以末尾补画也盖不住字）。
/// 叠的顺序是「卡底 → 每一节的底与边 → 卡描边」；反过来节底会把卡边抹掉。
static void CardFrame(float x, float y, float w, float h, const std::vector<SecBox>* secs = nullptr) {
    ImDrawList* bg = ImGui::GetBackgroundDrawList();
    bg->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), kBg, kCardR);
    if (secs)
        for (const auto& s : *secs) {
            bg->AddRectFilled(ImVec2(s.x0, s.y0), ImVec2(s.x1, s.y1), kSurface1, kSecR);
            bg->AddRect(ImVec2(s.x0 + 0.5f, s.y0 + 0.5f), ImVec2(s.x1 - 0.5f, s.y1 - 0.5f),
                        kHair, kSecR, 0, 1.0f);
        }
    bg->AddRect(ImVec2(x + 0.5f, y + 0.5f), ImVec2(x + w - 0.5f, y + h - 0.5f), kHair, kCardR, 0, 1.0f);
}

/// 一行里 items-center 的落笔点：先把 CSS 行框（lineH）在行高（rowH）里居中，再把字在行框里居中。
/// 直接 TextTop(y, rowH) 等于把「行框高」当成「字形高」，差出来是 0.4~1.6pt 的下坠。
static float CellTop(float y, float rowH, float lineH, int tier, int loc) {
    return TextTop(y + (rowH - lineH) * 0.5f, lineH, tier, loc);
}

/// 稿子分段控件里「未选中」那一档（SettingsPopover.tsx:101：rounded px-2 py-0.5 text-[11px]
/// border border-hairline text-muted-foreground hover:text-foreground）。
/// 切屏那两颗胶囊（pin 屏的「设置」、设置屏的「返回」）在稿子里不存在——稿子靠页面外层 nav 切屏，
/// 这块面板没有外层。但也不许凭空造样式，所以复用这一档现成的配方：同圆角、同边色、同字号与同 hover 变色。
static float GhostPillW(const char* key, int loc) {
    return 2 * 8.0f + 2 * 1.0f + TextWidth(T(key, loc), loc, T_SEG);
}
static void GhostPill(ImDrawList* dl, float x, float y, float w, int loc, const char* key, long z) {
    dl->AddRect(ImVec2(x + 0.5f, y + 0.5f), ImVec2(x + w - 0.5f, y + kSegH - 0.5f), kHair, 4.0f, 0, 1.0f);
    DrawTextRun(dl, x + 9.0f, CellTop(y, kSegH, kSegLine, T_SEG, loc), T(key, loc), loc,
                MixA(kMutedFg, kFg, TxPeek(z)), T_SEG);
}

/// 点设置屏的一颗：改内存 → 落盘 → 要现场生效的立刻生效。
/// 落盘失败必须喊出来：屏幕上亮着、盘上没改，重启就回旧档，那是最难查的一种分叉。
static void FlipSet(int ctl, int opt) {
    const char* key = "";
    bool b = false;                       // 「屏上那一颗」改完是不是亮着
    if (ctl == SC_LAUNCH) {
        // 登录时启动：真源是登录项文件，不在 settings.txt 里。点一下＝写/删那个文件，
        // 亮灭按写完之后的文件存在性重新读，不按我们「以为成功了」的返回值。
        const bool was = ap_autostart_get(nullptr, 0) == 1;
        char why[512] = {0};
        const int rc = ap_autostart_set(was ? 0 : 1, why, (int)sizeof why);
        const bool now = ap_autostart_get(nullptr, 0) == 1;
        printf("[设置] %s ＝ %s｜%s\n", T("set_launch", 0), now ? "开" : "关",
               (rc == 0 ? std::string("已生效：") + why
                        : std::string("没改成：") + (why[0] ? why : "原因未回")).c_str());
        fflush(stdout);
        return;
    }
    switch (ctl) {
        case SC_NEEDS:  g_cfg.needs_user = !g_cfg.needs_user; b = g_cfg.needs_user; key = "needs_you"; break;
        case SC_AWAIT:  g_cfg.await_perm = !g_cfg.await_perm; b = g_cfg.await_perm; key = "await_confirm"; break;
        case SC_FAIL:   g_cfg.failed     = !g_cfg.failed;     b = g_cfg.failed;     key = "failed"; break;
        case SC_DONE:   g_cfg.done       = !g_cfg.done;       b = g_cfg.done;       key = "st_done"; break;
        case SC_SOUND:  g_cfg.sound      = !g_cfg.sound;      b = g_cfg.sound;      key = "sound"; break;
        // 屏上那颗叫「系统通知」，账上那项叫 dnd（免打扰）：同一件事的两个方向，所以这里必须取反。
        // 日志把两边都念出来，对账时才不会把「一个开一个关」误读成 bug。
        case SC_NOTIFY: g_cfg.dnd        = !g_cfg.dnd;        b = !g_cfg.dnd;       key = "sys_notify"; break;
        case SC_DND:    g_cfg.dnd        = !g_cfg.dnd;        b = g_cfg.dnd;        key = "set_dnd"; break;
        // 「权益到账」不看会话，只看各家磁盘上的领取读数；关掉期间不记账（见 select_claim_alerts）。
        case SC_CLAIMS: g_cfg.claims     = !g_cfg.claims;     b = g_cfg.claims;     key = "set_claim"; break;
        case SC_TOP:    g_cfg.on_top     = !g_cfg.on_top;      b = g_cfg.on_top;    key = "on_top"; break;
        case SC_EDGE:   g_cfg.edge_dock  = !g_cfg.edge_dock;   b = g_cfg.edge_dock; key = "edge_dock"; break;
        case SC_ROWS:   g_cfg.max_rows   = opt;               b = true;             key = "max_rows"; break;
        case SC_QUIT:   // 设置屏底部「退出」：走窗口正常关闭（扫描线程在 join 里收）
            if (g_win) glfwSetWindowShouldClose(g_win, GLFW_TRUE);
            return;
        default: return;
    }
    if (ctl == SC_SOUND && b) {   // 翻到开：当场播一声测试音，不用等下一次提醒才知道生效
        char why[160];
        ap_sound_test(why, (int)sizeof why);
        printf("[设置] %s\n", why);
        fflush(stdout);
    }
    {   // 每次翻转都给一行明确回执：开关两态在暗主题下不够分（2026-10-28 用户实测「点不动」）
        Toast(std::string(T(key, g_loc)) + (b ? "  已开启" : "  已关闭"), "");
    }
    char val[64];
    if (ctl == SC_ROWS)      snprintf(val, sizeof val, "%d 条", g_cfg.max_rows);
    else if (ctl == SC_NOTIFY) snprintf(val, sizeof val, "%s（账上 dnd＝%d）", b ? "开" : "关", g_cfg.dnd ? 1 : 0);
    else                     snprintf(val, sizeof val, "%s", b ? "开" : "关");
    std::string err;
    const bool wrote = ap::save_alert_cfg(g_cfg, &err);
    printf("[设置] %s ＝ %s｜%s\n", T(key, 0), val,
           wrote ? "已落盘" : (std::string("落盘失败：") + (err.empty() ? "原因未回" : err)).c_str());
    fflush(stdout);
    if (ctl == SC_TOP && g_win) {
        // 「常驻置顶」不是画出来的：GLFW 的 FLOATING 在 Cocoa 落到 NSFloatingWindowLevel，
        // 在 X11 落到 _NET_WM_STATE_ABOVE。生效与否由 sb_float_window() 直接向系统要窗口层级——
        // 那是可反驳的读数，不是我们在日志里自己说「我置顶了」。
        glfwSetWindowAttrib(g_win, GLFW_FLOATING, g_cfg.on_top ? GLFW_TRUE : GLFW_FALSE);
        sb_float_window(g_winMode != WIN_EDGE);
    }
    if (ctl == SC_ROWS) g_relayout = true;      // 每组条数变了，卡高跟着变
    if (ctl == SC_EDGE) {
        // 关掉的当场就要从右缘消失，不许等下一次收面板才生效：那条舱是常驻物，
        // 还留在屏幕上就等于设置没落地。置 dirty，主循环下一帧重挑形态（→ 收着）。
        g_edgeOff = !g_cfg.edge_dock;
        g_modeDirty = true;
    }
}

/// 画设置屏，返回内容底部 y。每一节先按同一套算法量一遍高度（measure-then-draw，
/// 与 DrawSessionRow 同口径）：够摆才真画并登记命中区，摆不下的整节收进末行那条读数。
static float drawSettings(ImDrawList* dl, float L, float R, float maxBot, int loc, float cy,
                          std::vector<SecBox>* secs) {
    const float ix0 = L + 13.0f, ix1 = R - 13.0f;      // 节框是 border-box：1px 边在宽内，内容再进 1 + p-3
    const float track = kTierPx[T_MLBL] * 0.16f;       // 节头那条 tracking-[0.16em]（脚注没有，别顺手加）

    // ── 屏头：标题在左、返回在右（与 pin 屏那侧的「设置」同一个角）──────────────
    {
        const long z = Zid(loc, kNavRow, HIT_BACK, 0);
        const float pw = GhostPillW("back", loc);
        DrawTextRun(dl, L, CellTop(cy, kSegH, kHead10Line, T_MLBL, loc), UpAscii(T("set_title", loc)),
                    loc, kStIdle, T_MLBL, track);
        GhostPill(dl, R - pw, cy, pw, loc, "back", z);
        AddHit(g_hits, R - pw, cy, R, cy + kSegH, HIT_BACK, kNavRow, 0, loc, T("back", loc), 0);
        cy += kSegH + kSectionGap;
    }

    // ── 采集器行：右那一格在稿子里是「模拟断开连接」的图标按钮。采集器是编译进去的，
    //    断开这条路不存在，所以同一格换成有真数据源的读数：本机没有／读不到／今天没活动，
    //    三者都不占的就是今天该采集器真摆出来的会话数。判据与 pin 屏底部那两行同源（RebuildPanel）。
    auto toolRow = [&](float y, const Tool& t, bool d) -> float {
        if (d) {
            dl->AddRectFilled(ImVec2(ix0, y), ImVec2(ix1, y + kToolLiH), kSurface2, 8.0f);
            dl->AddRect(ImVec2(ix0 + 0.5f, y + 0.5f), ImVec2(ix1 - 0.5f, y + kToolLiH - 0.5f),
                        Over(kSurface2, kHair), 8.0f, 0, 1.0f);
            const float acx = ix0 + 1.0f + 8.0f + 10.0f, acy = y + kToolLiH * 0.5f;
            GradCircle(dl, ImVec2(acx, acy), 10.0f, WithA(t.hue, 66), WithA(t.hue, 20), WithA(t.hue, 140));
            DrawTextRun(dl, acx - TextWidth(t.initial, loc, T_GLYPH9) * 0.5f,
                        TextMid(acy, T_GLYPH9, loc), t.initial, loc, t.hue, T_GLYPH9);
            std::string rs;
            ImU32 rc = kStIdle;
            if (!t.available)        rs = T("absent", loc);
            else if (t.unreadable) { rs = T("unreadable", loc); rc = WithA(kStFail, 210); }
            else if (t.quiet)        rs = T("quiet_agents", loc);
            else { char nb[64]; snprintf(nb, sizeof nb, "%s · %d", T("sessions_today", loc), t.rows); rs = nb; }
            const float rw = TextWidth(rs, loc, T_MLBL);
            const float nx = ix0 + 1.0f + 8.0f + 20.0f + 8.0f;
            const float rx = ix1 - 1.0f - 8.0f - rw;
            DrawTextRun(dl, nx, CellTop(y, kToolLiH, kToolNameLine, T_TOOL, loc),
                        ClipToWidth(t.name, rx - 8.0f - nx, loc, T_TOOL), loc, kFg, T_TOOL);
            DrawTextRun(dl, rx, CellTop(y, kToolLiH, kHead10Line, T_MLBL, loc), rs, loc, rc, T_MLBL);
        }
        return kToolLiH;
    };

    // 四档状态：屏上的名目与 alert.cpp 的字段一一对应，顺序就是 SetCtl 的顺序。
    const int kChipCtl[4] = {SC_NEEDS, SC_AWAIT, SC_FAIL, SC_DONE};
    const char* kChipKey[4] = {"needs_you", "await_confirm", "failed", "st_done"};
    auto chipOn = [&](int ctl) {
        switch (ctl) {
            case SC_NEEDS: return g_cfg.needs_user;
            case SC_AWAIT: return g_cfg.await_perm;
            case SC_FAIL:  return g_cfg.failed;
            default:       return g_cfg.done;
        }
    };
    // 「需要提醒的状态」那一排：稿子是 <div class="mono flex gap-1"> 里三颗 span，
    // `rounded px-1.5 py-0.5 text-[10px]`，亮着的＝bg-st-await/14 + text-st-await，灭的＝border-hairline + text-st-idle。
    // 两条实测细节照抄：① 未选中那颗多了 1px 边，但父 flex 默认 align-items:stretch 把两颗一起
    // 拉到 21 高，于是文字起笔差 1pt（亮 +2、灭 +3）；② 亮着的四档共用同一支琥珀色，不是一档一色。
    // 唯一一处「加东西」：稿子里它们是点不动的 span，这里必须是能改档的按钮，
    // 并把稿子里没有的「等你回复」补成第一档（should_alert 早就认这一档，屏上却没有）。
    auto chipRow = [&](float y, bool d) -> float {
        const float labW = TextWidth(T("alert_states", loc), loc, T_LABEL);
        float cw[4], rowW = 0;
        for (int i = 0; i < 4; i++) {
            cw[i] = 2 * 6.0f + TextWidth(T(kChipKey[i], loc), loc, T_MLBL)
                  + (chipOn(kChipCtl[i]) ? 0.0f : 2.0f);
            rowW += cw[i];
        }
        rowW += 3 * 4.0f;                                     // flex gap-1 ＝ 4
        const bool wrap = ix0 + labW + 8.0f + rowW > ix1;      // 稿子靠 #win{overflow:hidden} 截掉，我们不截
        const float rowH = wrap ? kLabelLine + kSecRowGap + kChipH : std::max(kLabelLine, kChipH);
        if (d) {
            // 换行时标签占第一行，必须顶到 y；只有单行才按 items-center 与胶囊互居。
            const float labTop = wrap ? TextTop(y, kLabelLine, T_LABEL, loc)
                                      : CellTop(y, rowH, kLabelLine, T_LABEL, loc);
            DrawTextRun(dl, ix0, labTop,
                        ClipToWidth(T("alert_states", loc), ix1 - ix0, loc, T_LABEL), loc, kMutedFg, T_LABEL);
            float cx = wrap ? ix0 : ix1 - rowW;
            const float chy = wrap ? y + kLabelLine + kSecRowGap : y;
            for (int i = 0; i < 4; i++) {
                const int ctl = kChipCtl[i];
                const bool on = chipOn(ctl);
                const ImU32 fill = on ? Over(kSurface1, WithA(kStAwait, 36)) : kSurface1;   // /14 ＝ 36/255
                if (fill != kSurface1)
                    dl->AddRectFilled(ImVec2(cx, chy), ImVec2(cx + cw[i], chy + kChipH), fill, 4.0f);
                if (!on)
                    dl->AddRect(ImVec2(cx + 0.5f, chy + 0.5f), ImVec2(cx + cw[i] - 0.5f, chy + kChipH - 0.5f),
                                Over(kSurface1, kHair), 4.0f, 0, 1.0f);
                DrawTextRun(dl, cx + 6.0f, TextTop(chy + (on ? 2.0f : 3.0f), kHead10Line, T_MLBL, loc),
                            T(kChipKey[i], loc), loc,
                            on ? kStAwait : MixA(kStIdle, kFg, TxPeek(Zid(loc, ctl, HIT_SET, 0))), T_MLBL);
                AddHit(g_hits, cx, chy, cx + cw[i], chy + kChipH, HIT_SET, ctl, 0, loc,
                       T(kChipKey[i], 0), on ? 1 : 0);
                cx += cw[i] + 4.0f;
            }
        }
        return rowH;
    };
    // 开关行：整行 <button>（label 与轨在同一个 button 里，点哪儿都算）＋ 18×32 轨 ＋ 12px knob。
    // knob 的 left 是 2（关）／16（开），相对 padding box，所以圆心＝轨左 +3+6 / +17+6。
    auto toggle = [&](float y, int ctl, const char* key, bool on, bool d) -> float {
        const float tx = ix1 - kToggleW;
        if (d) {
            const ImU32 f_off = kSurface2, f_on = Over(kSurface1, WithA(kPrimary, 64));   // bg-primary/25
            const float k = TxPeekNew(Zid(loc, ctl, HIT_SET, 0) | (1L << 41), on ? 1.0f : 0.0f);
            dl->AddRectFilled(ImVec2(tx, y), ImVec2(tx + kToggleW, y + kToggleH), MixA(f_off, f_on, k),
                              kToggleH * 0.5f);
            dl->AddRect(ImVec2(tx + 0.5f, y + 0.5f), ImVec2(tx + kToggleW - 0.5f, y + kToggleH - 0.5f),
                        MixA(Over(f_off, kHair), Over(f_on, WithA(kPrimary, 128)), k),        // border-primary/50
                        kToggleH * 0.5f, 0, 1.0f);
            dl->AddCircleFilled(ImVec2(tx + 9.0f + 14.0f * k, y + kToggleH * 0.5f),
                                kKnobD * 0.5f, MixA(kStIdle, kPrimary, k));
            DrawTextRun(dl, ix0, CellTop(y, kToggleH, kLabelLine, T_LABEL, loc),
                        ClipToWidth(T(key, loc), tx - 8.0f - ix0, loc, T_LABEL), loc, kMutedFg, T_LABEL);
            AddHit(g_hits, ix0, y, ix1, y + kToggleH, HIT_SET, ctl, 0, loc, T(key, 0), on ? 1 : 0);
        }
        return kToggleH;
    };
    // 3/5/8 分段：选中那颗 bg-primary + 反色字、没有边；未选中有 1px 边。于是亮着的比灭的窄 2、
    // 文字起笔 +2 vs +3。几何按当前档硬切（稿子只写了 transition-colors，宽度和边的有无都不在
    // 过渡名单里），只有背景色与字色插那 150ms。
    auto segRow = [&](float y, int ctl, const char* key, const int* vals, int n, int cur, bool d) -> float {
        float bw[4], rowW = 0;
        char nb[8];
        for (int i = 0; i < n; i++) {
            snprintf(nb, sizeof nb, "%d", vals[i]);
            bw[i] = 2 * 8.0f + TextWidth(nb, loc, T_SEG) + (vals[i] == cur ? 0.0f : 2.0f);
            rowW += bw[i];
        }
        rowW += (n - 1) * 4.0f;
        const float labW = TextWidth(T(key, loc), loc, T_LABEL);
        const bool wrap = ix0 + labW + 8.0f + rowW > ix1;
        const float rowH = wrap ? kLabelLine + kSecRowGap + kSegH : std::max(kLabelLine, kSegH);
        if (d) {
            // 同 chipRow：换行时标签顶到 y，单行才与分段按钮互居。
            const float labTop = wrap ? TextTop(y, kLabelLine, T_LABEL, loc)
                                      : CellTop(y, rowH, kLabelLine, T_LABEL, loc);
            DrawTextRun(dl, ix0, labTop,
                        ClipToWidth(T(key, loc), ix1 - ix0, loc, T_LABEL), loc, kMutedFg, T_LABEL);
            float cx = wrap ? ix0 : ix1 - rowW;
            const float by = wrap ? y + kLabelLine + kSecRowGap : y;
            for (int i = 0; i < n; i++) {
                const bool on = vals[i] == cur;
                snprintf(nb, sizeof nb, "%d", vals[i]);
                const long z = Zid(loc, ctl, HIT_SET, vals[i]);
                const float k = TxPeekNew(z | (1L << 41), on ? 1.0f : 0.0f);
                dl->AddRectFilled(ImVec2(cx, by), ImVec2(cx + bw[i], by + kSegH),
                                  MixA(kSurface1, kPrimary, k), 4.0f);
                if (!on)
                    dl->AddRect(ImVec2(cx + 0.5f, by + 0.5f), ImVec2(cx + bw[i] - 0.5f, by + kSegH - 0.5f),
                                Over(kSurface1, kHair), 4.0f, 0, 1.0f);
                DrawTextRun(dl, cx + 9.0f, TextTop(by + (on ? 2.0f : 3.0f), kSegLine, T_SEG, loc),
                            nb, loc, MixA(MixA(kMutedFg, kFg, TxPeek(z)), kPrimaryFg, k), T_SEG);
                AddHit(g_hits, cx, by, cx + bw[i], by + kSegH, HIT_SET, ctl, vals[i], loc, nb, on ? 1 : 0);
                cx += bw[i] + 4.0f;
            }
        }
        return rowH;
    };
    // 「数据源」那一格：稿子是 grid-cols-3，三格里只有一格本机真有通路。
    // 另两格（插件上报／Webhook）没有实现，按空态门整格不画，所以这里只剩两格、改成 2 列铺满
    // ——列数是我改的，格内的配方（10px leading-tight 居中 + px-1.5 py-1.5 + rounded-md）没改。
    auto tile = [&](float x, float y, float w, const char* key, bool on, bool d) {
        if (d) {
            const ImU32 fill = on ? Over(kSurface1, WithA(kPrimary, 26)) : kSurface1;      // bg-primary/10
            dl->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + kTileH), fill, 6.0f);
            dl->AddRect(ImVec2(x + 0.5f, y + 0.5f), ImVec2(x + w - 0.5f, y + kTileH - 0.5f),
                        on ? Over(fill, WithA(kPrimary, 115)) : Over(kSurface1, kHair),       // border-primary/45
                        6.0f, 0, 1.0f);
            const std::string s = ClipToWidth(T(key, loc), w - 12.0f - 2.0f, loc, T_MLBL);
            DrawTextRun(dl, x + (w - TextWidth(s, loc, T_MLBL)) * 0.5f,
                        TextTop(y + 7.0f, kTileLine, T_MLBL, loc), s, loc, on ? kPrimary : kStIdle, T_MLBL);
        }
    };

    const int kSegVals[3] = {3, 5, 8};
    auto head = [&](float& iy, const char* key, bool d) {
        if (d) DrawTextRun(dl, ix0, TextTop(iy, kHead10Line, T_MLBL, loc), UpAscii(T(key, loc)),
                           loc, kStIdle, T_MLBL, track);
        iy += kHead10Line + kSecHeadGap;
    };
    auto foot = [&](float& iy, const char* key, bool d) {
        iy += kSecHeadGap;                                    // 稿子里脚注是 mt-2
        if (d) DrawTextRun(dl, ix0, TextTop(iy, kNoteLine, T_MLBL, loc),
                           ClipToWidth(T(key, loc), ix1 - ix0, loc, T_MLBL), loc, kStIdle, T_MLBL);
        iy += kNoteLine;
    };
    auto box = [&](float y, float iy, bool d) {
        const float h = iy - y + kSecPad + 1.0f;              // 内容高 + p-3 + 上下两条 1px 边
        if (d) secs->push_back({L, y, R, y + h});
        return h;
    };

    auto secTools = [&](float y, bool d) -> float {
        float iy = y + 1.0f + kSecPad;
        head(iy, "sec_tools", d);
        for (size_t i = 0; i < g_pd.tools.size(); i++) {
            if (i) iy += kSecRowGap;                          // space-y-1.5
            iy += toolRow(iy, g_pd.tools[i], d);
        }
        foot(iy, "note_tools", d);
        return box(y, iy, d);
    };
    auto secAlerts = [&](float y, bool d) -> float {
        float iy = y + 1.0f + kSecPad;
        head(iy, "sec_alerts", d);
        iy += chipRow(iy, d) + kSecRowGap;
        iy += toggle(iy, SC_SOUND, "sound", g_cfg.sound, d) + kSecRowGap;
        iy += toggle(iy, SC_NOTIFY, "sys_notify", !g_cfg.dnd, d);
        foot(iy, "note_snooze", d);
        return box(y, iy, d);
    };
    auto secWindow = [&](float y, bool d) -> float {
        float iy = y + 1.0f + kSecPad;
        head(iy, "sec_window", d);
        iy += toggle(iy, SC_TOP, "on_top", g_cfg.on_top, d) + kSecRowGap;
        iy += segRow(iy, SC_ROWS, "max_rows", kSegVals, 3, g_cfg.max_rows, d);
        return box(y, iy, d);
    };
    auto secSources = [&](float y, bool d) -> float {
        float iy = y + 1.0f + kSecPad;
        head(iy, "sec_sources", d);
        const float gap = 4.0f, tw = (ix1 - ix0 - gap) / 2.0f;   // 两列 gap-1
        tile(ix0, iy, tw, "src_scan", true, d);                  // 本地日志扫描：这一屏活着就是它在供数
        tile(ix0 + tw + gap, iy, tw, "src_hook", g_pd.hook_live > 0, d);
        iy += kTileH;
        return box(y, iy, d);
    };
    auto sec = [&](int i, float y, bool d) -> float {
        if (i == 0) return secTools(y, d);
        if (i == 1) return secAlerts(y, d);
        if (i == 2) return secWindow(y, d);
        return secSources(y, d);
    };

    // 「还有 N 组」那一行排在循环之外，不受 maxBot 约束：不预先给它留落点，
    // 越界就会从「少摆一组」变成「提示行自己画到窗口外」。留不留取决于到底有没有组摆不下，
    // 所以先纯量一趟定这个_bool，再按预留后的预算真正摆；第二趟只会更少摆，不会反过来。
    const float kMoreSecH = kSectionGap + kNoteLine;
    {
        float ty = cy; int tskip = 0;
        for (int i = 0; i < 4; i++) {
            const float h = sec(i, ty, false);
            if (!tskip && ty + h <= maxBot) { if (i) ty += kSectionGap; ty += h; }
            else tskip++;
        }
        if (tskip) maxBot -= kMoreSecH;
    }
    int skip = 0;
    for (int i = 0; i < 4; i++) {
        const float h = sec(i, cy, false);
        if (!skip && cy + h <= maxBot) {
            if (i) cy += kSectionGap;                           // space-y-3
            sec(i, cy, true);
            cy += h;
        } else skip++;
    }
    if (skip) {
        char buf[128];
        snprintf(buf, sizeof buf, T("more_sec", loc), skip);
        cy += kSectionGap;
        DrawTextRun(dl, ix0, TextTop(cy, kNoteLine, T_MLBL, loc), buf, loc, kStIdle, T_MLBL);
        cy += kNoteLine;
    }
    return cy;
}

// ── 动作层 ───────────────────────────────────────────────────────────────────
// 稿子给的语义只有两条能诚实兑现：
//   已读   → 本进程记住这一行不再催（呼吸环、选项行、已读按钮一起收起，引用块留着）；
//   稍后   → 20 分钟后自动恢复（settings.html:「20 分钟后恢复」）。
// 选项那颗不能「把答案提交回去」：agent-ping-hook.sh 只是 cat 一份副本就 exit 0，
// 通路是单向的（hook 的退出码会被 CLI 当成放行/拦截信号，我们永远得说「我什么都没干」）。
// 所以点选项＝文案进剪贴板 + 跳到那会话，两件事都在稿子的文案里写明白了。
static const char* ActName(int act) {
    switch (act) {
        case HIT_OPEN:     return "整行";
        case HIT_READ:     return "已读";
        case HIT_LATER:    return "稍后提醒";
        case HIT_SET:      return "设置项";
        case HIT_SETTINGS: return "设置";
        case HIT_BACK:     return "返回";
        case HIT_MORE:     return "展开";
        case HIT_BACKOV:   return "收起";
        case HIT_OPTION:   return "选项";
        case HIT_NAVHIST:  return "历史";
        case HIT_NAVSETUP: return "接线";
        case HIT_HOOKINST: return "写入接线";
        case HIT_JUMP:     return "跳转会话";
        case HIT_AXGO:     return "去系统设置";
        case HIT_BANNER:   return "横幅·券";
        case HIT_BANNERCLOSE: return "横幅·关掉";
        case HIT_CLAIMREFRESH: return "权益·刷新";
        case HIT_CLAIMCARD:    return "权益·卡";
        case HIT_EXPORTMD:     return "导出摘要";
        case HIT_TASKRELAY:    return "任务接力";
        case HIT_USEG:         return "用量时段";
        case HIT_USEGUNIT:     return "柱图量纲";
        case HIT_USEGROW:      return "账本行展开";
        case HIT_MSORT:        return "模型排序";
        case HIT_MEXP:         return "模型行展开";
        case HIT_COPY:     return "复制选项";
        case HIT_HISTMORE: return "历史翻页";
        case HIT_LANG:     return "语言";
        case HIT_SKIP:     return "跳过接线";
        case HIT_TABOV:    return "标签·总览";
        case HIT_COPYTEXT: return "复制脚本";
        case HIT_R31BACK:  return "返回";
        case HIT_SRC:      return "来源";
        case HIT_TAB31:    return "标签";
        case HIT_INFO31:   return "详情";
        case HIT_RAILNEXT: return "导轨箭头";
        case HIT_TOOLS31:  return "全部工具";
        case HIT_ACCOUNT31:return "账户";
        case HIT_MODELSTOG:return "按模型";
        case HIT_SEARCHTOG:return "搜索";
        case HIT_CLEARQ:   return "清除搜索";
        case HIT_GEAR:     return "设置";
        case HIT_EXPLAIN:  return "轮次说明";
        case HIT_ACCTSESS: return "账户会话";
        case HIT_PICKTOOL: return "选工具";
        case HIT_SEARCHFIELD: return "输入框";
        case HIT_SHOWALL31: return "查看全部会话";
        case HIT_HISTORY31: return "今日完成";
        case HIT_SUBTOG:   return "子对话";
        case HIT_H31MORE: return "加载更多";
        case HIT_QUEUEALL: return "展开队列";
        default:           return "未命名";
    }
}

/// 那一跳真落到了哪一层。面板据此写回执，也据此决定收不收面板：
/// 只有落到「那一条对话」才把面板藏起来——藏面板会把要解释的话一起藏掉，
/// 而 2026-10-29 那次就是因为没解释：用户只看见 Finder 开在 ~/.qoder/projects，
/// 以为这个产品压根不会跳会话。
enum LandLevel { L_SESS = 0,   // 精确到那一条对话（托盘点中 / 侧栏点中 / deep link 被接住）
                 L_TRAY,       // 托盘这一轮只露最近那 12 条，没列它（Qoder 实测）
                 L_MISS,       // 客户端里试过了但没落到这一条：侧栏这一列没它、窗口没建起来、
                               // 或点下去主区没换（ZCode 实测，10-29 逐条读过）
                 L_NEWRUN,     // 这条比 ZCode 本次启动还晚：它这次的侧栏列表里根本没有它（10-29 实测）。
                               // 单独立一档，因为 land_miss 那句「对着标题在列表里找」在这里是死路——
                               // 列表里不会有它，翻页也翻不出来。
                 L_WAKE,       // ZCode 原本一扇窗口都没有，这一跳只替它把窗口要了回来：
                               // 界面还要几秒才长出来（实测窗口 3 秒、树更晚），这一档不算落到会话，
                               // 也不许走阶梯凑数
                 L_APP,        // 只把客户端唤到前台，没到具体会话
                 L_DIR,        // 落到记录目录
                 L_AX,         // 挡在辅助功能授权前面——这一格只能他自己拨
                 L_OCLI,       // opencode：会话活在终端里（恒 CLI），落点＝resume 命令进剪贴板。
                               // 唤桌面客户端等于打开另一种形态，不是回到这条会话（2026-11-12 用户实测纠偏）
                 L_TERM,       // 纯 CLI（claude/pi）：不在跑 → iTerm2›Terminal 新窗口 resume，
                               // 真正回到那一条会话（2026-11-12 用户拍板：不许只开记录目录）
                 L_TERMLIVE,   // 同为 CLI 但这条正在终端里跑 → 只切终端前台，不新开
                 L_NONE };     // 一层都没落上
struct Landing { int level = L_NONE; std::string why; };   // why＝平台原话，只进日志

static const char* LandName(int lv) {
    switch (lv) {
        case L_SESS: return "会话级";
        case L_TRAY: return "托盘没列";
        case L_MISS: return "客户端没点中";
        case L_NEWRUN: return "比本次启动晚";
        case L_WAKE: return "窗口在开";
        case L_APP:  return "只到 App";
        case L_DIR:  return "记录目录";
        case L_AX:   return "缺辅助功能";
        case L_OCLI: return "resume 已复制";
        case L_TERM: return "终端续会话";
        case L_TERMLIVE: return "切终端前台";
        default:     return "落空";
    }
}

/// 收面板：这块浮层是 topmost，跳过去的窗口会被我们自己盖住（Swift 那边 dismiss() 同一件事）。
/// macOS 只改意图、标脏，真收窗由 ApplyWindowMode 一处做：同一块窗口还要在「面板 / 横幅 /
/// 右缘手柄」之间换尺寸与位置，两处各自 hide/show 会互相打架（实测会横一帧竖一帧）。
static void HidePanel() {
    if (g_panelVisible) {
        g_panelVisible = false;
        g_modeDirty = true;
        ap_field_hide();       // 面板收起，原生输入框跟着摘；重开重聚焦
        g_r31_focus = 0;
#ifndef __APPLE__
        if (g_win) glfwHideWindow(g_win);
#endif
    }
}

/// 展面板，与 HidePanel 对称。点横幅那条路进来时面板本来就是藏着的，
/// 而没落到具体会话时要在屏上说一句话——面板还藏着，回执等于没写。
static void ShowPanel() {
    if (!g_panelVisible) {
        g_panelVisible = true;
        g_modeDirty = true;
        g_relayout = true;
#ifndef __APPLE__
        if (g_win) glfwShowWindow(g_win);
#endif
    }
}

/// 跳到那会话。先用会话级那把钥匙（Qoder＝按名字点它自己托盘里的条目，ZCode＝按名字点侧栏
/// 任务列表里的行），没开成才走 ap_open3 的三层阶梯；两条 reason 各用各的缓冲区。
/// 上一版复用同一个 why，ap_open 一把盖掉了「未授权辅助功能」那句，屏幕上就只剩「打开了文件夹」。
static const UIRow* RowByKey(const std::string& key);
static Landing JumpTo(const Hit& h) {
    // 打开＝看过：进落点就 ack（待处理里那张卡随之退场；DONE 行的「待查看」同语义）。
    g_ack.insert(h.key);
    const UIRow* jrow = RowByKey(h.key);
    const bool row_client_is_app = jrow && jrow->client == "App";
    Landing out;
    char key[512], lad[512];
    key[0] = lad[0] = 0;
    const bool titled = !h.title.empty();
    // claude / pi：纯 CLI，会话活在终端里（2026-11-12 用户拍板）。定位不分死活：
    // ① 活进程按 tty 精确定位到那个标签；② 进程退了但标签还留着 → 按标题（含 cli 首词）
    // 选中新开；都没中 ③ iTerm2›Terminal 新窗口跑 resume——真正回到那一条会话。
    // codex 桌面端会话（client=App，即 originator=="Codex Desktop"）：深链直达那条对话——
    // 桌面端认领 codex://threads/<threadId>（app.asar 路由实测），threadId 与本地会话 uuid
    // 同源（state_5.sqlite threads.id）。/usr/bin/open 发 URL 即回，不阻塞面板。
    // 已知边界（11-13 实测）：桌面端只导航它本地目录里的会话，太老的 App 会话深链会被
    // 静默吞掉；CLI 来源（codex-tui 等）一律走下面的终端托管，不进这分支。
    if (h.agent_id == "codex" && row_client_is_app) {
        char lad[256] = {0};
        int rc = -1;
        if (!g_shot_to) {
            char u[256];
            snprintf(u, sizeof u, "codex://threads/%s", h.native_id.c_str());
            rc = ap_open_url(u, lad, (int)sizeof lad) == 0 ? 0 : 1;
        }
        if (rc == 0) {
            out.level = L_APP;
            out.why = "桌面端深链已发";
            ShowPanel();
            fprintf(stderr, "[落点] codex/%s → 深链 codex://threads/%s\n",
                    h.native_id.c_str(), h.native_id.c_str());
            fflush(stderr);
            return out;
        }
        out.level = L_NONE;
        out.why = "codex:// 深链发送失败";
        ShowPanel();
        fprintf(stderr, "[落点] codex/%s → 深链失败\n", h.native_id.c_str());
        fflush(stderr);
        return out;
    }
    // Gemini 桌面端：深链直达那条会话。格式是逐条对照试出来的（2026-12-19）——只有
    // googlegemini://conversation/<库里原样带 c_ 的 uuid> 会走到 ChatMessageLoader
    // openChat 且零报错；去掉 c_ 前缀只触发 navigate、不动会话；同格式编一个不存在的
    // id 会报 invalid。所以这里必须用 ZCHATUUID 本身，不能自己拼或截短。
    if (h.agent_id == "gemini" && row_client_is_app &&
        h.native_id.size() == 18 && h.native_id.compare(0, 2, "c_") == 0 &&
        h.native_id.find_first_not_of("0123456789abcdef", 2) == std::string::npos) {
        char glad[256] = {0};
        if (!g_shot_to) {
            char u[256];
            snprintf(u, sizeof u, "googlegemini://conversation/%s", h.native_id.c_str());
            if (ap_open_url(u, glad, (int)sizeof glad) == 0) {
                out.level = L_APP;
                out.why = "Gemini 深链已发";
                ShowPanel();
                fprintf(stderr, "[落点] gemini/%s → 深链 googlegemini://conversation/%s\n",
                        h.native_id.c_str(), h.native_id.c_str());
                fflush(stderr);
                return out;
            }
        }
        // 发不出去不在这儿报失败：落到下面的通用阶梯，至少把 App 唤到前台。
    }
    if (h.agent_id == "claude" || h.agent_id == "pi" ||
        h.agent_id == "codex" || h.agent_id == "opencode") {
        char lad[512] = {0};
        int lloc = -1;
        if (ap_locate_cli_session(h.agent_id.c_str(), h.native_id.c_str(),
                                  h.cwd.c_str(), lad, (int)sizeof lad, &lloc) == 0) {
            out.level = (lloc == 5) ? L_TERMLIVE : L_TERM;
            out.why = lad;
            if (out.level == L_TERM) HidePanel();
            fprintf(stderr, "[落点] %s/%s → 定位 ok（layer %d）｜ %s\n", h.agent_id.c_str(),
                    h.native_id.c_str(), lloc, lad);
            fflush(stderr);
            return out;
        }
        // 都没定位到：新窗口 resume（ap_open3 的 cli 分支，layer=4）。
        if (ap_open_cli_resume(h.agent_id.c_str(), h.native_id.c_str(), h.cwd.c_str(),
                               lad, (int)sizeof lad, &lloc) == 0) {
            out.level = L_TERM;
            out.why = lad;
            HidePanel();
            fprintf(stderr, "[落点] %s/%s → 新窗口 resume ｜ %s\n", h.agent_id.c_str(),
                    h.native_id.c_str(), lad);
            fflush(stderr);
            return out;
        }
        out.level = L_NONE;
        out.why = lad;
        ShowPanel();
        fprintf(stderr, "[落点] %s/%s → 落空 ｜ %s\n", h.agent_id.c_str(), h.native_id.c_str(), lad);
        fflush(stderr);
        return out;
    }
    if (h.agent_id == "opencode") {
        // opencode 的会话都活在终端里（ClientTagOf 恒 CLI）：唤桌面客户端是打开另一种
        // 形态，不是落回这条会话（2026-11-12 用户实测纠偏）。CLI 的会话级落点＝
        // resume 命令进剪贴板——粘进终端就回到它，与「跳不进的历史会话给复制 resume
        // 命令」同一约定，只是这次是故意复制而非退而求其次。
        std::string cmd = "opencode --session " + h.native_id;
        if (!h.cwd.empty()) cmd += " " + h.cwd;
        if (!g_shot_to) ImGui::SetClipboardText(cmd.c_str());
        out.level = L_OCLI;
        out.why = "resume 命令已复制";
        ShowPanel();
        fprintf(stderr, "[落点] opencode/%s → resume 已复制 ｜ %s\n", h.native_id.c_str(),
                cmd.c_str());
        fflush(stderr);
        return out;
    }
    // tried 必须单独记：会话级那两把钥匙只有 Qoder/ZCode 有，其余那几路压根没试。
    // 早期版本用「rc 初值 1」当没试的哨兵，结果 Claude 的行也被判成「托盘没列它」。
    bool tried = false;
    int rc = 1;
    if (h.agent_id == "zcode" && titled) {
        // 点侧栏那一行是 AXPress 别的 App 的界面，面板留不留都不挡路；
        // 「窗口都没开」那一档由平台侧自己发一次 reopen 要回窗口，不需要我们传路径
        //（10-29 撤掉了 workspace/open 那条 URL：它会弹文件夹信任确认，见 open.h）。
        rc = ap_zcode_navigate(h.title.c_str(), h.cwd.c_str(), h.created, key, (int)sizeof key);
        tried = rc != 4;
    } else if (h.agent_id == "qoder" && titled) {
        // 托盘那一菜单是 AXPress 点中的，不占键盘，面板留不留都不挡路。
        rc = ap_qoder_tray(h.title.c_str(), key, (int)sizeof key);
        tried = rc != 4;
    } else if (h.agent_id == "dsh" && titled) {
        // DeepSeek 桌面端没有会话级 URL，能落到某一条的只有它自己的侧栏：
        // 平台侧读它界面树、按标题点中那一行（不在侧栏里的走它那颗搜索框筛一次）。
        rc = ap_dsh_navigate(h.title.c_str(), h.cwd.c_str(), key, (int)sizeof key);
        tried = rc != 4;
    }
    if (tried && rc == 0) {
        out.level = L_SESS;
        out.why = key;
        HidePanel();
        fprintf(stderr, "[落点] %s/%s → 会话级 ok ｜ %s\n", h.agent_id.c_str(),
                h.native_id.c_str(), key[0] ? key : "无说明");
        fflush(stderr);
        return out;
    }
    int lvl = -1;
    if (tried && rc == 2) lvl = L_AX;                    // 未授权辅助功能：这一格只能他自己拨
    // 5＝ZCode 原本一扇窗口都没有，这一跳替它把主窗口要回来了，但界面树还没长出来
    // （面板这一跳最多等 2.4 秒，实测窗口 3 秒、树更晚）。这一趟就此收手：
    // 再走阶梯只会多唤一层（activate／开目录），把「稍等再点一次」这句冲掉。
    else if (tried && rc == 5) {
        out.level = L_WAKE;
        out.why = key;
        ShowPanel();
        fprintf(stderr, "[落点] %s/%s → %s ｜ 会话级：%s ｜ 阶梯：未走（窗口正在开）\n",
                h.agent_id.c_str(), h.native_id.c_str(), LandName(out.level),
                key[0] ? key : "无说明");
        fflush(stderr);
        return out;
    }
    else if (tried && rc == 6) lvl = L_NEWRUN;   // 这条比 ZCode 本次启动晚，它这次的列表里没它
    else if (tried && rc == 1)
        lvl = (h.agent_id == "zcode" || h.agent_id == "dsh") ? L_MISS : L_TRAY;
        // 试过了，那一条不在客户端露出来的名单里（这两路的名单都在它们自己的界面里）

    // 缺授权时顺手发起系统那次问询（弹窗里带「打开系统设置」），并把那一格真开到屏上：
    // 回执第二行写的是「系统设置里那一格已经打开」，不真开就是谎话（10-29 逐张读实拍读出来的）。
    if (lvl == L_AX) {
        char ax[256], pane[256];
        ap_ax_trusted(1, ax, (int)sizeof ax);
        if (ap_open_privacy_pane(pane, (int)sizeof pane) == 0)
            fprintf(stderr, "[落点] 已开系统设置那一格：%s\n", pane);
        else
            fprintf(stderr, "[落点] 系统设置那一格没开成：%s\n", pane);
        fflush(stderr);
    }

    int layer = 0;
    const int rc2 = ap_open3(h.agent_id.c_str(), h.native_id.c_str(), h.cwd.c_str(),
                             lad, (int)sizeof lad, &layer);
    if (lvl < 0) {
        if (rc2 != 0) lvl = L_NONE;
        else lvl = layer == 1 ? L_SESS : layer == 2 ? L_APP : layer == 3 ? L_DIR
             : layer == 4 ? L_TERM : L_NONE;
    }
    out.level = lvl;
    out.why = (key[0] ? std::string(key) + "；" : std::string()) + (lad[0] ? lad : "未走阶梯");
    if (out.level == L_SESS) HidePanel();
    else if (out.level == L_TERM) HidePanel();   // 新终端窗口在前，面板收开别挡它
    else ShowPanel();   // 点横幅进来时面板是藏着的；这一层要他看见回执，得先摆回来
    fprintf(stderr, "[落点] %s/%s → %s ｜ 会话级：%s ｜ 阶梯：%s（ap_open %s，layer=%d）\n",
            h.agent_id.c_str(), h.native_id.c_str(), LandName(out.level),
            key[0] ? key : "不适用", lad[0] ? lad : "未走", rc2 == 0 ? "ok" : "落空", layer);
    fflush(stderr);
    return out;
}

/// 把落点评语写屏：只有真落到那一条对话才算成，其余每一层都在屏上留一句话，
/// 并把标题放进剪贴板——客户端的列表里没有可粘贴的检索框，这一份是给他对着标题找的（10-29 核过）。
/// copy_title=false：那一趟剪贴板上已经装着更要紧的东西（点选项时先把答案复制了），不许覆盖。
/// 文案里带 %s 的只有 land_app（要念工具名），所以用一个填空函数而不是 snprintf：
/// 六语表里少一个 %s，snprintf 就报一次 -Wformat-extra-args。
static void LandingToast(const Landing& ld, const Hit& h, bool copy_title = true) {
    const int loc = LocOfZid(h.zid);
    if (ld.level == L_SESS) {
        Toast(T("land_sess", loc), "");
        g_toast_icon = 4;   // 这一句也是「跳到了哪儿」，不是复制
        return;
    }
    const Tool* t = AgentTool(h.agent_id.c_str());
    const std::string name = t && !t->name.empty() ? t->name : h.agent_id;
    // L_WAKE 不动剪贴板：那一行的下文是「过几秒再点一次这一行」，我们这边还等着自己点，
    // 复制标题反而把上一趟真正要贴的东西顶掉。
    if (copy_title && ld.level != L_WAKE && !h.title.empty() && !g_shot_to)
        ImGui::SetClipboardText(h.title.c_str());
    auto fill = [&name](const char* f) {
        std::string s = f;
        const std::size_t p = s.find("%s");
        return p == std::string::npos ? s : s.replace(p, 2, name);
    };
    const char* key = ld.level == L_AX ? "land_ax" : ld.level == L_TRAY ? "land_tray"
                    : ld.level == L_MISS ? "land_miss"
                    : ld.level == L_NEWRUN ? "land_newrun"
                    : ld.level == L_WAKE ? "land_wake"
                    : ld.level == L_OCLI ? "land_ocli"
                    : ld.level == L_TERM ? "land_term"
                    : ld.level == L_TERMLIVE ? "land_termlive"
                    : ld.level == L_APP ? "land_app" : ld.level == L_DIR ? "land_dir" : "land_none";
    Toast(fill(T(key, loc)),
          T(ld.level == L_AX ? "land_ax_sub" : ld.level == L_DIR ? "land_dir_sub"
            : ld.level == L_WAKE ? "land_wake_sub" : ld.level == L_NEWRUN ? "land_newrun_sub"
            : ld.level == L_OCLI ? "land_ocli_sub"
            : ld.level == L_TERM ? "land_term_sub"
            : ld.level == L_TERMLIVE ? "land_termlive_sub"
            : "land_copy",
            loc));
    g_toast_icon = 4;   // 回执是「跳到了哪儿」，图标该用箭头而不是剪贴板
}

/// 出图轮不许真跳（会把他的桌面点开），但回执那句话必须拍得到。
/// AGENTPING_LAND_SHOT=sess|tray|miss|newrun|wake|app|dir|ax|none 造一个该档位的落点，
/// 走的是与真跳同一个 LandingToast——拍到的字就是屏幕上会出的字，不是另写的示意。
static void JumpAndReport(const Hit& h, bool copy_title = true) {
    if (!g_shot_to) { LandingToast(JumpTo(h), h, copy_title); return; }
    const char* e = getenv("AGENTPING_LAND_SHOT");
    if (!e || !*e) return;
    Landing ld;
    ld.why = "出图轮预览，未发起真跳转";
    ld.level = !strcmp(e, "sess") ? L_SESS  : !strcmp(e, "tray") ? L_TRAY
             : !strcmp(e, "miss") ? L_MISS  : !strcmp(e, "newrun") ? L_NEWRUN
             : !strcmp(e, "wake") ? L_WAKE
             : !strcmp(e, "app") ? L_APP
             : !strcmp(e, "dir") ? L_DIR    : !strcmp(e, "ax") ? L_AX : L_NONE;
    LandingToast(ld, h, copy_title);
}

/// 那颗按钮的字按「这一路到底有没有客户端可唤」出：Claude / Codex 只有 JSONL，
/// 那一趟真打开的是记录目录，按钮写「打开客户端里的这条会话」就是骗人。
/// 上一版写的是「切到 … 的终端」，而 C++ 这版从没实现过切终端。
static const char* LandGoKey(const std::string& agent_id) {
    return ap_has_client(agent_id.c_str()) ? "land_go_sess" : "land_go_log";
}

/// 落点认的是「这个 App 自己那个 id」：scan.cpp 给 zcode/codex/workbuddy 的会话 id 加了
/// `<agent>-` 前缀防撞名，deep link 里必须摘掉。面板点击和横幅点击两处都要这条，
/// 所以只写一份 —— 两处各抄一遍迟早出现「点行能跳、点横幅跳不到」。
static std::string NativeId(const std::string& agent_id, const std::string& session_id) {
    std::string out = session_id;
    const std::string pre = agent_id + "-";
    if (out.compare(0, pre.size(), pre) == 0) out.erase(0, pre.size());
    return out;
}

// ── 点横幅要能回到那一条会话 ────────────────────────────────────────────────
// 平台侧的点击回调不保证落在主线程（macOS 的 UN delegate 由系统队列投递），
// 而 ap_open 全是 AppKit 调用，所以这里只登记，真跳转排在主循环那一趟。
static std::mutex g_bmtx;
static std::string g_bagent, g_bses;
static bool g_bpending = false;

static void OnBannerClick(const char* agent, const char* session, void*) {
    std::lock_guard<std::mutex> lk(g_bmtx);
    g_bagent = agent ? agent : "";
    g_bses = session ? session : "";
    g_bpending = !g_bagent.empty();
    fprintf(stderr, "[横幅点击] 登记 %s/%s\n", g_bagent.c_str(), g_bses.c_str());
    fflush(stderr);
}

/// 券那条横幅的落点：收横幅 → 唤窗口 → 切权益屏。系统横幅和自绘横幅共用这一条，
/// 两条路点下去必须是同一个地方，不然「点横幅」这件事就有两种答案。
/// 不跳那家 App：券要在它自己的界面里领，而那几家的读数我们本来就摆在同一屏上了
/// （Ready 那张卡已被 R31Claims 排到最前，所以不动来源导轨：导轨一改，会话屏跟着被筛到
/// 同一家，那是横幅点不该带的副作用）。
static void OpenClaimScreen(const std::string& agent, const std::string& key) {
    // 「点了就没了」只对他点的那一条成立：同块卡上并着的另一家还欠他一次决定，
    // 顺手清掉等于替他按了 ✕。系统横幅那条回传的 key 可能只是厂商 id，所以两个都认。
    const size_t before = g_banners.size();
    g_banners.erase(std::remove_if(g_banners.begin(), g_banners.end(),
                                   [&](const BannerItem& b) {
                                       return b.key == key || (!agent.empty() && b.agent == agent);
                                   }),
                    g_banners.end());
    ShowPanel();
    if (g_win) glfwFocusWindow(g_win);
    GotoView(9);
    printf("[横幅点击] 券 %s/%s → 权益屏｜撤下 %zu 条，屏上还剩 %zu 条\n", agent.c_str(),
           key.c_str(), before - g_banners.size(), g_banners.size());
    fflush(stdout);
    Toast(std::string(T("claim_opened", g_loc)), "");
}

static void DrainBannerClick() {
    std::string agent, ses;
    {
        std::lock_guard<std::mutex> lk(g_bmtx);
        if (!g_bpending) return;
        g_bpending = false;
        agent = g_bagent; ses = g_bses;
    }
    Hit h;
    h.agent_id = agent;
    // 券那张横幅没有「会话」可定位：它的 session_id 是整条 claim 键。
    if (ap::is_claim_key(ses)) {
        OpenClaimScreen(agent, ses);
        return;
    }
    h.native_id = NativeId(agent, ses);
    // 标题必须一起带上：会话级落点认的就是标题（Qoder 托盘里没有 URL 可认）。
    // 上一版这里只填了 agent/id，于是点横幅永远走不到托盘点名那一级，
    // 只会「唤起 App／打开记录目录」——和点行跳到文件夹是同一个病。
    if (const UIRow* r = RowOf(agent, h.native_id)) {
        h.key = r->key;
        h.title = r->title;
        h.cwd = r->cwd;
        h.created = r->created;
    }
    LandingToast(JumpTo(h), h);
}

/// 就地翻这一行的状态：下一轮重扫（3s）才会走 RebuildPanel，点下去必须马上看见反应。
static int GroupOf(int st);    // 定义在绘制段；这里前置声明给 MarkSeen 用
/// 这一条算不算「跑完但没人看过」：完成时刻在水位线之后，且账本里没有这一轮的记录。
/// 比的是时刻不是「键在不在」：同一个会话再跑完一轮，完成时刻变大＝重新变成没看过。
/// 调用方自己先判 GroupOf(state)==G_DONE（这一层只管账本，样例轮没有 state 可判）。
static bool RowUnseen(const std::string& key, long long at) {
    const auto it = g_seen.find(key);
    return at > g_cfg.seen_until && (it == g_seen.end() || it->second < at);
}
/// 看过一条完成会话（双击跳走或 ⓘ 进详情）：把「这一轮的完成时刻」记进账本并落盘。
/// 不落盘的话重启就把今天全部点回未读，那比没有点还吵。
/// 记到「哪一轮」而不是「哪个会话」：只存键，同一会话再跑完一轮就再也不回待处理。
static void MarkSeen(const UIRow& r) {
    if (GroupOf(r.state) != G_DONE) return;
    const long long at = (long long)r.at;
    if (at <= g_cfg.seen_until) return;              // 升级前那批存量：本来就算看过
    auto it = g_seen.find(r.key);
    if (it != g_seen.end()) {
        if (it->second >= at) return;                // 这一轮已经记过：不重复落盘
        it->second = at;
    } else {
        g_seen.emplace(r.key, at);
        g_seen_order.push_back(r.key);
    }
    // 内存里这一条立刻撤下「未看」：活扫描要到下一轮（≤3s）才重算，样例轮根本不重算，
    // 不当场改就会出现「账本记了、屏上还在」的半拍。只改被点的那一条。
    for (auto& row : g_pd.rows)
        if (row.key == r.key) row.unseen = false;
    if (g_pd.unseen_n > 0) g_pd.unseen_n--;
    std::string err;
    if (g_seen_order.size() > 4000) {                   // 键会随日子涨：只留最近 2000，整份重写
        const size_t cut = g_seen_order.size() - 2000;
        for (size_t i = 0; i < cut; i++) g_seen.erase(g_seen_order[i]);
        g_seen_order.erase(g_seen_order.begin(), g_seen_order.begin() + (long)cut);
        std::vector<std::string> lines;
        lines.reserve(g_seen.size());
        for (const auto& kv : g_seen)
            lines.push_back(kv.first + "\t" + std::to_string(kv.second));
        if (!ap::save_seen(lines, &err))
            fprintf(stderr, "[已读] 账本压缩没写下去：%s\n", err.c_str());
        return;
    }
    if (!ap::append_seen(r.key + "\t" + std::to_string(at), &err))
        fprintf(stderr, "[已读] 没写下去：%s\n", err.c_str());
}

static void MarkRow(const Hit& h, bool ack, bool later) {
    for (auto& r : g_pd.rows) {
        if (r.key != h.key) continue;
        if (ack) r.acked = true;
        if (later) r.snoozed = true;
    }
    g_relayout = true;
}

// DoAction 在绘制层之前：接线／回执三个私有件先声明，定义留在 r20 四屏那一块。
static void RefreshHooks(bool force);
static std::string TildePath(const std::string& p);

// ── v3 第一批 · N4/N6：接力简报与导出 ────────────────────────────────────────
// 简报只摘本机日志的原文（首条指令/文件/命令/未答问题/用量），不总结不编造不联网。
// 导出是本功能唯一的新写盘面：用户点按钮才写 ~/Desktop 一个新 .md。
static const UIRow* RowByKey(const std::string& key) {
    for (const auto& r : g_pd.rows)
        if (r.key == key) return &r;
    return nullptr;
}
static std::string RelayBriefOf(const UIRow& r, int loc) {
    char line[512];
    std::string out;
    out += "任务：";
    out += r.first_prompt.empty() ? r.title : r.first_prompt;
    out += "\n";
    if (!r.op_files.empty()) {
        snprintf(line, sizeof line, "改过的文件 · %zu：\n", r.op_files.size());
        out += line;
        for (const auto& f : r.op_files) { out += "  " + f + "\n"; }
        if (r.op_files_more > 0) {
            snprintf(line, sizeof line, "  …另有 %d 个\n", r.op_files_more);
            out += line;
        }
    }
    if (!r.op_cmds.empty()) {
        snprintf(line, sizeof line, "最近命令 · %zu 条：\n", r.op_cmds.size());
        out += line;
        for (const auto& c : r.op_cmds) { out += "  " + c + "\n"; }
        if (r.op_cmds_more > 0) {
            snprintf(line, sizeof line, "  …另有 %d 条\n", r.op_cmds_more);
            out += line;
        }
    }
    if (r.loop_count >= 3) {
        snprintf(line, sizeof line, "循环证据：同一命令连续 %d 次\n", r.loop_count);
        out += line;
    }
    if (!r.question.empty()) out += "未答问题：" + r.question + "\n";
    snprintf(line, sizeof line, "已花：%ld tokens%s\n", r.tokens,
             r.has_credits ? "" : "");
    out += line;
    if (r.has_credits) {
        snprintf(line, sizeof line, "Credits：%.2f\n", r.credits);
        out += line;
    }
    (void)loc;
    return out;
}

static std::string ExportMdOf(const UIRow& r, int loc) {
    std::time_t t = std::time(nullptr);
    std::tm tv;
    localtime_r(&t, &tv);
    char stamp[32], fname[256];
    strftime(stamp, sizeof stamp, "%m%d-%H%M", &tv);
    std::string proj = r.project.empty() ? "session" : r.project;
    for (char& c : proj) if (c == '/' || c == ' ') c = '-';
    snprintf(fname, sizeof fname, "%s/Desktop/AgentPing-摘要-%s-%s.md",
             getenv("HOME") ? getenv("HOME") : ".", proj.c_str(), stamp);
    std::ofstream f(fname);
    if (!f) return "";
    f << "# Agent Ping · 会话摘要\n\n"
      << "- 项目：" << r.project << "\n"
      << "- 标题：" << r.title << "\n\n"
      << "## 接力简报\n```\n" << RelayBriefOf(r, loc) << "```\n\n"
      << "> 由 Agent Ping 导出；全部为本机日志原文摘录，无网络请求。\n";
    f.close();
    return fname;
}

static void DoAction(const Hit& h, const ImVec2& at) {
    std::string where = std::string(ActName(h.act)) + " · " + h.key +
                        " @ (" + std::to_string((int)at.x) + "," + std::to_string((int)at.y) + ")" +
                        (h.label.empty() ? std::string() : " 「" + h.label + "」");
    fprintf(stderr, "[点击] %s\n", where.c_str());
    fflush(stderr);
    switch (h.act) {
        case HIT_READ:
            g_ack.insert(h.key);
            MarkRow(h, true, false);
            return;
        case HIT_LATER:
            g_later[h.key] = (double)std::time(nullptr) + 20 * 60;
            MarkRow(h, false, true);
            return;
        case HIT_OPTION: {
            // 稿子的选项是「点它＝把这个答案带去 CLI」。单向通路给不了答案，所以能诚实做的
            // 只有两件：文案进剪贴板（到那儿直接粘），面板跳到那会话。
            if (!h.label.empty()) ImGui::SetClipboardText(h.label.c_str());
            JumpAndReport(h, false);
            return;
        }
        case HIT_SETTINGS:                    // 换屏：同一块窗口换内容，不另开窗口
            g_tab = 1;
            GotoView(1);
            return;
        case HIT_TABOV: {                     // 底部标签栏：opt 装目标屏（0 总览 / 5 历史 / 1 设置）
            int v = (h.opt == 5 || h.opt == 1) ? h.opt : 0;
            g_tab = v;
            if (v == 5) g_hist_page = 0;
            GotoView(v);
            return;
        }
        case HIT_SKIP:                        // 接线屏表头那颗「跳过」＝稿子 data-act="skip"
            g_tab = 0;
            GotoView(0);
            return;
        case HIT_NAVSETUP:
            RefreshHooks(true);
            GotoView(2);
            return;
        case HIT_NAVHIST:
            g_tab = 5;
            g_hist_page = 0;
            GotoView(5);
            return;
        case HIT_LANG: {
            if (h.opt < 0) {                  // 点在下拉胶囊上：开/关菜单
                g_lang_menu = !g_lang_menu;
                g_relayout = true;
                return;
            }
            const int next = h.opt % kLocales;   // 点在菜单某一行：选定该语
            g_lang_menu = false;
            g_loc = next;
            g_cfg.lang = next;
            std::string err;
            const bool wrote = ap::save_alert_cfg(g_cfg, &err);
            // 菜单栏那串计数与悬停说明是 RebuildPanel 按 g_loc 现做的，把 seq 账清掉
            // 就等于要求下一帧重摆一次——不然托盘还会挂着上一语的说法，最多拖 3 秒。
            g_pd_seq = -1;
            printf("[语言] %s｜%s\n", kLocTag[next],
                   wrote ? "已落盘 settings.txt" : (std::string("落盘失败：") + err).c_str());
            fflush(stdout);
            g_relayout = true;
            return;
        }
        case HIT_COPYTEXT: {                  // 接线屏两个代码框的「复制」：原文装在 h.title
            if (!h.title.empty()) ImGui::SetClipboardText(h.title.c_str());
            const int loc = LocOfZid(h.zid);
            Toast(T("setup_copied", loc), T("setup_copied_sub", loc));
            return;
        }
        case HIT_EXPORTMD: {                  // N4：导出摘要 .md——用户触发，唯一新写盘面
            const int loc = LocOfZid(h.zid);
            const UIRow* r = RowByKey(h.key);
            const std::string path = r ? ExportMdOf(*r, loc) : std::string();
            if (!path.empty()) Toast(T("r_export", loc), TildePath(path));
            else Toast(T("r_export", loc), "✗");
            return;
        }
        case HIT_TASKRELAY: {                 // N6：详情屏内切「任务接力」简报模式（再点返回）
            if (g_r31_relay == h.key) g_r31_relay.clear();
            else {
                g_r31_relay = h.key;
                if (const UIRow* r = RowByKey(h.key)) g_r31_relay_brief = RelayBriefOf(*r, LocOfZid(h.zid));
            }
            return;
        }
        case HIT_USEG: {                      // M9 用量屏时段筛选
            g_r31_useg = h.opt;
            g_r31_useg_open.clear();
            g_r31_mexp.clear();
            g_scroll[g_view] = g_scrollTarget[g_view] = 0.0f;
            g_relayout = true;
            return;
        }
        case HIT_USEGUNIT: {                  // v5 柱图量纲：tokens / Credits 各算各的
            g_r31_useg_unit = (h.opt == 1) ? 1 : 0;
            return;
        }
        case HIT_MFILTER: {                   // v8·M16 模型屏工具筛选：-1 全部
            g_r31_mfilter = h.opt;
            return;
        }
        case HIT_MSORT: {                     // v8·M16 模型排序：按量/按命中/按名
            g_r31_msort = h.opt;
            return;
        }
        case HIT_MEXP: {                      // v8·M16 模型行展开/收起（四档/会话/Credits）
            if (g_r31_mexp.count(h.key)) g_r31_mexp.erase(h.key);
            else g_r31_mexp.insert(h.key);
            return;
        }
        case HIT_USEGROW: {                   // v5 账本行展开/收起；双击＝定位最近会话
            // 双击检测：同 key <400ms 两击 → 不翻展开，直接跳到该工具最近的一条会话
            //（2026-11-12 用户拍板：账本行双击要能定位，光展开不够）。
            static std::string dk_last;
            static double dk_at = 0;
            const double dnow = ImGui::GetTime();
            if (dk_last == h.key && dnow - dk_at < 0.40) {
                dk_last.clear();
                const UIRow* best = nullptr;
                const std::string aid = h.key.substr(h.key.find_last_of(':') + 1);
                for (const auto& r : g_pd.rows)
                    if (r.agent_id == aid && (!best || r.at > best->at)) best = &r;
                if (best) {
                    Hit jh = h;
                    jh.key = best->key;
                    jh.agent_id = best->agent_id;
                    jh.native_id = best->native_id;
                    jh.cwd = best->cwd;
                    jh.title = best->title;
                    jh.state = best->state;
                    JumpAndReport(jh);
                } else {
                    Toast(T("r_ledger_none_tk", LocOfZid(h.zid)), "");
                }
                return;
            }
            dk_last = h.key;
            dk_at = dnow;
            if (g_r31_useg_open.count(h.key)) g_r31_useg_open.erase(h.key);
            else g_r31_useg_open.insert(h.key);
            return;
        }
        case HIT_HOOKINST: {                    // 接线屏那颗「写入 / 重写」：真改本机配置
            std::string backup, err;
            const bool ok = ap::install_hook(h.agent_id, &backup, &err);
            RefreshHooks(true);
            const int loc = LocOfZid(h.zid);
            if (ok) {
                char tb[96];
                snprintf(tb, sizeof tb, T("setup_done", loc), h.title.empty() ? h.agent_id.c_str() : h.title.c_str());
                if (backup.empty()) Toast(tb, TildePath(h.label));
                else {
                    // 备份名比行宽长，而尾部的日期正是还原时要看的那截。按最后一刀拆成
                    // 「目录 / 文件名」两行，比裁掉尾部诚实。
                    const std::string tilde = TildePath(backup);
                    const std::size_t cut = tilde.find_last_of('/');
                    const std::string wrapped =
                        cut == std::string::npos ? tilde : tilde.substr(0, cut + 1) + "\n" + tilde.substr(cut + 1);
                    char sb[256]; snprintf(sb, sizeof sb, T("setup_backup", loc), wrapped.c_str());
                    Toast(tb, sb);
                }
            } else {
                Toast(T("setup_fail", loc), err.empty() ? T("setup_restart", loc) : err);
            }
            g_relayout = true;
            return;
        }
        case HIT_AXGO: {                        // 第三步那颗「去系统设置」：开到辅助功能那一格
            const int loc = LocOfZid(h.zid);
            char why[192];
            // 平台那句 reason 是中文，不进屏幕（六语界面漏一句中文比不解释更难看），只进日志。
            const int rc = ap_open_privacy_pane(why, (int)sizeof why);
            fprintf(stderr, "[辅助功能] 开系统设置 %s → %s\n", rc == 0 ? "ok" : "落空", why);
            fflush(stderr);
            if (rc == 0) Toast(T("setup_ax_done", loc), T("setup_ax_sub", loc));
            else Toast(T("setup_fail", loc), T("setup_ax_fail", loc));
            return;
        }
        case HIT_JUMP: {                        // 详情那颗「打开会话」：真跳，并回执落到了哪一层
            JumpAndReport(h);
            return;
        }
        case HIT_BANNER:                        // 自绘横幅那一行券：落点与系统横幅同一条出口
            OpenClaimScreen(h.agent_id, h.key);
            return;
        case HIT_BANNERCLOSE: {                 // 横幅右上角✕：只收横幅，不叫醒面板
            // 表头这一颗管整块卡（它是卡级的关闭，不是某一行的「稍后」）；
            // 常驻之后它是唯一一条「我现在不想处理、但也不看权益屏」的出口。
            const size_t n = g_banners.size();
            g_banners.clear();
            printf("[横幅] 手动关掉 %zu 条（账本已记，本期不再弹）\n", n);
            fflush(stdout);
            return;
        }
        case HIT_CLAIMREFRESH: {          // 权益屏表头那颗「刷新」：立刻重读三家落盘的读数
            // 只重读，不触发提醒轮：面板开着的时候提醒那一档本来就不记账（见 RunAlertRound
            // 里那条门），在这里顺手跑一轮会把当天的券静默吃掉。
            const auto t0 = std::chrono::steady_clock::now();
            const double t = (double)std::time(nullptr);
            std::vector<ap::Claim> cs = ap::claims_scan(t);
            const double ms = std::chrono::duration<double, std::milli>(
                                  std::chrono::steady_clock::now() - t0).count();
            int ready = 0;
            for (const auto& c : cs) if (c.ready) ready++;
            g_pd.claims = std::move(cs);
            g_pd.now = t;               // 页脚那个「读数于」跟着推到当下——这是按钮唯一的可见回执
            g_relayout = true;
            printf("[权益刷新] 重读 %zu 家｜可领 %d｜%.1fms\n", g_pd.claims.size(), ready, ms);
            fflush(stdout);
            Toast(T("r_claim_refreshed", g_loc), "");
            return;
        }
        case HIT_CLAIMCARD: {   // 权益卡整张：把那家 App 唤到前台，领取仍由他自己点
            // 2026-10-30 用户：「双击为啥没反应呢，只是提示吗，需要去 agent 领，是吗」。
            // 这一跳刻意不走会话级那两把钥匙：权益面板不是会话，没有「那一条对话」可落。
            // 会话 id 传空串 → 平台层的 DeepURL 对空 id 直接返回 nil，所以设计上就只可能
            // 停在 layer 2（把 App 带到前台）；真跳不到（没装／唤不起）就报落空，不猜。
            const int loc = LocOfZid(h.zid);
            char why[256]; why[0] = 0;
            int layer = 0;
            int rc = 1;
            if (!g_shot_to && !g_probe_round) {
                rc = ap_open3(h.agent_id.c_str(), "", nullptr, why, (int)sizeof why, &layer);
            } else {
                // 出图轮与离屏探针：合成点击是给取证的，真跳会把他的桌面点开（与
                // JumpAndReport 同一层含义）。这一档落在哪由 AGENTPING_LAND_SHOT 指定，
                // 拍到的字与真跳走的是同一条 Toast 通路。
                const char* e = getenv("AGENTPING_LAND_SHOT");
                rc = (e && !strcmp(e, "app")) ? 0 : 1;
                layer = rc == 0 ? 2 : 0;
                snprintf(why, sizeof why, "出图轮预览，未发起真跳转");
            }
            const std::string name = R31Agent(h.agent_id, loc);
            printf("[权益落点] %s → rc=%d layer=%d｜%s\n", h.agent_id.c_str(), rc, layer, why);
            fflush(stdout);
            char tb[256];
            snprintf(tb, sizeof tb, T(rc == 0 ? "land_app" : "land_none", loc), name.c_str());
            Toast(tb, T(rc == 0 ? "r_claim_land_sub" : "r_claim_land_none_sub", loc));
            g_toast_icon = 4;   // 回执是「跳到了哪儿」，图标该用箭头而不是剪贴板
            return;
        }
        case HIT_COPY: {                        // 详情屏的选项：只进剪贴板，不跳走
            if (!h.label.empty()) ImGui::SetClipboardText(h.label.c_str());
            const int loc = LocOfZid(h.zid);
            char tb[128];
            snprintf(tb, sizeof tb, T("det_toast", loc), h.label.c_str());
            // 在详情屏里复制时，稿子会给这声回执挂一颗「返回总览」；总览里复制没有这颗。
            const bool in_detail = (g_view == 3 || g_view == 4);
            if (h.title.empty()) Toast(tb, T("det_copy", loc), in_detail);
            else {
                char sb[160]; snprintf(sb, sizeof sb, T("det_toast_sub", loc), h.title.c_str());
                Toast(tb, sb, in_detail);
            }
            return;
        }
        case HIT_HISTMORE:
            if (h.opt == 1) g_hist_page = 0;
            else g_hist_page += g_hist_shown > 0 ? g_hist_shown : 1;
            g_relayout = true;
            return;
        case HIT_R31BACK:                       // 子屏左上「← 来处」：按来时的屏返回
            if (!g_r31_trail.empty()) {
                const int v = g_r31_trail.back();
                g_r31_trail.pop_back();
                GotoView(v);
            } else {
                GotoView(g_tab);
            }
            return;
        case HIT_SRC:                           // 来源导轨：key 装 tool id，空＝全部
            g_r31_src = h.key.empty() ? "all" : h.key;
            // 偏移不在这里归零：R31Sources 会在「选择变了」那一帧把选中的那颗挪进视野，
            // 点一颗已经看得见的签不该让整条导轨突然滑回开头。
            g_scroll[g_view] = g_scrollTarget[g_view] = 0.0f;
            g_relayout = true;
            return;
        case HIT_TAB31:                         // 会话 / 用量 / 权益三个标签（opt＝目标屏）
            g_tab = (h.opt == 6 || h.opt == 9) ? h.opt : 0;
            GotoView(g_tab);
            return;
        case HIT_INFO31: {                      // 行上的 ⓘ：进详情，不动跳转
            g_ack.insert(h.key);
            const UIRow* r = SelectedRow(h.key);
            if (!r) return;
            MarkSeen(*r);
            g_sel_key = r->key;
            g_sel_copy = *r;
            g_sel_kind = (r->state == ap::ST_RESTING) ? 3 : (RowAsksQuestion(*r) ? 1 : 2);
            g_r31_detail_kind = g_sel_kind;
            g_r31_detail_key = r->key;
            if (g_view != 3) g_r31_trail.push_back(g_view);
            GotoView(3);
            return;
        }
        case HIT_RAILNEXT:                      // 导轨箭头：到头就回到开头，不藏任何一路
            g_r31_rail = g_r31_rail > 0 ? 0 : 999;
            g_relayout = true;
            return;
        case HIT_TOOLS31:
            if (g_view != 8) g_r31_trail.push_back(g_view);
            GotoView(8);
            return;
        case HIT_ACCOUNT31:                     // key＝要看哪一路账户
            g_r31_account = h.key;
            if (g_view != 7) g_r31_trail.push_back(g_view);
            GotoView(7);
            return;
        case HIT_MODELSTOG:
            g_r31_models = !g_r31_models;
            g_relayout = true;
            return;
        case HIT_SEARCHTOG:                     // 稿子 app.js:165：按下先回总览；关掉时清掉搜索词
            g_r31_search = !g_r31_search;
            g_r31_focus = g_r31_search ? 1 : 0;
            if (g_r31_search && g_view != 0) { g_r31_trail.clear(); GotoView(0); }
            if (!g_r31_search) g_r31_query.clear();
            g_relayout = true;
            return;
        case HIT_CLEARQ:                        // opt=2 是工具列表那颗：语义走 g_r31_toolq
            if (h.opt == 2) {
                g_r31_toolq.clear();
                g_r31_focus = 2;
            } else {
                g_r31_query.clear();
                g_r31_focus = 1;
            }
            // ✕ 与原生框并存（✕ 那一段点不到字段，见 hitTest 让路）：串清了字段也要清
            if (g_r31_field_tag == h.opt) ap_field_set_text("");
            g_relayout = true;
            return;
        case HIT_GEAR:
            if (g_view != 1) g_r31_trail.push_back(g_view);
            g_tab = 1;    // 设置屏底部标签栏要跟着亮「设置」（只切屏不切 tab 会亮着总览）
            GotoView(1);
            return;
        case HIT_EXPLAIN:
            g_r31_explain = !g_r31_explain;
            g_relayout = true;
            return;
        case HIT_ACCTSESS:                      // 账户页脚：把这个工具的会话筛出来
            g_r31_src = g_r31_account.empty() ? "all" : g_r31_account;
            g_r31_focus = 0;
            g_r31_trail.clear();
            GotoView(0);
            return;
        case HIT_PICKTOOL:                      // 工具列表选一路 → 总览按它筛
            g_r31_src = h.key;
            g_r31_focus = 0;
            g_r31_trail.clear();
            GotoView(0);
            return;
        case HIT_SEARCHFIELD:                   // opt＝1 会话搜索 / 2 工具搜索
            g_r31_focus = h.opt;
            return;
        case HIT_SHOWALL31:                     // 空态那颗：清掉来源与搜索，回到全部会话
            g_r31_src = "all";
            g_r31_query.clear();
            g_r31_toolq.clear();
            g_r31_focus = 0;
            g_r31_rail = 0;
            GotoView(0);
            return;
        case HIT_H31MORE:                       // 完成记录补位行：再翻一页
            g_r31_hist_n += 12;
            g_relayout = true;
            return;
        case HIT_QUEUEALL:                      // 首页队列：展开收起的待处理行
            g_r31_queue_all = true;
            g_relayout = true;
            return;
        case HIT_SUBTOG: {                      // 「N 条子对话」展开/收起（key＝父行身份）
            if (g_r31_subopen.count(h.key)) g_r31_subopen.erase(h.key);
            else g_r31_subopen.insert(h.key);
            g_relayout = true;
            return;
        }
        case HIT_HISTORY31:                     // 总览页脚「今日完成」
            if (g_view != 5) g_r31_trail.push_back(g_view);
            GotoView(5);
            return;
        case HIT_BACK:                          // 稿子 data-act="back"：回到你刚才所在的标签，不是一律回总览
            GotoView(g_tab);
            return;
        case HIT_MORE: {                        // 「还有 N 条」：把版面换给这一组；在同一组上连着点＝翻页
            int g = h.row - kFoldRow;
            if (g < 0 || g >= G_N) return;
            if (g_focus == g) g_page += g_shown[g] > 0 ? g_shown[g] : 1;
            else { g_focus = g; g_page = 0; }
            g_relayout = true;
            return;
        }
        case HIT_BACKOV:                       // 「返回总览」：把版面从这一组换回平铺
            g_focus = -1;
            g_page = 0;
            g_relayout = true;
            return;
        case HIT_SET: {                        // 设置屏的一颗：改档 + 落盘 + 该生效的立刻生效
            // 防抖：现在人人都会下意识双击，开关是单击语义——两连击等于翻过去又翻回来，
            // 屏上看起来就是「点不动」。同一颗 0.4s 内的第二击忽略。
            static long lastZid = -1;
            static double lastAt = 0;
            const double now2 = glfwGetTime();
            if (lastZid == h.zid && now2 - lastAt < 0.4) { lastAt = now2; return; }
            lastZid = h.zid;
            lastAt = now2;
            FlipSet(h.row, h.opt);
            return;
        }
        default: {                      // HIT_OPEN：R31 的主点击＝直接去那会话；ⓘ 才是详情
            // 出图轮不许推进已读水位线（那是会落盘的状态），但回执那句话仍要能拍下来。
            if (!g_shot_to) {
                if (const UIRow* r = SelectedRow(h.key)) MarkSeen(*r);
            }
            JumpAndReport(h);
            return;
        }
    }
}

static long g_press = -1;               // 按下时命中的那颗区，抬起时要在同一颗里才算点击
static bool g_was_down = false;         // 上一帧的按下态：抬起那一帧才判一次点击
// 行的「打开」改双击触发（2026-10-28 产品拍板：单击误触的代价是面板收起+跳走，太重）。
// 记上一击的 zid 与时刻：同一颗 0.5s 内再击一次才算打开；详情页那颗「前往会话」按钮
// 是明确意图（opt=1 标记），保持单击。ⓘ/芯片等小件本就是单击。
static long g_open_last_zid = -1;
static double g_open_last_at = 0;
/// 标题栏拖动发生过：松手的那一击不算点击（拖完不该触发行/按钮）。
static bool g_drag_moved = false;

/// 取证的钉法允许直接写零件名（「已读」「稍后提醒」「选项2」），不必抄坐标：坐标由绘制那一趟
/// 算出来，行数一漂就变了，抄死就会钉到按钮旁边的空白上，然后把「没亮」误判成命中失效。
static bool ResolveZone(const char* want, ImVec2& out) {
    float x = 0, y = 0;
    if (sscanf(want, "%f,%f", &x, &y) == 2) { out = ImVec2(x, y); return true; }
    int nth = 0;
    if (sscanf(want, "选项%d", &nth) == 1 && nth > 0) {
        int seen = 0;
        for (const auto& h : g_hits)
            if (h.act == HIT_OPTION && ++seen == nth) { out = ImVec2((h.x0 + h.x1) * 0.5f, (h.y0 + h.y1) * 0.5f); return true; }
        return false;
    }
    // 「展开N」＝按组号钉第 N 组那条入口（0 介入 1 运行 2 排队 3 失败 4 已结束）。
    // 为什么非要有这一形：坐标钉法在点第二颗时会失效——第一颗已经把版面换了，那颗入口跟着
    // 挪位置，"170,847;170,847" 的第二颗实测钉到了别的行上。组号是唯一跟着语义走的地址。
    int grp = -1;
    if (sscanf(want, "展开%d", &grp) == 1 && grp >= 0 && grp < G_N) {
        for (const auto& h : g_hits)
            if (h.act == HIT_MORE && h.row == kFoldRow + grp) { out = ImVec2((h.x0 + h.x1) * 0.5f, (h.y0 + h.y1) * 0.5f); return true; }
        return false;
    }
    for (const auto& h : g_hits)
        if (!strcmp(want, ActName(h.act)) || h.label == want) {
            out = ImVec2((h.x0 + h.x1) * 0.5f, (h.y0 + h.y1) * 0.5f);
            return true;
        }
    return false;
}

/// 合成输入：取证时鼠标不会自己飘到那颗按钮上，所以允许用环境变量钉一个面板内坐标。
/// AGENTPING_HOVER="x,y"／零件名 只算悬停；AGENTPING_DOWN=… 再多按着一动不动（拍稿子的
/// active:scale-95 那一帧——没有抬起就不算一次点击，所以它不会跳走）；AGENTPING_CLICK=… 走完整
/// 「按下→抬起」，动作真发生。三条都钉在真命中区上，不另搭假状态。
///
/// AGENTPING_CLICK 还吃 ';' 分隔的序列（"170,847;170,847"），一颗点完空 8 帧（≈130ms，
/// 够重摆行＋150ms 过渡落定）再点下一颗。为什么要序列：折叠入口的「同一组连着点＝往后翻页」
/// 这条，一颗点完就退出的进程根本答不了；而 g_focus/g_page 只在内存，第二次启动又回到平铺，
/// 于是那句主张永远只是设计意图而不是验过的事。
static std::vector<std::string> g_click_seq = []() {
    std::vector<std::string> out;
    const char* e = getenv("AGENTPING_CLICK");
    if (!e) return out;
    for (const char* p = e; *p;) {
        const char* q = strchr(p, ';');
        if (!q) q = p + strlen(p);
        if (q > p) out.emplace_back(p, (size_t)(q - p));
        p = (*q == ';') ? q + 1 : q;
    }
    return out;
}();
static int g_click_at = 0;      // 序列走到第几颗
static int g_click_gap = 0;     // 当前这颗已经占了几帧
// AGENTPING_CLICK 里的键盘步：text:<串> 打一串字、key:<名> 一按一放、hold:<名>:<帧> 按住若干帧。
// 有了它们，「点开搜索框→打字→清空／退格／Esc」这条链能在出图轮里整条跑完，
// 不必再去真的动他的桌面（2026-10-29 实测：合成按键会落进他正在用的 App）。
static bool IsKeyStep(const std::string& s) {
    return s.rfind("text:", 0) == 0 || s.rfind("key:", 0) == 0 || s.rfind("hold:", 0) == 0 ||
           s.rfind("wheel:", 0) == 0;
}
static ImGuiKey SeqKeyByName(const std::string& n) {
    if (n == "esc") return ImGuiKey_Escape;
    if (n == "enter") return ImGuiKey_Enter;
    if (n == "backspace") return ImGuiKey_Backspace;
    if (n == "tab") return ImGuiKey_Tab;
    return ImGuiKey_None;
}
// AGENTPING_CLICK_DELAY=毫秒：推迟序列的第一次按下。出图要等第二轮扫描（≥3s）才回读，
// 而回执只活 2.5s——不推迟就永远拍不到「复制成功」那条浮层（实测截图里只有选项没有回执）。
static double g_click_delay = []() {
    const char* e = getenv("AGENTPING_CLICK_DELAY");
    return e ? atof(e) / 1000.0 : 0.0;
}();

/// 真实指针为什么不取 io.MousePos：这块面板是系统浮层，指针在它上面时窗口往往不是 key，
/// GLFW 的 motion 回调只在窗口收到事件时才更新，浮层上实测会漏。Apple 侧直接问系统要全局
/// 指针位置再换算进窗口内容框——ImGui 的坐标系就是窗口的「点」尺寸（DisplaySize 取
/// glfwGetWindowSize，Retina 倍率走 DisplayFramebufferScale），而 CG 给的也是点，所以直接减。
/// 非 Apple 分支退回 io.MousePos（Linux 侧本机还没实机跑过，这条只是不阻断编译）。
/// 全局屏幕坐标的光标（y 向下，与 glfwGet/SetWindowPos 同一坐标系）。
/// 拖动窗口必须用它：窗口相对坐标在「窗口跟着动」时会自我反馈，一帧滞后就来回震荡。
static ImVec2 GlobalCursorNow() {
    ImVec2 p(-1.0e6f, -1.0e6f);
#ifdef __APPLE__
    CGEventRef ev = CGEventCreate(nullptr);
    if (ev) {
        const CGPoint g = CGEventGetLocation(ev);
        p = ImVec2((float)g.x, (float)g.y);
        CFRelease(ev);
    }
#endif
    return p;
}

static ImVec2 MousePos(const ImGuiIO& io) {
    ImVec2 p;
    // 序列还没走完就钉在当前这颗上；走完了钉在最后一颗（与单颗点击原本的行为一致：
    // 点完之后合成指针就留在那儿，出图轮的真指针另外被 g_shot_to 关掉）。
    if (!g_click_seq.empty()) {
        size_t i = g_click_at < (int)g_click_seq.size() ? (size_t)g_click_at : g_click_seq.size() - 1;
        while (i > 0 && IsKeyStep(g_click_seq[i])) i--;   // 键盘步不钉指针，停在上一颗鼠标上
        if (!IsKeyStep(g_click_seq[i]) && ResolveZone(g_click_seq[i].c_str(), p)) return p;
    }
    static const char* env = []() {
        const char* e = getenv("AGENTPING_HOVER");
        if (!e) e = getenv("AGENTPING_DOWN");
        return e;
    }();
    if (env && ResolveZone(env, p)) return p;
    if (g_shot_to) return ImVec2(-1.0e6f, -1.0e6f);   // 出图轮不许被真指针带跑，见 HandleInput 里那条
#ifdef __APPLE__
    if (g_win) {
        CGEventRef ev = CGEventCreate(nullptr);
        if (ev) {
            CGPoint g = CGEventGetLocation(ev);
            CFRelease(ev);
            int px, py;
            glfwGetWindowPos(g_win, &px, &py);
            return ImVec2((float)(g.x - px), (float)(g.y - py));
        }
    }
#endif
    return io.MousePos;
}

/// 每帧在绘制之前跑：拿上一帧登记的命中区算悬停/按下，把过渡目标推给 TxEval，
/// 顺带判一次点击。命中区是上一帧的几何，滞后一帧＝16ms，比 150ms 的过渡短一个数量级。
static void Utf8Append(std::string& s, unsigned int cp) {
    if (cp < 0x80) s.push_back((char)cp);
    else if (cp < 0x800) { s.push_back((char)(0xC0 | (cp >> 6))); s.push_back((char)(0x80 | (cp & 0x3F))); }
    else if (cp < 0x10000) {
        s.push_back((char)(0xE0 | (cp >> 12)));
        s.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
        s.push_back((char)(0x80 | (cp & 0x3F)));
    } else {
        s.push_back((char)(0xF0 | (cp >> 18)));
        s.push_back((char)(0x80 | ((cp >> 12) & 0x3F)));
        s.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
        s.push_back((char)(0x80 | (cp & 0x3F)));
    }
}
static void Utf8Pop(std::string& s) {
    if (s.empty()) return;
    size_t i = s.size() - 1;
    while (i > 0 && ((unsigned char)s[i] & 0xC0) == 0x80) i--;
    s.erase(i);
}

/// 逐码点过一段 UTF-8：丢掉控制字符与 Apple 的功能键私用区，遇换行就停（搜索框只收一行）。
template <typename F>
static void ForEachTextChar(const char* u8, F&& f) {
    for (const unsigned char* p = (const unsigned char*)u8; p && *p;) {
        unsigned int cp = 0;
        int n = 0;
        if (*p < 0x80) { cp = *p; n = 1; }
        else if ((*p & 0xE0) == 0xC0) { cp = *p & 0x1F; n = 2; }
        else if ((*p & 0xF0) == 0xE0) { cp = *p & 0x0F; n = 3; }
        else if ((*p & 0xF8) == 0xF0) { cp = *p & 0x07; n = 4; }
        else { ++p; continue; }
        for (int i = 1; i < n && p[i]; ++i) cp = (cp << 6) | (p[i] & 0x3F);
        p += n;
        if (cp == '\n' || cp == '\r') return;
        if (cp < 32 || cp == 127) continue;
        if (cp >= 0xF700 && cp <= 0xF8FF) continue;
        f(cp);
    }
}

/// ImGui 的按下态只靠 GLFW 回调翻转。面板没拿到 key 状态时，抬起事件会被派给前台那个 App，
/// 这一侧就永远停在「按住」——之后每帧都当按住看，点击整条链路再也不发火（2026-10-28 实拍：
/// 面板收得到按下、收不到抬起，放大镜点不开第二次）。所以每帧向系统问一次真实按键态。
/// 非 Apple 分支不补：X11/Wayland 的抬起事件派给按下那颗窗口（隐式抓取），这条漏不了。
static bool RealLeftDown() {
#ifdef __APPLE__
    return CGEventSourceButtonState(kCGEventSourceStateCombinedSessionState, kCGMouseButtonLeft);
#else
    return true;
#endif
}

#ifdef __APPLE__
// GLFW 把按键交给 AppKit 的输入法（interpretKeyEvents），字符只从 insertText 回来。
// 本机搜狗在这台机器上对「ImGui 裸视图」第一下按键后就连不上（IMKCFRunLoopWakeUpReliable
// 报错）：组词态挂住、永远不 commit——2026-10-28 实拍 z 之后 k 不进。所以这个视图的
// inputContext 仍被关掉（下方 NoInputContext）：键上的 characters 直接进队列。
//
// 2026-11-13 起中文输入不再指望这条路：两颗搜索框聚焦时垫一颗真 NSTextField
// （platform/textfield*），组词/候选窗/退格全原生——搜狗对正常文本框一直是好的，
// 当时坏的是「让 IME 附着在无文本控件的裸 GL 视图」这件事本身。原生框挂着时
// HandleInput 不再从字符队列取字（键全被字段吃掉），避免双写。
static IMP g_origKeyDown = nullptr;
static id NoInputContext(id, SEL) { return nil; }

// 常驻浮层在别的 App 前台时，macOS 会把第一下点击只当「激活进程」，不给这个视图送 mouseDown。
// 表现就是「图标点了没反应，得点第二次」。浮层本来就该一点即动，所以这颗视图收第一下点击。
static BOOL AcceptsFirstMouseOn(id, SEL, id) { return YES; }

static void KeyDownHook(id self, SEL _cmd, id ev) {
    ImGuiIO& io = ImGui::GetIO();
    const int before = io.InputQueueCharacters.Size;
    ((void (*)(id, SEL, id))g_origKeyDown)(self, _cmd, ev);
    if (io.InputQueueCharacters.Size != before) return;
    const unsigned long flags =
        ((unsigned long (*)(id, SEL))objc_msgSend)(ev, sel_registerName("modifierFlags"));
    if (flags & ((1UL << 20) | (1UL << 19) | (1UL << 18))) return;
    id s = ((id (*)(id, SEL))objc_msgSend)(ev, sel_registerName("characters"));
    const char* u8 =
        s ? ((const char* (*)(id, SEL))objc_msgSend)(s, sel_registerName("UTF8String")) : nullptr;
    if (!u8) return;
    ForEachTextChar(u8, [&](unsigned int cp) { io.AddInputCharacter(cp); });
}
#endif

/// 原生输入框的回调（main 起点装一次）：变化落回查询串，Enter/Esc 交还焦点。
static void FieldChanged(const char* text, int tag) {
    fprintf(stderr, "[输入框] 收字 tag=%d 「%s」\n", tag, text ? text : "");
    if (tag == 2) g_r31_toolq = text ? text : "";
    else g_r31_query = text ? text : "";
    g_relayout = true;
}
static void FieldDone(bool commit, int tag) {
    fprintf(stderr, "[输入框] 收工 tag=%d %s\n", tag, commit ? "回车" : "Esc");
    g_r31_focus = 0;
    g_relayout = true;
}

static void HandleInput(const ImGuiIO& io, double now) {
    ImVec2 mp = MousePos(io);
    // 原生搜索框跟帧：焦点换了就 show/hide，没换就跟着面板走（拖动/缩放各帧同步）。
    // 矩形由视图绘制那一帧登记（r31_views.inc 两处搜索框）。
    if (g_r31_focus != g_r31_field_tag) {
        fprintf(stderr, "[输入框] 焦点变化 focus=%d tag=%d rect_ok=%d\n",
                g_r31_focus, g_r31_field_tag, g_r31_field_rect_ok ? 1 : 0);
        if (g_r31_focus && g_r31_field_rect_ok) {
            const std::string& cur = (g_r31_focus == 2) ? g_r31_toolq : g_r31_query;
            ap_field_show(g_win, g_r31_field_rect[0], g_r31_field_rect[1],
                          g_r31_field_rect[2], g_r31_field_rect[3],
                          g_r31_field_ph.c_str(), cur.c_str(), g_r31_focus);
            g_r31_field_tag = g_r31_focus;
        } else if (!g_r31_focus) {
            ap_field_hide();
            g_r31_field_tag = 0;
        }
    } else if (g_r31_focus && g_r31_field_rect_ok) {
        ap_field_frame(g_win, g_r31_field_rect[0], g_r31_field_rect[1],
                       g_r31_field_rect[2], g_r31_field_rect[3]);
    }
    g_r31_field_rect_ok = false;   // 本帧的绘制重新登记
    // 框在收字时，点框外任何地方都算「交还焦点」（稿子的行为：点空白收输入框）。
    if (g_r31_focus && ap_field_active() && ImGui::IsMouseClicked(0)) {
        const bool inside = mp.x >= g_r31_field_rect[0] && mp.x < g_r31_field_rect[0] + g_r31_field_rect[2] &&
                            mp.y >= g_r31_field_rect[1] && mp.y < g_r31_field_rect[1] + g_r31_field_rect[3];
        if (!inside) g_r31_focus = 0;
    }
    // R31 的两个搜索框自己收字：面板不给控件焦点，字符从 ImGui 的输入队列取。
    // 原生框在挂时（ap_field_active）键全被 NSTextField 吃掉——组词/候选/退格都
    // 是原生的，这里不再从队列取字，避免双写；⌘V 也归原生框。
    bool escTaken = false;
    if (g_r31_focus && !ap_field_active()) {
        std::string& target = (g_r31_focus == 2) ? g_r31_toolq : g_r31_query;
        for (ImWchar c : io.InputQueueCharacters)
            if (c >= 32 && c != 127) Utf8Append(target, (unsigned int)c);
        // macOS 的 Cmd 在 ImGui 里落在 KeyCtrl 上（ImGuiMod_Ctrl 即 Cmd），两个都收。
        if ((io.KeySuper || io.KeyCtrl) && ImGui::IsKeyPressed(ImGuiKey_V)) {
            if (const char* clip = glfwGetClipboardString(g_win))
                ForEachTextChar(clip, [&](unsigned int cp) { Utf8Append(target, cp); });
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Backspace, true)) Utf8Pop(target);
        if (ImGui::IsKeyPressed(ImGuiKey_Escape) || ImGui::IsKeyPressed(ImGuiKey_Enter)) {
            g_r31_focus = 0;
            escTaken = true;   // 这一下归输入框：同帧不许再被下面「收搜索」那条吃掉
        }
        g_relayout = true;
    }
    // 稿子 app.js:177 的两条键盘路（「能补就补」档）：⌘/Ctrl+F 唤出搜索并聚焦；
    // Esc 在根屏收搜索、在子屏等于点「← 来处」。输入框收字时 Esc 仍归输入框。
    if (!g_r31_focus && !escTaken && ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        if ((g_view == 0 || g_view == 6 || g_view == 9) && g_r31_search) {
            g_r31_search = false;
            g_r31_query.clear();
            g_r31_focus = 0;
            g_relayout = true;
        } else if (g_view != 0 && g_view != 6 && g_view != 9) {
            Hit back_hit;
            back_hit.act = HIT_R31BACK;
            DoAction(back_hit, mp);
        }
    }
    if ((io.KeyCtrl || ImGui::IsKeyDown(ImGuiMod_Super)) && ImGui::IsKeyPressed(ImGuiKey_F)) {
        if (!g_r31_search) {
            g_r31_search = true;
            g_r31_trail.clear();
            GotoView(0);
        }
        g_r31_focus = 1;
        g_relayout = true;
    }
    // r20 的 .body 是个真滚动容器（overflow-y:auto 且滚动条隐藏），面板高度锁死 640。
    // 稿子那边由浏览器滚，这边只能自己算：滚轮一格 40pt（约三行正文），上限由绘制那一趟
    // 量出来（g_scrollMax，单趟绘制所以滞后一帧）。只有指针落在正文框里才响应——落在表头
    // 或标签栏上滚动会把内容推着走，那不是稿子的行为。
    if (io.MouseWheel != 0.0f && g_bodyValid[g_view] &&
        mp.x >= g_bodyTop[g_view].x && mp.x < g_bodyBot[g_view].x &&
        mp.y >= g_bodyTop[g_view].y && mp.y < g_bodyBot[g_view].y) {
        g_scrollTarget[g_view] = std::fmin(g_scrollMax[g_view],
                                           std::fmax(0.0f, g_scrollTarget[g_view] - io.MouseWheel * 40.0f));
        if (getenv("AGENTPING_USAGE_AUDIT"))
            printf("[usage-scroll] wheel=%.1f target=%.1f\n", io.MouseWheel, g_scrollTarget[g_view]);
    }
    // 取证轮要把长页（接线屏）的下半截拍下来，而合成指针不会滚滚轮：
    // 给一个「这一屏从多少偏移起画」的入口，只在 AGENTPING_SHOT 那轮生效。
    static const char* kScroll = getenv("AGENTPING_SCROLL");
    if (g_shot_to && kScroll) g_scroll[g_view] = g_scrollTarget[g_view] = std::atof(kScroll);
    static const char* kDown = getenv("AGENTPING_DOWN");
    bool down = g_shot_to ? false : io.MouseDown[0];
    // 出图轮只认合成输入：实测他人在桌面上的真点击会落在面板上（这块是系统浮层，340×993 占着
    // 右上角），一张「悬停」证据就这么被串成了「已读之后」。真指针照常驱动，只在拍图那一轮关掉。
    //
    // 一颗点击占 8 帧：第 1 帧按下，第 2 帧抬起，DoAction 在抬起之后的第 3 帧真发生
    // （见下面 g_was_down 那段），第 4~8 帧空转，让重摆行和 150ms 过渡都走完，
    // 下一颗才钉得到新版面而不是旧几何。
    if (!g_click_seq.empty() && g_click_at < (int)g_click_seq.size()) {
        // 等目标真的出现在命中区里再按：扫描落地前版面是空的，这时按下会落在空白上，
        // 八帧一过整条序列就被消耗光（实测「复制选项」的 toast 一直不来，日志里 0 次点击）。
        // 但只有按下 / 抬起 / 发火这三帧（gap 0–2）需要目标在场；之后五帧是冷却，
        // 点的若是「今日完成」这类一点就切屏的入口，目标在冷却期就没了，再要求它在场
        // 就会把 gap 冻在 3 上，整条序列永远走不完（实测连点三颗只发出第一颗）。
        // 另留一条兜底：目标 6 秒不出现就作废余下的颗，取证轮至少拍得出「走到哪算哪」那一屏。
        static double lastProgress = 0.0;
        static ImGuiKey seqHeld = ImGuiKey_None;
        const std::string& step = g_click_seq[(size_t)g_click_at];
        if (IsKeyStep(step) && now >= g_click_delay) {
            lastProgress = now;
            const size_t colon = step.find(':');
            const std::string kind = step.substr(0, colon);
            std::string arg = step.substr(colon + 1);
            int releaseAt = 1, frames = 8;
            if (kind == "hold") {
                const size_t c2 = arg.find(':');
                if (c2 != std::string::npos) { releaseAt = atoi(arg.c_str() + c2 + 1); arg.resize(c2); }
                frames = (std::max)(8, releaseAt + 2);
            }
            ImGuiIO& kio = ImGui::GetIO();
            if (g_click_gap == 0) {
                if (kind == "text")
                    ForEachTextChar(arg.c_str(), [&](unsigned int cp) { kio.AddInputCharacter(cp); });
                else if (kind == "wheel")
                    kio.AddMouseWheelEvent(0.0f, (float)atof(arg.c_str()));
                else if ((seqHeld = SeqKeyByName(arg)) != ImGuiKey_None)
                    kio.AddKeyEvent(seqHeld, true);
            } else if (seqHeld != ImGuiKey_None && g_click_gap >= releaseAt) {
                kio.AddKeyEvent(seqHeld, false);
                seqHeld = ImGuiKey_None;
            }
            if (g_click_gap >= frames - 1) {
                if (seqHeld != ImGuiKey_None) { kio.AddKeyEvent(seqHeld, false); seqHeld = ImGuiKey_None; }
                g_click_at++;
                g_click_gap = 0;
            } else {
                g_click_gap++;
            }
        } else {
        if (now < g_click_delay) lastProgress = now;   // 还在等 CLICK_DELAY 的那段不算「无进展」
        ImVec2 tp;
        const bool cooling = g_click_gap >= 3;
        const bool resolved = now >= g_click_delay &&
                              (cooling || (!g_hits.empty() &&
                                           ResolveZone(g_click_seq[g_click_at].c_str(), tp)));
        if (getenv("AGENTPING_CLICK_TRACE"))
            fprintf(stderr, "[序列] at=%d gap=%d resolved=%d mp=(%.0f,%.0f) press=%ld hits=%zu\n",
                    g_click_at, g_click_gap, resolved ? 1 : 0, mp.x, mp.y, g_press, g_hits.size());
        if (resolved) {
            lastProgress = now;
            down = (g_click_gap == 0);
            if (g_click_gap == 7) { g_click_at++; g_click_gap = 0; }
            else g_click_gap++;
        } else if (lastProgress > 0.0 && now - lastProgress > 6.0) {
            fprintf(stderr, "[点击] 「%s」6 秒未出现在命中区，序列作废\n",
                    g_click_seq[(size_t)g_click_at].c_str());
            fflush(stderr);
            g_click_at = (int)g_click_seq.size();
        }
        }
    } else if (kDown && !g_hits.empty()) {
        down = true;                    // 一直按着：稿子里这就是 :active，抬起才是一次点击
    }

    // 悬停与按下各自判自己的命中区：CSS 的 :hover/:active 会随祖先一起亮，
    // 所以行框的命中区天然包含它里面的按钮——逐区独立判包含，正好是这个语义。
    for (size_t i = 0; i < g_hits.size(); i++) {
        Hit& h = g_hits[i];
        bool inside = Inside(h, mp);
        // 选项那颗的 :hover 与 :active 抢的是同一个 transform：Tailwind 把 active 排在 hover 之后，
        // 所以按住时是 0.95 而不是 1.04×0.95。按住就不许再算悬停，否则按下态会停在 0.988。
        bool hov = inside && !(down && h.act == HIT_OPTION);
        TxEval(h.zid, hov ? 1.0f : 0.0f, now);
        if (h.act != HIT_LATER)          // 稍后那颗稿子里没有 active 缩放
            TxEval(h.zid | (1L << 40), inside && down ? 1.0f : 0.0f, now);
        // 开关／胶囊／分段的「开↔关」也走 150ms（稿子的 transition-colors 与 knob 的 transition-all）。
        // 必须挂另一个位：同一颗的悬停过渡已经占了 zid 本身，active 占了 bit40。
        if (h.act == HIT_SET)
            TxEval(h.zid | (1L << 41), h.state ? 1.0f : 0.0f, now);
    }
    // 命中区消失了（行被重扫挤掉、操作区收起了）也得退回 0，不然会亮在那儿不走。
    // 但「开↔关」那一位不许退：它是数据状态，不是指针状态。切到 pin 屏再切回来时
    // 设置屏的命中区消失过一轮，若一起归零，回来就会看见满屏开关自己从关补到开。
    for (auto& kv : g_tx)
        if (kv.second.seen != now && kv.second.target != 0.0f && !(kv.first & (1L << 41)))
            TxEval(kv.first, 0.0f, now);

    static bool poked = false;                  // 这一按已经叫过窗口，松开再复位
    if (!down) poked = false;
    if (down) {
        // 这块面板是常驻浮层（LSUIElement＋无边框窗口）。别的 App 在前台时点进来，
        // macOS 只把这一下当「激活进程」，GLFW 的窗口拿不到 key 状态——鼠标事件照收，
        // 键盘一个字节都不来：搜索框看着能点，其实打不出字（2026-10-28 实拍：连打 5 键，
        // 收字 0 次）。按下那一帧自己把窗口叫成 key，之后的按键与抬起才归这里。
        if (!poked && !g_shot_to) {
            poked = true;
            if (!glfwGetWindowAttrib(g_win, GLFW_FOCUSED)) glfwFocusWindow(g_win);
        }
        g_press = -1;
        for (size_t i = g_hits.size(); i-- > 0;)      // 从后往前：按钮登记在行之后，优先级天然高于行
            if (Inside(g_hits[i], mp)) {
                g_press = g_hits[i].zid;
                if (g_hits[i].act != HIT_SEARCHFIELD) g_r31_focus = 0;
                break;
            }
        if (getenv("AGENTPING_INPUT_TRACE")) {
            int wx = 0, wy = 0;
            glfwGetWindowPos(g_win, &wx, &wy);
            fprintf(stderr, "[输入] 按下 mp=(%.0f,%.0f) win=(%d,%d) press=%ld hits=%zu\n", mp.x,
                    mp.y, wx, wy, g_press, g_hits.size());
        }
    } else if (!g_was_down && !g_drag_moved) {
        for (size_t i = g_hits.size(); i-- > 0;)      // 抬起也得落在同一颗上才算一次点击
            if (g_hits[i].zid == g_press && Inside(g_hits[i], mp)) {
                if (g_hits[i].act == HIT_OPEN && g_hits[i].opt == 0 &&
                    !(g_open_last_zid == g_hits[i].zid && now - g_open_last_at < 0.5)) {
                    g_open_last_zid = g_hits[i].zid;   // 第一击：只记账，不动作（悬停高亮已给反馈）
                    g_open_last_at = now;
                } else {
                    g_open_last_zid = -1;
                    DoAction(g_hits[i], mp);
                }
                break;
            }
        g_press = -1;
    }
    g_was_down = down;
}

// 稿子 Viz.tsx 的 Spark，SessionRow 传的是 { data: spark, w: 32, h: 12, color: 行状态色 }：
// 24 个 15 分钟格 → 折线（stroke 1.25 圆角接头）+ 线下竖向渐变面积（色 34%→0%）+ 末端 ping 点。
// 渐变面积在 ImDrawList 里没有现成 API：按段切成梯形，四个顶点各自按自己的 y 取渐变色，
// 顶点色插值后整条渐变仍是逐像素线性的，和 SVG 的 linearGradient 同一形状。
static void DrawSpark(ImDrawList* dl, float x, float y, const std::vector<int>& data,
                      ImU32 color, double tn) {
    const float W = 32.0f, H = 12.0f;
    const int n = (int)data.size();
    if (n < 2 || n > 64) return;
    int lo = data[0], hi = data[0];
    for (int v : data) { if (v < lo) lo = v; if (v > hi) hi = v; }
    const float span = (float)(hi - lo ? hi - lo : 1);
    const float stepX = W / (float)(n - 1);
    ImVec2 pts[64];
    for (int i = 0; i < n; i++)
        pts[i] = ImVec2(x + (float)i * stepX,
                        y + H - 1.5f - (float)(data[i] - lo) / span * (H - 3.0f));
    auto grad = [&](float py) { return WithA(color, (int)(87.0f * (1.0f - (py - y) / H) + 0.5f)); };
    const float bot = y + H;
    for (int i = 0; i + 1 < n; i++) {
        dl->PrimReserve(6, 4);
        ImDrawIdx b = dl->_VtxCurrentIdx;
        for (int k : {0, 1, 2, 0, 2, 3}) dl->PrimWriteIdx(b + (ImDrawIdx)k);
        dl->PrimWriteVtx(pts[i], ImVec2(0, 0), grad(pts[i].y));
        dl->PrimWriteVtx(pts[i + 1], ImVec2(0, 0), grad(pts[i + 1].y));
        dl->PrimWriteVtx(ImVec2(pts[i + 1].x, bot), ImVec2(0, 0), grad(bot));
        dl->PrimWriteVtx(ImVec2(pts[i].x, bot), ImVec2(0, 0), grad(bot));
    }
    dl->AddPolyline(pts, n, color, 1.25f, ImDrawFlags_None);
    // 末端：r=2.6 的圈挂 anim-ping（1.9s，scale .5→2.3、opacity .75→0，70% 处到位后停住），
    // 上面再叠一颗 r=1.5 的实心点。SVG 上的 opacity="0.28" 是呈现属性，CSS 动画一跑就被覆盖，
    // 所以亮起的起点是 0.75 而不是 0.28×0.75。
    float ph = (float)std::fmod(tn, 1.9) / 1.9f;
    float e = ph < 0.7f ? ph / 0.7f : 1.0f;                  // 关键帧在 70% 到位后停住
    float eo = CssBezier(kEaseOut[0], kEaseOut[1], kEaseOut[2], kEaseOut[3], e);
    if (e < 1.0f)
        dl->AddCircleFilled(ImVec2(pts[n - 1].x, pts[n - 1].y), 2.6f * (0.5f + 1.8f * eo),
                            WithA(color, (int)(191.0f * (1.0f - eo))));
    dl->AddCircleFilled(ImVec2(pts[n - 1].x, pts[n - 1].y), 1.5f, color);
}

// 采集层的 ST_NEEDS_USER = 「这一轮以无错收尾、球回到你这边」，稿子里对应的胶囊是
// 「已完成」（--st-done），不是琥珀色的等待确认；琥珀只留给真卡在授权上的 ST_AWAIT。
static ImU32 StateColor(int st) {
    switch (st) {
        case ap::ST_AWAIT: return kStAwait;
        case ap::ST_NEEDS_USER: case ap::ST_RESTING: return kStDone;
        case ap::ST_QUEUED: return kStQueue;
        case ap::ST_FAILED: return kStFail;
        case ap::ST_WORKING: return kStRun;
        default: return kMutedFg;
    }
}
static const char* StateKey(int st) {
    switch (st) {
        case ap::ST_AWAIT: return "await_confirm";     // 等待确认
        case ap::ST_NEEDS_USER: case ap::ST_RESTING: return "st_done";
        case ap::ST_QUEUED: return "queued";
        case ap::ST_FAILED: return "failed";
        default: return "running";
    }
}

// 稿子 render.mjs 的 PIN_GROUPS：五组、按这个顺序，空组不摆。
// 组号枚举本身定义在 g_focus/g_shown 旁边（DoAction 也要用），这里只留取名的键表与映射。
static const char* const kGrpKey[G_N] = {"grp_await", "grp_run", "grp_queue", "grp_fail", "grp_done"};
static int GroupOf(int st) {
    switch (st) {
        case ap::ST_AWAIT: return G_AWAIT;
        case ap::ST_WORKING: return G_RUN;
        case ap::ST_QUEUED: return G_QUEUE;
        case ap::ST_FAILED: return G_FAIL;
        default: return G_DONE;      // 说完了、今天凉了的都进「今日已结束」
    }
}
static ImU32 GrpColor(int g) {
    switch (g) {
        case G_AWAIT: return kStAwait;
        case G_RUN: return kStRun;
        case G_QUEUE: return kStQueue;
        case G_FAIL: return kStFail;
        default: return kStDone;
    }
}
/// 「现在真要你动手」的硬判据：有正证的待授权（hook 亲口问的、或 Qoder 桌面 App 自己
/// 报的 waiting-user）＋ 异常中断。反推出来的那条（inferred）不算——它给不了正证。
/// 11-02 实拍误判就是这条漏的：一条跑了 240 秒的 git clone 被「tool_use 90 秒没回」
/// 反推成待授权，右缘于是摆出「待处理 1」，而同一分钟 Qoder 的 main.log 写着
/// runtimeState:"running"。这一条以后仍留在会话列表里，标「疑似等你授权」，
/// 但不进任何计数、不进待处理清单、不响铃（响铃那侧本来就拦着）。
static bool DemandsYou(const UIRow& r) {
    // 已读的不催（2026-11-13 用户重申「人看后就不展示」）：双击/ⓘ 看过即 ack，
    // 失败/授权卡从待处理退场——源头不变化就一直挂着、看过还挂着，等于惩罚来看的人。
    if (r.acked) return false;
    const int g = GroupOf(r.state);
    return g == G_FAIL || (g == G_AWAIT && !r.inferred);
}

// 逐码点量宽后贪心折行；超过 maxlines 就在最后一行补省略号。
// （整串反复量会随文本长度平方增长，常驻面板吃不消，所以先拆成单字再累加。）
/// 日韩文与全角标点按字断，拉丁词整体挪行——不然 "Notification" 会在中间被切两半。
static bool IsCjkCp(unsigned int cp) {
    return (cp >= 0x2E80 && cp <= 0x9FFF) || (cp >= 0xAC00 && cp <= 0xD7AF) ||
           (cp >= 0xF900 && cp <= 0xFAFF) || (cp >= 0xFF00 && cp <= 0xFFEF) ||
           (cp >= 0x20000 && cp <= 0x2FA1F);
}

static std::vector<std::string> WrapLines(const std::string& s, float maxw, int locale, int tier, int maxlines) {
    auto cps = DecodeUTF8(s.c_str());
    struct Tok { std::string s; float w; bool space; };
    std::vector<Tok> toks;
    bool pending_space = false;
    std::string run;
    auto flush_run = [&]() {
        if (run.empty()) return;
        toks.push_back({run, TextWidth(run, locale, tier), pending_space});
        pending_space = false;
        run.clear();
    };
    auto cp_at = [&](size_t i) {
        unsigned int cp = cps[i];
        char buf[5] = {}; size_t n = 0;
        if (cp < 0x80) buf[n++] = (char)cp;
        else if (cp < 0x800) { buf[n++] = (char)(0xC0 | (cp >> 6)); buf[n++] = (char)(0x80 | (cp & 0x3F)); }
        else if (cp < 0x10000) { buf[n++] = (char)(0xE0 | (cp >> 12)); buf[n++] = (char)(0x80 | ((cp >> 6) & 0x3F));
                                 buf[n++] = (char)(0x80 | (cp & 0x3F)); }
        else { buf[n++] = (char)(0xF0 | (cp >> 18)); buf[n++] = (char)(0x80 | ((cp >> 12) & 0x3F));
               buf[n++] = (char)(0x80 | ((cp >> 6) & 0x3F)); buf[n++] = (char)(0x80 | (cp & 0x3F)); }
        return std::string(buf, n);
    };
    for (size_t i = 0; i < cps.size(); i++) {
        const unsigned int cp = cps[i];
        if (cp == ' ') { flush_run(); pending_space = true; continue; }
        if (IsCjkCp(cp)) {
            flush_run();
            const std::string ch = cp_at(i);
            toks.push_back({ch, TextWidth(ch, locale, tier), pending_space});
            pending_space = false;
            continue;
        }
        run += cp_at(i);
    }
    flush_run();

    std::vector<std::string> out;
    std::string line; float lw = 0;
    const float spaceW = TextWidth(" ", locale, tier);
    auto push = [&]() {
        if (!line.empty()) out.push_back(line);
        line.clear(); lw = 0;
    };
    for (size_t i = 0; i < toks.size(); i++) {
        const Tok& t = toks[i];
        const float need = (line.empty() ? 0.0f : (t.space ? spaceW : 0.0f)) + t.w;
        if (!line.empty() && lw + need > maxw && (int)out.size() < maxlines - 1) {
            push();
            if ((int)out.size() == maxlines - 1) {   // 已到最后一行的位置：剩下的按行宽裁
                std::string rest = t.s;
                for (size_t j = i + 1; j < toks.size(); j++) rest += (toks[j].space ? " " : "") + toks[j].s;
                out.push_back(ClipToWidth(rest, maxw, locale, tier));
                return out;
            }
        }
        if (line.empty() && t.w > maxw) {            // 单个词就比行宽还长：裁掉并另起一行
            out.push_back(ClipToWidth(t.s, maxw, locale, tier));
            if ((int)out.size() >= maxlines) return out;
            continue;
        }
        if (line.empty()) { line = t.s; lw = t.w; }
        else {
            if (t.space) { line += ' '; lw += spaceW; }
            line += t.s; lw += t.w;
        }
    }
    push();
    if ((int)out.size() > maxlines) out.resize(maxlines);
    return out;
}

// 一张会话卡 = 左侧状态条 + 头像环 + 标题/状态胶囊 + 项目/时间
//             +（有原文才画的）引用块 +（hook 给了选项才画的）选项行 +（排队中才有的）队列胶囊与打字点
//             +（正在跑才画的）进度槽与活跃度折线
// draw=false 只回高度，供上层判断这张还放不放得下。
static const float kOptGap = 6.0f;               // 选项行 mt-[6px] + gap-1.5
static const float kOptH = kTierPx[T_FAIL] + 2 * 2.0f + 2 * 1.0f;   // 16.5：行高取 MiniBtn（leading-none 10.5 + py-[2px] + 上下 1px 边），比选项胶囊高 1pt
static const float kQueueGap = 6.0f, kQueueH = kPillH;    // 队列行 mt-6 + 一颗 Pill
static const float kTrackGap = 7.0f;                       // 进度槽行 mt-[7px]
static const float kTrackH = kTierPx[T_TURNS] * 1.5f;      // 16.5：这一行最高的是「N 轮」（11 × body 1.5），5px 槽在它里面居中
static const float kFailGap = 6.0f;                        // 失败原文行 mt-[6px]
static const float kFailLine = kTierPx[T_FAIL] * 1.5f;     // 15.75：truncate 的 mono 10.5，行框按 body 1.5

// ─────────────────────────────────────────────────────────────────────────────
// r20 的接线／提问详情／授权详情／历史四屏。
// 版式逐条对着 interaction.src.html：屏头 → 来源卡 → 正文 → 键值行 → 脚注 → 整宽按钮。
// 只摆活数据：没有提问原文就整块不画、今天没有完成会话就不摆轨卡，不放「演示」占位。
// ─────────────────────────────────────────────────────────────────────────────
static const int kHistRow = 95;        // 历史翻页那条入口占 95：避开 90..94 的导航位
static const int kHookRowBase = 300;   // 接线行占 300..305，与 SetCtl 的 0..7 不撞

static const char* ViewTag(int v) {
    switch (v) {
        case 1: return "set";
        case 2: return "setup";
        case 3: return "det";
        case 4: return "perm";
        case 5: return "hist";
        case 6: return "usage";
        case 7: return "account";
        case 8: return "tools";
        case 9: return "claims";
        default: return "pin";
    }
}
static const char* ViewName(int v) {
    switch (v) {
        case 1: return "设置";
        case 2: return "接线";
        case 3: return "会话详情";
        case 4: return "授权详情";
        case 5: return "完成记录";
        case 6: return "用量与额度";
        case 7: return "工具用量";
        case 8: return "全部工具";
        case 9: return "权益领取";
        default: return "会话总览";
    }
}

/// 接线状态每 2 秒重探一次：读两份小配置，够便宜；点「写入」后立刻强制重探。
/// 用 glfwGetTime 而不是 tn —— 取证时 AGENTPING_TN 会把动画钟冻住，冻住的钟不能拿来判缓存过期。
static void RefreshHooks(bool force) {
    const double now = glfwGetTime();
    if (!force && g_hooks_at >= 0 && now - g_hooks_at < 2.0) return;
    g_hooks = ap::probe_hooks();
    g_hooks_at = now;
}
/// 有可修的接线问题才在导航那颗上点灯：脚本路径失效，或某家能写却还没接。
static bool HookAttention() {
    for (const auto& h : g_hooks) {
        if (h.stale) return true;
        if (h.supported && !h.installed && !h.occupied) return true;
    }
    return false;
}
static const ap::HookAgent* HookOf(const char* id) {
    for (const auto& h : g_hooks) if (h.id == id) return &h;
    return nullptr;
}
static const Tool* AgentTool(const char* id) {
    for (const auto& t : g_pd.tools) if (t.id == id) return &t;
    return nullptr;
}
static std::string TildePath(const std::string& p) {
    const char* h = getenv("HOME");
    if (h && *h) {
        std::string home = h;
        if (p.compare(0, home.size(), home) == 0) return "~" + p.substr(home.size());
    }
    return p;
}
static void Toast(const std::string& a, const std::string& b, bool go) {
    g_toast = a;
    g_toast_sub = b;
    g_toast_at = glfwGetTime();
    g_toast_go = go;
    g_toast_icon = 3;
}
static void DrawCheck(ImDrawList* dl, float x, float cy, ImU32 col, float s = 1.0f) {
    dl->AddLine(ImVec2(x - 4.5f * s, cy), ImVec2(x - 1.2f * s, cy + 3.2f * s), col, 1.5f * s);
    dl->AddLine(ImVec2(x - 1.2f * s, cy + 3.2f * s), ImVec2(x + 5.0f * s, cy - 3.6f * s), col, 1.5f * s);
}
static void CopyGlyph(ImDrawList* dl, float x, float cy, ImU32 col, ImU32 bg) {
    dl->AddRect(ImVec2(x, cy - 5.0f), ImVec2(x + 7.0f, cy + 3.0f), col, 1.5f, 0, 1.0f);
    dl->AddRectFilled(ImVec2(x + 3.0f, cy - 3.0f), ImVec2(x + 10.5f, cy + 5.0f), bg, 1.5f);
    dl->AddRect(ImVec2(x + 3.0f, cy - 3.0f), ImVec2(x + 10.5f, cy + 5.0f), col, 1.5f, 0, 1.0f);
}
/// 屏头：左上角微标签写这一屏叫什么，右沿一颗「返回」。四屏共用同一个落点。
static float ScreenHeader(ImDrawList* dl, float L, float R, float cy, int loc, const char* titleKey) {
    const float track = kTierPx[T_MLBL] * 0.16f;
    const float pw = GhostPillW("back", loc);
    DrawTextRun(dl, L, CellTop(cy, kSegH, kHead10Line, T_MLBL, loc),
                UpAscii(T(titleKey, loc)), loc, kStIdle, T_MLBL, track);
    GhostPill(dl, R - pw, cy, pw, loc, "back", Zid(loc, kNavRow, HIT_BACK, 0));
    AddHit(g_hits, R - pw, cy, R, cy + kSegH, HIT_BACK, kNavRow, 0, loc, T("back", loc), 0);
    return cy + kSegH + kSectionGap;
}
static void StepBadge(ImDrawList* dl, float x, float cy, int num, bool done, int loc) {
    const float r = 9.0f;
    if (done) dl->AddCircleFilled(ImVec2(x + r, cy), r, WithA(kStDone, 30));
    dl->AddCircle(ImVec2(x + r, cy), r - 0.5f, WithA(done ? kStDone : kStIdle, done ? 150 : 90), 20, 1.0f);
    if (done) { DrawCheck(dl, x + r, cy, kStDone, 0.8f); return; }
    char b[8]; snprintf(b, sizeof b, "%d", num);
    DrawTextRun(dl, x + r - TextWidth(b, loc, T_MLBL) * 0.5f, TextMid(cy, T_MLBL, loc), b, loc, kStIdle, T_MLBL);
}
static float MiniBtnW(const char* key, int loc) {
    return 2 * 7.0f + 2 * 1.0f + TextWidth(T(key, loc), loc, T_BTN);
}
static void MiniBtn(ImDrawList* dl, float x, float y, const char* key, int loc, long z) {
    const float w = MiniBtnW(key, loc), h = 20.0f;
    const float hv = TxPeek(z);
    dl->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h),
                      MixA(WithA(kPrimary, 22), WithA(kPrimary, 40), hv), 5.0f);
    dl->AddRect(ImVec2(x + 0.5f, y + 0.5f), ImVec2(x + w - 0.5f, y + h - 0.5f),
                WithA(kPrimary, (int)(90 + 80 * hv)), 5.0f, 0, 1.0f);
    const std::string lab = T(key, loc);
    DrawTextRun(dl, x + (w - TextWidth(lab, loc, T_BTN)) * 0.5f, TextMid(y + h * 0.5f, T_BTN, loc),
                lab, loc, kPrimary, T_BTN);
}
/// 一行「键 74pt ＋ 值折两行」，上沿一条 hairline。值来自磁盘，长度不设防。
static float KvRow(ImDrawList* dl, float L, float R, float y, const char* key, const std::string& value,
                   int loc, bool hairTop) {
    const float keyW = 74.0f, padY = 7.0f, lineH = kTierPx[T_SM] * 1.5f;
    // 空值整行不画：行高只有 14pt，硬画一条空键值会和下一条压在同一行（实测「项目」压在
    // 「来源」上）。没有这个字段就当作没有这一行，不拿空串占位。
    if (value.empty()) return 0.0f;
    if (hairTop) dl->AddLine(ImVec2(L, y), ImVec2(R, y), kHair, 1.0f);
    auto lines = WrapLines(value, R - (L + keyW), loc, T_SM, 2);
    float yy = y + padY;
    DrawTextRun(dl, L, TextTop(yy, lineH, T_SM, loc), T(key, loc), loc, kStIdle, T_SM);
    for (const auto& ln : lines) {
        DrawTextRun(dl, L + keyW, TextTop(yy, lineH, T_SM, loc), ln, loc, kFg, T_SM);
        yy += lineH;
    }
    return (yy - y) + padY;
}
/// 详情两屏顶上的来源卡：头像、名字、项目·会话号，右沿一颗状态点＋状态词。
static float SourceCard(ImDrawList* dl, float L, float R, float y, const UIRow& row,
                        const char* statusKey, ImU32 statusCol, int loc) {
    const float h = 44.0f;
    dl->AddRectFilled(ImVec2(L, y), ImVec2(R, y + h), kSurface1, 10.0f);
    dl->AddRect(ImVec2(L + 0.5f, y + 0.5f), ImVec2(R - 0.5f, y + h - 0.5f), kHair, 10.0f, 0, 1.0f);
    const float acx = L + 12.0f + 11.0f, acy = y + h * 0.5f;
    GradCircle(dl, ImVec2(acx, acy), 11.0f, WithA(row.hue, 66), WithA(row.hue, 20), WithA(row.hue, 140));
    DrawTextRun(dl, acx - TextWidth(row.initial, loc, T_GLYPH9) * 0.5f, TextMid(acy, T_GLYPH9, loc),
                row.initial, loc, row.hue, T_GLYPH9);
    const std::string st = T(statusKey, loc);
    const float stw = TextWidth(st, loc, T_MLBL) + 12.0f;
    const float rx = R - 12.0f;
    const float tx = acx + 11.0f + 8.0f;
    const float nameLine = kTierPx[T_TOOL] * 1.5f, subLine = kTierPx[T_MICRO] * 1.5f;
    DrawTextRun(dl, tx, y + 6.0f, ClipToWidth(row.agent, rx - stw - 8.0f - tx, loc, T_TOOL),
                loc, kFg, T_TOOL);
    std::string sub = row.project + (row.native_id.empty() ? "" : " · " + row.native_id);
    DrawTextRun(dl, tx, y + 6.0f + nameLine, ClipToWidth(sub, rx - 8.0f - tx, loc, T_MICRO),
                loc, kMutedFg, T_MICRO);
    dl->AddCircleFilled(ImVec2(rx - stw + 3.0f, acy), 3.0f, statusCol);
    DrawTextRun(dl, rx - stw + 9.0f, TextMid(acy, T_MLBL, loc), st, loc, statusCol, T_MLBL);
    return h;
}
static float GoButton(ImDrawList* dl, float L, float R, float y, const std::string& text, int loc,
                      const UIRow& row) {
    const float h = 32.0f;
    const long z = Zid(loc, 200, HIT_JUMP, 0);
    const float hv = TxPeek(z);
    dl->AddRectFilled(ImVec2(L, y), ImVec2(R, y + h),
                      MixA(WithA(kPrimary, 22), WithA(kPrimary, 40), hv), 8.0f);
    dl->AddRect(ImVec2(L + 0.5f, y + 0.5f), ImVec2(R - 0.5f, y + h - 0.5f),
                WithA(kPrimary, (int)(90 + 80 * hv)), 8.0f, 0, 1.0f);
    DrawTextRun(dl, (L + R - TextWidth(text, loc, T_LABEL)) * 0.5f, TextMid(y + h * 0.5f, T_LABEL, loc),
                text, loc, kPrimary, T_LABEL);
    AddHit(g_hits, L, y, R, y + h, HIT_JUMP, 200, 0, row, loc, text);
    return h;
}
/// 历史轨上的时刻用本机时区，与面板其它「多久以前」同一把钟。
static std::string ClockOf(double epoch) {
    std::time_t t = (std::time_t)epoch;
    std::tm tv;
    localtime_r(&t, &tv);
    char b[8];
    snprintf(b, sizeof b, "%02d:%02d", tv.tm_hour, tv.tm_min);
    return b;
}

// ── 接线屏 ──────────────────────────────────────────────────────────────────
// 两步照 r20：第一步是只读检测（每条路径与今日会话数都来自这一轮 scan），
// 第二步把 Notification 钩子写进 CLI 配置。写入由 hook_install.cpp 干，写前备份、原子落盘；
// 面板这边的按钮只负责「叫他写」并把成败回执摆出来。
static float drawSetup(ImDrawList* dl, float L, float R, float maxBot, int loc, float cy) {
    const float track = kTierPx[T_MLBL] * 0.16f;
    cy = ScreenHeader(dl, L, R, cy, loc, "nav_setup");

    // 开场：一句它做什么，一句为什么要接两步（稿子的 hero 没有图，这里也不摆假图）
    {
        const float lineH = kTierPx[T_TITLE] * 1.5f;
        DrawTextRun(dl, L, cy, T("setup_hero", loc), loc, kFg, T_TITLE);
        cy += lineH + 4.0f;
        for (const auto& ln : WrapLines(T("setup_lead", loc), R - L, loc, T_SM, 3)) {
            DrawTextRun(dl, L, cy, ln, loc, kMutedFg, T_SM);
            cy += kTierPx[T_SM] * 1.5f;
        }
        cy += 10.0f;
    }

    static const struct { const char* id; const char* path; } kDetect[] = {
        {"qoder", "~/.qoder/projects"},
        {"claude", "~/.claude/projects"},
        {"codex", "~/.codex/sessions"},
        {"zcode", "~/.zcode/cli/db/db.sqlite"},
        {"workbuddy", "~/.workbuddy/workbuddy.db"},
        {"opencode", "~/.local/share/opencode/opencode.db"},
        {"gemini", "~/Library/Caches/com.google.GeminiMacOS/Logs"},
        {"antigravity", "~/.gemini/antigravity/daemon"},
    };
    int avail = 0;
    for (const auto& d : kDetect) {
        const Tool* t = AgentTool(d.id);
        if (t && t->available) avail++;
    }

    auto stepHead = [&](const char* key, int num, const std::string& right, bool done) {
        StepBadge(dl, L, cy + 9.0f, num, done, loc);
        DrawTextRun(dl, L + 26.0f, CellTop(cy, 18.0f, kHead10Line, T_LABEL, loc),
                    T(key, loc), loc, kFg, T_LABEL);
        if (!right.empty())
            DrawTextRight(dl, R, CellTop(cy, 18.0f, kHead10Line, T_MLBL, loc), right, loc, kStIdle, T_MLBL);
        cy += 18.0f + 6.0f;
    };
    char av[32];
    snprintf(av, sizeof av, T("setup_avail", loc), avail);
    stepHead("setup_step1", 1, av, avail > 0);

    for (int i = 0; i < (int)(sizeof kDetect / sizeof kDetect[0]); i++) {
        const Tool* t = AgentTool(kDetect[i].id);
        const std::string name = t ? t->name : kDetect[i].id;
        const std::string initial = t ? t->initial : InitialOf(kDetect[i].id);
        const ImU32 hue = t ? t->hue : kMutedFg;
        const bool ok = t && t->available && !t->unreadable && !t->quiet;
        std::string st;
        ImU32 stc = kStIdle;
        if (!t || !t->available) st = T("absent", loc);
        else if (t->unreadable) { st = T("unreadable", loc); stc = WithA(kStFail, 210); }
        else if (t->quiet) st = T("quiet_agents", loc);
        else {
            char nb[48];
            snprintf(nb, sizeof nb, T("det_sess_n", loc), t->rows);
            st = nb;
            stc = kStDone;
        }
        if (i) dl->AddLine(ImVec2(L, cy), ImVec2(R, cy), kHair, 1.0f);
        const float acx = L + 9.0f, acy = cy + 16.0f;
        GradCircle(dl, ImVec2(acx, acy), 8.0f, WithA(hue, t ? 60 : 24), WithA(hue, t ? 18 : 8),
                   WithA(hue, t ? 130 : 60));
        DrawTextRun(dl, acx - TextWidth(initial, loc, T_GLYPH9) * 0.5f, TextMid(acy, T_GLYPH9, loc),
                    initial, loc, t && t->available ? hue : kStIdle, T_GLYPH9);
        const float stw = TextWidth(st, loc, T_MLBL) + (ok ? 10.0f : 0.0f);
        const float sx = R - 8.0f - stw;
        if (ok) DrawCheck(dl, sx + 2.0f, acy, kStDone, 0.7f);
        DrawTextRun(dl, sx + (ok ? 10.0f : 0.0f), TextMid(acy, T_MLBL, loc), st, loc, stc, T_MLBL);
        DrawTextRun(dl, L + 22.0f, cy + 3.0f, ClipToWidth(name, sx - 8.0f - (L + 22.0f), loc, T_TOOL),
                    loc, kFg, T_TOOL);
        DrawTextRun(dl, L + 22.0f, cy + 17.0f,
                    MiddleClipPath(kDetect[i].path, sx - 8.0f - (L + 22.0f), loc, T_MICRO),
                    loc, kMutedFg, T_MICRO);
        cy += 32.0f;
    }
    cy += 12.0f;

    stepHead("setup_step2", 2, "hook", false);
    for (const auto& ln : WrapLines(T("setup_hooknote", loc), R - L, loc, T_SM, 4)) {
        DrawTextRun(dl, L, cy, ln, loc, kMutedFg, T_SM);
        cy += kTierPx[T_SM] * 1.5f;
    }
    cy += 6.0f;

    static const char* kWrite[] = {"claude", "qoder", "codex"};
    for (int i = 0; i < 3; i++) {
        const ap::HookAgent* h = HookOf(kWrite[i]);
        const Tool* t = AgentTool(kWrite[i]);
        const std::string name = h ? h->name : (t ? t->name : kWrite[i]);
        const std::string initial = t ? t->initial : InitialOf(kWrite[i]);
        const ImU32 hue = t ? t->hue : HueFor(name);
        ImU32 dot = kStIdle;
        const char* stKey = "setup_none";
        if (h && h->occupied) { dot = kStAwait; stKey = "setup_occupied"; }
        else if (h && h->stale) { dot = kStAwait; stKey = "setup_stale"; }
        else if (h && h->installed) { dot = kStDone; stKey = "setup_ok"; }
        else if (h && !h->supported) { dot = kStIdle; stKey = "setup_manual"; }
        const bool btn = h && h->supported;
        const char* btnKey = (h && (h->installed || h->stale)) ? "setup_rewrite" : "setup_install";
        const float bw = btn ? MiniBtnW(btnKey, loc) : 0.0f;
        const float acx = L + 10.0f, acy = cy + 21.0f;
        GradCircle(dl, ImVec2(acx, acy), 9.0f, WithA(hue, 60), WithA(hue, 18), WithA(hue, 130));
        DrawTextRun(dl, acx - TextWidth(initial, loc, T_GLYPH9) * 0.5f, TextMid(acy, T_GLYPH9, loc),
                    initial, loc, hue, T_GLYPH9);
        const float rx = btn ? R - 8.0f - bw : R - 8.0f;   // 按钮左沿
        const std::string st = T(stKey, loc);
        // 状态列宽按「到按钮左边为止」算，不再钉死 80pt：意/德的状态词更长，
        // 钉死会把「Script mancante」裁成半句。名字的右界让到状态左侧，免得两列压字。
        const float stRight = btn ? rx - 6.0f : R - 8.0f;
        const std::string stShown =
            btn ? ClipToWidth(st, stRight - (L + 26.0f) - 8.0f, loc, T_MICRO) : st;
        const float nameRight = btn ? stRight - TextWidth(stShown, loc, T_MICRO) - 10.0f : rx - 8.0f;
        DrawTextRun(dl, L + 26.0f, cy + 5.0f, ClipToWidth(name, nameRight - (L + 26.0f), loc, T_TOOL),
                    loc, kFg, T_TOOL);
        DrawTextRun(dl, L + 26.0f, cy + 22.0f,
                    MiddleClipPath(h ? TildePath(h->config) : std::string(), rx - 6.0f - (L + 26.0f), loc, T_MICRO),
                    loc, kMutedFg, T_MICRO);
        if (btn) {
            const long z = Zid(loc, kHookRowBase + i, HIT_HOOKINST, 0);
            DrawTextRight(dl, stRight, cy + 5.0f, stShown, loc, dot, T_MICRO);
            MiniBtn(dl, R - 8.0f - bw, cy + 11.0f, btnKey, loc, z);
            Hit hh;
            hh.x0 = R - 8.0f - bw; hh.y0 = cy + 11.0f; hh.x1 = R - 8.0f; hh.y1 = cy + 31.0f;
            hh.act = HIT_HOOKINST; hh.row = kHookRowBase + i; hh.zid = z;
            hh.agent_id = kWrite[i]; hh.title = name; hh.label = T(btnKey, loc);
            g_hits.push_back(hh);
        } else {
            dl->AddCircleFilled(ImVec2(R - 8.0f - TextWidth(st, loc, T_MLBL), cy + 5.0f + kHead10Line * 0.5f),
                                3.0f, dot);
            DrawTextRight(dl, R - 8.0f, cy + 5.0f, st, loc, dot, T_MICRO);
        }
        cy += 42.0f;
    }
    cy += 2.0f;
    for (const auto& ln : WrapLines(T("setup_nohook", loc), R - L, loc, T_MICRO, 2)) {
        DrawTextRun(dl, L, cy, ln, loc, kMicro, T_MICRO);
        cy += kTierPx[T_MICRO] * 1.5f;
    }
    cy += 6.0f;

    // 第三步：辅助功能。会话级那一跳（点 Qoder 托盘里的条目、点 ZCode 侧栏里的任务行）
    // 全靠这一档，不授权就只能把 App 带到前台。Linux 上 ap_ax_trusted 返回 4＝不适用，
    // 整块不画：显示成「未授权」是催他去拨一个这儿根本不存在的开关。
    char axr[192];
    const int axrc = ap_ax_trusted(0, axr, (int)sizeof axr);
    if (axrc != 4) {
        const bool axok = axrc == 0;
        stepHead("setup_step3", 3, T(axok ? "setup_ax_on" : "setup_ax_off", loc), axok);
        for (const auto& ln : WrapLines(T("setup_axnote", loc), R - L, loc, T_SM, 3)) {
            DrawTextRun(dl, L, cy, ln, loc, kMutedFg, T_SM);
            cy += kTierPx[T_SM] * 1.5f;
        }
        cy += 6.0f;
        if (!axok) {
            const float bw = MiniBtnW("setup_ax_go", loc);
            const long z = Zid(loc, kHookRowBase + 6, HIT_AXGO, 0);
            MiniBtn(dl, R - 8.0f - bw, cy, "setup_ax_go", loc, z);
            Hit hh;
            hh.x0 = R - 8.0f - bw; hh.y0 = cy; hh.x1 = R - 8.0f; hh.y1 = cy + 20.0f;
            hh.act = HIT_AXGO; hh.row = kHookRowBase + 6; hh.zid = z;
            hh.label = T("setup_ax_go", loc);
            g_hits.push_back(hh);
            cy += 20.0f + 6.0f;
        }
    }

    // 下面三块是解释性的，屏幕真矮时按「路径 → 备份说明 → 等待」的顺序让位，
    // 不挤掉上面的检测与写入按钮（那两块才是这一屏要干的事）。
    const float boxH = 46.0f;
    if (cy + boxH <= maxBot) {
        dl->AddRectFilled(ImVec2(L, cy), ImVec2(R, cy + boxH), kSurface2, 8.0f);
        dl->AddRect(ImVec2(L + 0.5f, cy + 0.5f), ImVec2(R - 0.5f, cy + boxH - 0.5f), Over(kSurface2, kHair),
                    8.0f, 0, 1.0f);
        const float lx = L + 10.0f, ly = cy + 8.0f;
        const char* labels[2] = {"setup_writer", "setup_inbox"};
        const std::string vals[2] = {TildePath(ap::hook_script_path()), TildePath(ap::hook_inbox_dir())};
        for (int i = 0; i < 2; i++) {
            const std::string lab = T(labels[i], loc);
            DrawTextRun(dl, lx, ly + i * 16.0f, lab, loc, kStIdle, T_MICRO);
            const float px = lx + TextWidth(lab, loc, T_MICRO) + 8.0f;
            DrawTextRun(dl, px, ly + i * 16.0f,
                        MiddleClipPath(vals[i], R - 10.0f - px, loc, T_MICRO), loc, kFg, T_MICRO);
        }
        cy += boxH + 8.0f;
    }
    // 这句在德/意/日比中文长一截：一行放不下就折成两行，不裁半句。
    const auto noteLines = WrapLines(T("setup_note", loc), R - L, loc, T_MICRO, 2);
    const float noteH = kTierPx[T_MICRO] * 1.5f * (float)noteLines.size();
    if (cy + noteH <= maxBot) {
        for (const auto& ln : noteLines) {
            DrawTextRun(dl, L, cy, ln, loc, kMicro, T_MICRO);
            cy += kTierPx[T_MICRO] * 1.5f;
        }
        cy += 8.0f;
    }
    const float waitH = kTierPx[T_SM] * 1.5f * 2.0f + 8.0f;
    if (cy + waitH <= maxBot) {
        const double tn = glfwGetTime();
        const float e = PingK(std::fmod(tn, 1.9), 1.9f, kEaseInOut);
        dl->AddCircleFilled(ImVec2(L + 4.0f, cy + 7.0f), 3.0f, WithA(kPrimary, (int)(120 + 120 * e)));
        dl->AddCircleFilled(ImVec2(L + 4.0f, cy + 7.0f), 6.0f, WithA(kPrimary, (int)(10 + 30 * e)));
        for (const auto& ln : WrapLines(T("setup_wait", loc), R - (L + 16.0f), loc, T_SM, 2)) {
            DrawTextRun(dl, L + 16.0f, cy, ln, loc, kMutedFg, T_SM);
            cy += kTierPx[T_SM] * 1.5f;
        }
        cy += 8.0f;
    }
    return cy;
}

// ── 提问详情 ────────────────────────────────────────────────────────────────
static float drawDetail(ImDrawList* dl, float L, float R, float maxBot, int loc, float cy) {
    const float track = kTierPx[T_MLBL] * 0.16f;
    cy = ScreenHeader(dl, L, R, cy, loc, "det_title");
    const UIRow* r = SelectedRow(g_sel_key);
    if (!r) {
        DrawTextRun(dl, L, cy, T("det_empty", loc), loc, kMutedFg, T_SM);
        return cy + kTierPx[T_SM] * 1.5f;
    }
    const bool asks = RowAsksQuestion(*r);
    cy += SourceCard(dl, L, R, cy, *r,
                     asks ? "in_wait" : (r->inferred ? "suspect_await" : "await_confirm"),
                     asks ? kStRun : kStAwait, loc) + 10.0f;

    const std::string q = r->question.empty() ? r->title : r->question;
    const float qLine = kTierPx[T_HERO] * 1.5f;
    for (const auto& ln : WrapLines(q, R - L, loc, T_HERO, 5)) {
        DrawTextRun(dl, L, cy, ln, loc, kFg, T_HERO);
        cy += qLine;
    }
    cy += 8.0f;

    if (!r->options.empty()) {
        char ol[32];
        snprintf(ol, sizeof ol, T("det_opt_count", loc), (int)r->options.size());
        DrawTextRun(dl, L, cy, ol, loc, kStIdle, T_MLBL, track);
        cy += kHead10Line + 6.0f;
        for (size_t i = 0; i < r->options.size() && i < 4; i++) {
            const long z = Zid(loc, (int)i, HIT_COPY, 0);
            const float hv = TxPeek(z);
            dl->AddRectFilled(ImVec2(L, cy), ImVec2(R, cy + 34.0f),
                              MixA(kSurface1, kSurface2, hv), 8.0f);
            dl->AddRect(ImVec2(L + 0.5f, cy + 0.5f), ImVec2(R - 0.5f, cy + 33.5f), kHair, 8.0f, 0, 1.0f);
            dl->AddRectFilled(ImVec2(L + 8.0f, cy + 9.0f), ImVec2(L + 24.0f, cy + 25.0f), kSurface2, 4.0f);
            char kn[8];
            snprintf(kn, sizeof kn, "%d", (int)i + 1);
            DrawTextRun(dl, L + 16.0f - TextWidth(kn, loc, T_MLBL) * 0.5f, TextMid(cy + 17.0f, T_MLBL, loc),
                        kn, loc, kMutedFg, T_MLBL);
            DrawTextRun(dl, L + 32.0f, TextMid(cy + 17.0f, T_TOOL, loc),
                        ClipToWidth(r->options[i], R - 32.0f - (L + 32.0f) - 20.0f, loc, T_TOOL),
                        loc, kFg, T_TOOL);
            CopyGlyph(dl, R - 20.0f, cy + 17.0f, WithA(kFg, (int)(110 + 100 * hv)), kSurface1);
            AddHit(g_hits, L, cy, R, cy + 34.0f, HIT_COPY, (int)i, 0, *r, loc, r->options[i]);
            g_hits.back().title = r->project;
            cy += 34.0f + 6.0f;
        }
        cy += 2.0f;
    }

    cy += KvRow(dl, L, R, cy, "det_session",
                r->native_id.empty() ? r->key : r->native_id, loc, true);
    cy += KvRow(dl, L, R, cy, "det_wait", Ago(r->age, loc), loc, false);
    cy += KvRow(dl, L, R, cy, "det_source", T(SourceKeyOf(*r), loc), loc, false);
    cy += 8.0f;

    for (const auto& ln : WrapLines(T("det_no_submit", loc), R - L, loc, T_SM, 2)) {
        DrawTextRun(dl, L, cy, ln, loc, kMutedFg, T_SM);
        cy += kTierPx[T_SM] * 1.5f;
    }
    cy += 8.0f;

    const std::string jb = T(LandGoKey(r->agent_id), loc);
    cy += GoButton(dl, L, R, cy, jb, loc, *r);
    return cy;
}

// ── 授权详情 ────────────────────────────────────────────────────────────────
static float drawPermission(ImDrawList* dl, float L, float R, float maxBot, int loc, float cy) {
    cy = ScreenHeader(dl, L, R, cy, loc, "perm_title");
    const UIRow* r = SelectedRow(g_sel_key);
    if (!r) {
        DrawTextRun(dl, L, cy, T("perm_empty", loc), loc, kMutedFg, T_SM);
        return cy + kTierPx[T_SM] * 1.5f;
    }
    cy += SourceCard(dl, L, R, cy, *r, "perm_status", kStFail, loc) + 10.0f;

    DrawTextRun(dl, L, cy, T("perm_message", loc), loc, kStIdle, T_MLBL,
                kTierPx[T_MLBL] * 0.16f);
    cy += kHead10Line + 6.0f;
    const std::string msg = r->question.empty() ? std::string("\xe2\x80\x94") : r->question;
    auto mlines = WrapLines(msg, R - L - 24.0f, loc, T_FAIL, 4);
    const float mlineH = kTierPx[T_FAIL] * 1.5f;
    const float blockH = mlines.size() * mlineH + 2 * 10.0f;
    dl->AddRectFilled(ImVec2(L, cy), ImVec2(R, cy + blockH), kSurface2, 8.0f);
    dl->AddRect(ImVec2(L + 0.5f, cy + 0.5f), ImVec2(R - 0.5f, cy + blockH - 0.5f), Over(kSurface2, kHair),
                8.0f, 0, 1.0f);
    DrawTextRun(dl, L + 10.0f, cy + 10.0f, "$", loc, kStRun, T_FAIL);
    for (size_t i = 0; i < mlines.size(); i++)
        DrawTextRun(dl, L + 22.0f, cy + 10.0f + i * mlineH, mlines[i], loc, kFg, T_FAIL);
    cy += blockH + 10.0f;

    std::string tool = r->tool.empty() ? std::string("\xe2\x80\x94") : r->tool;
    cy += KvRow(dl, L, R, cy, "perm_tool", tool, loc, true);
    cy += KvRow(dl, L, R, cy, "det_wait", Ago(r->age, loc), loc, false);
    cy += KvRow(dl, L, R, cy, "perm_project", r->project, loc, false);
    cy += KvRow(dl, L, R, cy, "det_source", T(SourceKeyOf(*r), loc), loc, false);
    cy += 8.0f;

    for (const auto& ln : WrapLines(T("perm_hint", loc), R - L, loc, T_SM, 3)) {
        DrawTextRun(dl, L, cy, ln, loc, kMutedFg, T_SM);
        cy += kTierPx[T_SM] * 1.5f;
    }
    cy += 8.0f;

    const std::string jb = T(LandGoKey(r->agent_id), loc);
    cy += GoButton(dl, L, R, cy, jb, loc, *r);
    return cy;
}

// ── 历史 ────────────────────────────────────────────────────────────────────
static float drawHistory(ImDrawList* dl, float L, float R, float maxBot, int loc, float cy) {
    const float track = kTierPx[T_MLBL] * 0.16f;
    cy = ScreenHeader(dl, L, R, cy, loc, "nav_history");

    std::vector<const UIRow*> done;
    int turns = 0;
    for (const auto& r : g_pd.rows) {
        if (GroupOf(r.state) != G_DONE) continue;
        done.push_back(&r);
        turns += r.turns;
    }
    if (done.empty()) {
        DrawTextRun(dl, L, cy, T("hist_empty", loc), loc, kMutedFg, T_SM);
        return cy + kTierPx[T_SM] * 1.5f;
    }

    // 轨卡：今天这一段的完成量与时刻分布。数字是这一轮真数出来的行，不是估的。
    // 没有轮次可报时这张卡不长到 90pt——上面只留一行会话数，下面直接接时间轴。
    const float railH = turns > 0 ? 90.0f : 64.0f;
    dl->AddRectFilled(ImVec2(L, cy), ImVec2(R, cy + railH), kSurface1, 12.0f);
    dl->AddRect(ImVec2(L + 0.5f, cy + 0.5f), ImVec2(R - 0.5f, cy + railH - 0.5f), kHair, 12.0f, 0, 1.0f);
    char tb[24];
    char sb[64];
    snprintf(sb, sizeof sb, T("hist_sum", loc), (int)done.size());
    if (turns > 0) {
        snprintf(tb, sizeof tb, "%d", turns);
        DrawTextRun(dl, L + 14.0f, cy + 10.0f, tb, loc, kFg, T_NUM, -kTierPx[T_NUM] * 0.03f);
        DrawTextRun(dl, L + 14.0f + TextWidth(tb, loc, T_NUM, -kTierPx[T_NUM] * 0.03f) + 6.0f,
                    TextMid(cy + 26.0f, T_SM, loc), T("turns", loc), loc, kMutedFg, T_SM);
        DrawTextRun(dl, L + 14.0f, cy + 42.0f, sb, loc, kMutedFg, T_SM);
    } else {
        // 一行轮次都没数出来时（WorkBuddy / ZCode 的日志没有 step-finish），
        // 大数字位不摆 0：那是「没这个字段」，不是「零轮」。只报真有的会话数。
        DrawTextRun(dl, L + 14.0f, cy + 10.0f, sb, loc, kMutedFg, T_SM);
    }

    const float ax0 = L + 14.0f, ax1 = R - 14.0f, aby = cy + (turns > 0 ? 68.0f : 42.0f);
    dl->AddLine(ImVec2(ax0, aby), ImVec2(ax1, aby), kHair, 1.0f);
    const double ws = g_pd.window_start, now = g_pd.now > 0 ? g_pd.now : std::time(nullptr);
    const double span = now > ws ? now - ws : 1.0;
    for (int k = 0; k < 3; k++) {
        const float f = k * 0.5f;
        const float x = ax0 + (ax1 - ax0) * f;
        dl->AddLine(ImVec2(x, aby), ImVec2(x, aby + 4.0f), kHair, 1.0f);
        const std::string clk = ClockOf(ws + span * f);
        if (k == 0) DrawTextRun(dl, x, aby + 5.0f, clk, loc, kMicro, T_MICRO);
        else if (k == 2) DrawTextRight(dl, x, aby + 5.0f, clk, loc, kMicro, T_MICRO);
        else DrawTextRun(dl, x - TextWidth(clk, loc, T_MICRO) * 0.5f, aby + 5.0f, clk, loc, kMicro, T_MICRO);
    }
    for (size_t i = 0; i < done.size(); i++) {
        const double at = now - done[i]->age;
        float f = (float)((at - ws) / span);
        if (f < 0) f = 0;
        if (f > 1) f = 1;
        const float x = ax0 + (ax1 - ax0) * f;
        const float y = aby - 3.0f - (float)(i % 3) * 2.5f;
        dl->AddCircleFilled(ImVec2(x, y), 5.0f, WithA(kStDone, 40));
        dl->AddCircleFilled(ImVec2(x, y), 2.5f, kStDone);
    }
    cy += railH + 12.0f;

    // 节头：「今日完成 · N」。翻过页时右沿常驻一条「回到最新」，翻页永远有出口。
    {
        std::string lab = UpAscii(T("hist_done", loc));
        DrawTextRun(dl, L, cy, lab, loc, kStIdle, T_MLBL, track);
        char nb[16];
        snprintf(nb, sizeof nb, "%d", (int)done.size());
        DrawTextRun(dl, L + TextWidth(lab, loc, T_MLBL, track) + 8.0f, cy, nb, loc, kMutedFg, T_MLBL);
        if (g_hist_page > 0) {
            const float pw = GhostPillW("hist_latest", loc);
            const long z = Zid(loc, kHistRow, HIT_HISTMORE, 1);
            GhostPill(dl, R - pw, cy - 4.0f, pw, loc, "hist_latest", z);
            AddHit(g_hits, R - pw, cy - 4.0f, R, cy - 4.0f + kSegH, HIT_HISTMORE, kHistRow, 1, loc,
                   T("hist_latest", loc), 0);
        }
        cy += kHead10Line + 6.0f;
    }

    // 页宽按预算算：先留翻页那一行，再尽量多摆；一行都摆不下就摆一行。
    const float rowH = 34.0f, pagerH = 24.0f;
    if (g_hist_page >= (int)done.size()) g_hist_page = 0;
    int shown = (int)((maxBot - cy) / rowH);
    if (shown < 1) shown = 1;
    if (shown > (int)done.size() - g_hist_page) shown = (int)done.size() - g_hist_page;
    bool more = g_hist_page + shown < (int)done.size();
    if (more && cy + shown * rowH + pagerH > maxBot) shown = std::max(1, shown - 1);
    more = g_hist_page + shown < (int)done.size();
    g_hist_shown = shown;

    for (int i = 0; i < shown; i++) {
        const UIRow& r = *done[g_hist_page + i];
        if (i) dl->AddLine(ImVec2(L, cy), ImVec2(R, cy), kHair, 1.0f);
        const float ccx = L + 8.0f, ccy = cy + 17.0f;
        dl->AddCircleFilled(ImVec2(ccx, ccy), 7.0f, WithA(kStDone, 34));
        DrawCheck(dl, ccx, ccy, kStDone, 0.72f);
        const float tx = L + 22.0f, rx = R - 8.0f;
        DrawTextRun(dl, tx, cy + 4.0f, ClipToWidth(r.project, rx - 46.0f - tx, loc, T_TOOL),
                    loc, kFg, T_TOOL);
        DrawTextRun(dl, tx, cy + 20.0f, ClipToWidth(r.agent, rx - 46.0f - tx, loc, T_MICRO),
                    loc, kMutedFg, T_MICRO);
        DrawTextRight(dl, rx, cy + 4.0f, ClockOf(g_pd.now - r.age), loc, kTime, T_MICRO);
        // 轮次是采集层真数出来的事件数；WorkBuddy / 部分旧 Qoder 会话没有这一步，
        // 0 不是「零轮」而是「没这个字段」——空格子比一个会被读成零的 0 诚实。
        if (r.turns > 0) {
            char rb[32];
            snprintf(rb, sizeof rb, "%d %s", r.turns, T("turns", loc));
            DrawTextRight(dl, rx, cy + 20.0f, rb, loc, kMutedFg, T_MICRO);
        }
        AddHit(g_hits, L, cy, R, cy + rowH, HIT_OPEN, (int)(g_hist_page + i), 0, r, loc, std::string());
        cy += rowH;
    }
    if (more) {
        char mb[48];
        snprintf(mb, sizeof mb, T("more", loc), (int)(done.size() - g_hist_page - shown));
        const long z = Zid(loc, kHistRow, HIT_HISTMORE, 0);
        dl->AddRect(ImVec2(L + 0.5f, cy + 0.5f), ImVec2(R - 0.5f, cy + pagerH - 0.5f),
                    MixA(kHair, WithA(kFg, 90), TxPeek(z)), 6.0f, 0, 1.0f);
        DrawTextRun(dl, (L + R - TextWidth(mb, loc, T_BTN)) * 0.5f, TextMid(cy + pagerH * 0.5f, T_BTN, loc),
                    mb, loc, kMutedFg, T_BTN);
        AddHit(g_hits, L, cy, R, cy + pagerH, HIT_HISTMORE, kHistRow, 0, loc, mb, 0);
        cy += pagerH;
    }
    return cy;
}

static float DrawSessionRow(ImDrawList* dl, float L, float R, float ry, const UIRow& row,
                           int loc, double tn, bool draw, int idx) {
    const float rightEdge = R - kRowPr;
    const float tx = L + kRowPl + kAvatarD + kColGap;
    ImU32 st = StateColor(row.state);
    const bool is_await = row.state == ap::ST_AWAIT;
    // 已读／稍后提醒之后，这一行的「操作区」整块收起（稿子 SessionRow 的 acked 判据，
    // Swift PinBoard.swift:332/346/411 三处同一个条件）；引用块不跟着撤——原话还在那儿，
    // 收窗回来还得靠它认这是哪件事。
    const bool mute = row.muted();
    const long zrow = Zid(loc, idx, HIT_OPEN, 0);
    // 首行的行框由最高的那件东西决定：await 行是 16.5pt 的「已读」按钮，其余行是 15.625pt 的标题。
    // 稿子里这两类行本来就差 0.875pt，混在同一组里行高不齐 —— 照抄，不许抹平。
    const float headH = (is_await && !mute) ? kOptH : kTitleLine;
    const float coreH = kRowPadY * 2 + headH + kMetaGap + kMetaLine;   // 标题行 + 元信息行

    // ── 先把四个可选块的高度量齐（同一套算法两遍都走，测量与绘制不许分叉）──
    // 引用块的条件照稿子：只有 await 行且 hook 真给回了原话才画。没有原话就空着，
    // 不许拿标题或内部 detail 冒充「CLI 问的那句」。
    std::vector<std::string> lines;
    float quote_h = 0;
    if (is_await && !row.question.empty()) {
        float inner = rightEdge - tx - 8.0f - 6.0f - 2.5f;
        lines = WrapLines(row.question, inner, loc, T_CHIP, 2);
        quote_h = kDetailGap + kDetailPadY * 2 + (float)lines.size() * kDetailLine;
    }
    // 失败行在稿子里不是引用块，是一行 truncate 的 mono 原文（可选 code 胶囊我们没有源）
    float fail_h = (!row.detail.empty()) ? kFailGap + kFailLine : 0;
    // 选项：稿子是 overflow-x-auto 横滚，这里没有滚动面，宁可让它折行也不藏选项
    std::vector<std::string> optw;                       // 每个选项的文案（已按 locale 取好）
    std::vector<float> optwid;
    float opts_h = 0;
    if (!row.options.empty() && !mute) {
        for (const std::string& o : row.options) optw.push_back(o);
        optw.push_back(T("later", loc));                 // 尾部那颗「稍后」是固定动作
        float avail = rightEdge - tx;
        float x = tx, line_y = 0;
        for (size_t i = 0; i < optw.size(); i++) {
            float w = 7 + TextWidth(optw[i], loc, i + 1 == optw.size() ? T_BTN : T_PILL) + 7;
            optwid.push_back(w);
            if (i && x + 6.0f + w > tx + avail) { line_y += kOptH + kOptGap; x = tx; }
            x += 6.0f + w;
        }
        opts_h = kOptGap + line_y + kOptH;
    }
    float queue_h = row.queue_pos > 0 ? kQueueGap + kQueueH : 0;
    // 稿子的判据只有一句 status==="run"：轮数为 0 时槽照画、只是「N 轮」这个标签为空。
    float track_h = row.state == ap::ST_WORKING ? kTrackGap + kTrackH : 0;
    float h = coreH + quote_h + opts_h + queue_h + track_h + fail_h;
    if (!draw) return h;

    // 命中区登记：整行都可点（稿子的行就是 role="button"，Swift 那边是 onTapGesture(open)）。
    // 先登记行、再登记行里的按钮 —— 消费时从后往前找，按钮自然压在行之上。
    AddHit(g_hits, L, ry, R, ry + h, HIT_OPEN, idx, 0, row, loc, std::string());
    // 行悬停＝稿子的 hover:bg-[var(--menu-accent)]：从卡底过渡到 #2f6fed，150ms。
    // 必须在状态条/头像/正文之前铺，它是背景层；稿子那层还带 clipShape(7px)，所以圆角同步行框。
    float rowk = TxPeek(zrow);
    if (rowk > 0.001f)
        dl->AddRectFilled(ImVec2(L, ry), ImVec2(R, ry + h), MixA(kBg, kHoverRow, rowk), 7.0f);

    // 呼吸环：pb-breathe 是 box-shadow 0 0 0 {0→6px} 琥珀 42%→0%，1.9s 一轮 ——
    // 零模糊 + 只有 spread，所以是一圈**硬边实心带**：外沿＝行框外扩 t，内沿＝行框（圆角 7）。
    // 只有 await 行挂这个动画，且光晕色是写死的琥珀而不是行状态色 —— 照抄。
    // 反推出来的那条（inferred）不挂：这圈琥珀是「现在动手」的催促，而它给不了正证（见 DemandsYou）。
    // 不用粗描边：ImGui 给描边的内外两条边各羽化约 1 个设备像素，实测带中段比应有浓度低
    // 4/255、外沿那一列只剩一半（差 17/255）；改成「填外圆角矩形 → 用卡底回填行框」，
    // 边界是填充级硬边，和 Chrome 的 spread 同形。必须在状态条之前画，回填才不会擦掉它。
    if (is_await && !mute && !row.inferred) {
        float k = PingK(tn, 1.9f, kEaseOut);      // .anim-breathe = pb-breathe 1.9s ease-out
        float t = 6.0f * k;
        if (t > 0.8f) {
            int a = (int)(0.42f * (1.0f - k) * 255.0f + 0.5f);   // 42%→0%，四舍五入不许截断
            dl->AddRectFilled(ImVec2(L - t, ry - t), ImVec2(R + t, ry + h + t),
                              WithA(kStAwait, a), 7.0f + t);
            dl->AddRectFilled(ImVec2(L, ry), ImVec2(R, ry + h),
                              rowk > 0.001f ? MixA(kBg, kHoverRow, rowk) : kBg, 7.0f);
        }
    }

    // 左侧状态条：稿子 Rail = w-[3px] rounded-r-full + box-shadow 0 0 6px 色 55%，上下各缩 6px。
    // 但它在行悬停时整颗消失（group-hover:opacity-0，且这颗 span 没有 transition → 当帧没了）：
    // 底色已经是同一支琥珀→蓝，再留一条琥珀竖轨就成了稿子里没有的第二根强调条。
    float railTop = ry + 6.0f, railBot = ry + h - 6.0f;
    if (!TxOn(zrow)) {
        GlowRect(dl, ImVec2(L, railTop), ImVec2(L + kRailW, railBot), 1.5f, 6.0f, 0.0f, WithA(st, 140));
        dl->AddRectFilled(ImVec2(L, railTop), ImVec2(L + kRailW, railBot), st, 1.5f);
    }

    // 头像：22px 圆，边框 55% 色相、底 26%→8% 渐变、里面是名字首字母
    float ay = ry + kRowPadY + 1.0f;
    float acx = L + kRowPl + kAvatarD * 0.5f, acy = ay + kAvatarD * 0.5f;
    GradCircle(dl, ImVec2(acx, acy), kAvatarD * 0.5f, WithA(row.hue, 66), WithA(row.hue, 20),
               WithA(row.hue, 140));
    {   // ToolGlyph 的首字母：fontSize = round(size*0.46) = 10，family 跟正文（不是 mono），
        // 在 22px 圆盘里居中 —— 稿子里它是 inline-flex items-center justify-center。
        float iw = TextWidth(row.initial, loc, T_GLYPH);
        DrawTextRun(dl, acx - iw * 0.5f, TextTop(ay, kAvatarD, T_GLYPH, loc), row.initial,
                    loc, row.hue, T_GLYPH);
    }

    // 第一行右侧：await 行是「已读」按钮 + 等待确认胶囊，其余只有状态胶囊。
    // 先量右侧这一坨的实宽，标题才知道自己剩多少（否则长标题会压在胶囊下）。
    // 宽度都要带上 1px 边框：稿子是 border-box，px-[6px] 之外还有左右各 1pt 的边。
    const bool asks_q = RowAsksQuestion(row);
    // 反推那条不写「等待确认」——它没有正证，只有「疑似」这两个字对得上（11-02 误判收口）。
    std::string plab = T(is_await ? (row.inferred ? "suspect_await"
                                     : (asks_q ? "needs_you" : "await_confirm"))
                                  : StateKey(row.state), loc);
    float pillW = 7 + 5 + 4 + TextWidth(plab, loc, T_PILL) + 7;
    std::string readlab = (is_await && !mute) ? T("mark_read", loc) : "";
    float readW = readlab.empty() ? 0 : 7 + TextWidth(readlab, loc, T_BTN) + 7;
    float reserved = pillW + (readW ? 6.0f + readW : 0);
    // 稿子里 await 行的标题就是「AskUserQuestion 需要你确认」——工具名 + 这句话，
    // 不是转录本的最后一句人话（那句在引用块里才是它的位子）。hook 没给工具名就退回原标题。
    // 带候选选项的那类不是「确认」而是「回答」，两句话不能混用。
    std::string ttl = row.title;
    if (is_await && !row.tool.empty()) {
        ttl = row.tool; ttl += ' ';
        ttl += T(asks_q ? "ask_answer" : "ask_confirm", loc);
    }
    float ty = TextTop(ry + kRowPadY, headH, T_TITLE, loc);
    // isNew 的 4px 辉光点：稿子是这一行的第一个 flex 子（gap-1.5＝6px），
    // 色写死 STATUS_HEX.run（不跟行状态走），底色上还叠一层 34%/28% 白 75% 的高光。
    float titleX = tx;
    const float kDotD = 4.0f, kDotGap = 6.0f;      // size-[4px] + gap-1.5
    if (row.is_new) titleX += kDotD + kDotGap;
    DrawTextRun(dl, titleX, ty, ClipToWidth(ttl, rightEdge - titleX - reserved - 6.0f, loc, T_TITLE),
                loc, kTitle, T_TITLE);
    if (row.is_new) {
        float dcx = tx + kDotD * 0.5f, dcy = ry + kRowPadY + headH * 0.5f;
        // pb-halo：box-shadow 从 0 0 0 0 走到 0 0 7px 2px（currentColor 40%→55%），1.9s
        // ease-in-out 往复。关键帧之间 box-shadow 是逐字段线性插值，所以三个数都乘同一个 k：
        // blur=7k、spread=2k、alpha=0.40+0.15k。
        float k = PingK(tn, 1.9f, kEaseInOut);    // .anim-halo = pb-halo 1.9s ease-in-out
        GlowDisc(dl, ImVec2(dcx, dcy), kDotD * 0.5f, 7.0f * k, 2.0f * k,
                 WithA(kStRun, (int)(102 + 38 * k)));
        dl->AddCircleFilled(ImVec2(dcx, dcy), kDotD * 0.5f, kStRun);
        dl->AddCircleFilled(ImVec2(dcx - 0.6f, dcy - 0.7f), 0.9f, IM_COL32(255, 255, 255, 191));
    }
    float pillX = rightEdge - pillW, pillY = ry + kRowPadY + (headH - kPillH) * 0.5f;
    if (readW) {
        float bx = pillX - 6.0f - readW, byy = ry + kRowPadY;
        // hover:bg-[var(--st-await)]/26：底从 16% 过渡到 26%，边框与字色不动（稿子只有这一条 hover）
        float rk = TxPeek(Zid(loc, idx, HIT_READ, 0));
        int bg = 41 + (int)((kHoverReadBg - 41) * rk + 0.5f);
        PillRect(dl, bx, byy, readW, kOptH, WithA(kStAwait, bg), WithA(kStAwait, 115), 5.0f);
        DrawTextRun(dl, bx + 7, TextTop(byy + 3.0f, kTierPx[T_BTN], T_BTN, loc), readlab,
                    loc, kStAwait, T_BTN);
        AddHit(g_hits, bx, byy, bx + readW, byy + kOptH, HIT_READ, idx, 0, row, loc, readlab);
    }
    // 状态胶囊＝稿子的 StatusChip → Pill（非 strong 档）：22%→7% 竖向 + 40% 边 + rounded-full。
    // strong 档（38%→16%）只给可点的选项按钮，这里不是按钮，不许借。
    GlassPill(dl, pillX, pillY, pillW, kPillH, kPillH * 0.5f, WithA(st, 56), WithA(st, 18), WithA(st, 102));
    // 正在跑的那颗点按 draft 的 anim-blink 1.1s 闪。点外的弱光是 box-shadow 0 0 4px 色 70%，
    // muted（已读/稍后）才撤 —— 我们没有这两个态，所以恒画。
    int dotA = (row.state == ap::ST_WORKING && std::fmod(tn, 1.1) >= 0.5) ? 64 : 255;
    GlowDisc(dl, ImVec2(pillX + 7 + 2.5f, pillY + kPillH * 0.5f), 2.5f, 4.0f, 0.0f, WithA(st, 179));
    dl->AddCircleFilled(ImVec2(pillX + 7 + 2.5f, pillY + kPillH * 0.5f), 2.5f, WithA(st, dotA));
    DrawTextRun(dl, pillX + 7 + 5 + 4, TextTop(pillY + 3.0f, kTierPx[T_PILL], T_PILL, loc),
                plab, loc, st, T_PILL);

    // 元信息行：色点 + 项目目录 + 右侧「多久以前」
    float mtop = ry + kRowPadY + headH + kMetaGap;
    float my = TextTop(mtop, kMetaLine, T_SM, loc);
    float mcy = mtop + kMetaLine * 0.5f;
    // 元信息行的色点：5px 圆 + box-shadow 0 0 4px hue 60%（ToolGlyph 里同一写法）
    GlowDisc(dl, ImVec2(tx + 2.5f, mcy), 2.5f, 4.0f, 0.0f, WithA(row.hue, 153));
    dl->AddCircleFilled(ImVec2(tx + 2.5f, mcy), 2.5f, row.hue);
    std::string ago = Ago(row.age, loc);
    float agoW = TextWidth(ago, loc, T_TIME);
    DrawTextRun(dl, tx + 5 + 5, my, ClipToWidth(row.project, rightEdge - agoW - 8.0f - tx - 10.0f, loc, T_SM),
                loc, kProject, T_SM);
    DrawTextRight(dl, rightEdge, TextTop(mtop, kMetaLine, T_TIME, loc), ago, loc, kTime, T_TIME);

    float by = ry + coreH;
    // 引用块：bg = 状态色 9%、左边 2.5px 实色、圆角只给右侧
    if (!lines.empty()) {
        float bh = kDetailPadY * 2 + (float)lines.size() * kDetailLine;
        by += kDetailGap;
        dl->AddRectFilled(ImVec2(tx, by), ImVec2(rightEdge, by + bh), WithA(st, 23), 5.0f,
                          ImDrawFlags_RoundCornersRight);
        dl->AddRectFilled(ImVec2(tx, by), ImVec2(tx + 2.5f, by + bh), st);
        for (size_t i = 0; i < lines.size(); i++)
            DrawTextRun(dl, tx + 2.5f + 8.0f,
                        TextTop(by + kDetailPadY + (float)i * kDetailLine, kDetailLine, T_CHIP, loc),
                        lines[i], loc, W(217), T_CHIP);
        by += bh;
    }
    // 选项行：每颗都是 glass-pill（38%→16% 竖向 + 40% 边）+ hover:scale-[1.04] / active:scale-95，
    // 尾部「稍后」是普通描边按钮（hover:bg-white/12 + hover:text-white，没有缩放）。
    if (!optw.empty()) {
        by += kOptGap;
        float x = tx, line_y = by;
        for (size_t i = 0; i < optw.size(); i++) {
            bool last = i + 1 == optw.size();
            if (i && x + 6.0f + optwid[i] > rightEdge) { line_y += kOptH + kOptGap; x = tx; }
            long z = Zid(loc, idx, last ? HIT_LATER : HIT_OPTION, (int)i);
            float hk = TxPeek(z), pk = last ? 0.0f : TxPeek(z | (1L << 40));
            float w = optwid[i], hgt, px = x, py = line_y;
            if (last) {
                hgt = kOptH;
                int bg = (int)(kHoverLaterBg * hk + 0.5f);
                int fg = 179 + (int)((kHoverLaterFg - 179) * hk + 0.5f);
                PillRect(dl, px, py, w, hgt, bg ? W(bg) : 0, W(46), 5.0f);
                DrawTextRun(dl, px + 7, TextTop(py, kOptH, T_BTN, loc), optw[i], loc, W(fg), T_BTN);
            } else {
                // scale 围绕按钮自己的中心：CSS 的 transform-origin 默认就是 50% 50%。
                // 两档互斥（按住时输入层已把 hk 归零），所以这里是相减而不是相乘：静止态正好
                // 落在稿子的 1.04 / 0.95 上。
                float s = 1.0f + (kOptScaleUp - 100) * 0.01f * hk - (100 - kOptScaleDown) * 0.01f * pk;
                w = optwid[i] * s; hgt = kPillH * s;
                px = x + (optwid[i] - w) * 0.5f;
                py = line_y + (kOptH - kPillH) * 0.5f + (kPillH - hgt) * 0.5f;
                GlassPill(dl, px, py, w, hgt, hgt * 0.5f,
                          WithA(kStAwait, 97), WithA(kStAwait, 41), WithA(kStAwait, 102));
                // 字号不跟着放大：字形是按档预烘进图集的，10.5pt 没有 10.9pt 这一档。
                // 稿子的 scale 会连字一起放大 4%，这里让文字在放大后的框里保持居中，
                // 差的是那 4% 的笔画粗细，不是位置。
                float tw = TextWidth(optw[i], loc, T_PILL);
                DrawTextRun(dl, px + (w - tw) * 0.5f, TextTop(py, hgt, T_PILL, loc),
                            optw[i], loc, kStAwait, T_PILL);
            }
            AddHit(g_hits, x, line_y, x + optwid[i], line_y + kOptH,
                   last ? HIT_LATER : HIT_OPTION, idx, (int)i, row, loc, optw[i]);
            x += 6.0f + optwid[i];
        }
        by = line_y + kOptH;
    }
    // 失败原文：稿子是一行 truncate 的 mono（--st-fail 85%），不是引用块 —— 出错的原因
    // 只有一行可读，压成两块会把状态条和正文搅在一起。
    if (!row.detail.empty()) {
        by += kFailGap;
        DrawTextRun(dl, tx, TextTop(by, kFailLine, T_FAIL, loc),
                    ClipToWidth(row.detail, rightEdge - tx, loc, T_FAIL),
                    loc, WithA(kStFail, 217), T_FAIL);
        by += kFailLine;
    }
    // 队列行：一颗「队列第 N 位」胶囊（带 list 图标）+ 三颗按 1.1s 依次起落的打字点
    if (row.queue_pos > 0) {
        by += kQueueGap;
        char qb[48]; snprintf(qb, sizeof qb, T("queue_pos", loc), row.queue_pos);
        float pw = 7 + 12 + 4 + TextWidth(qb, loc, T_PILL) + 7;
        GlassPill(dl, tx, by, pw, kQueueH, kQueueH * 0.5f, WithA(kStQueue, 56), WithA(kStQueue, 18), WithA(kStQueue, 102));
        {   // lucide「list」12×12：左侧三颗点 + 右侧三条横线（viewBox 24 缩到 12）
            float ix = tx + 7, iy = by + kQueueH * 0.5f;
            for (int k = 0; k < 3; k++) {
                float yy = iy - 3.0f + k * 3.0f;
                dl->AddCircleFilled(ImVec2(ix + 1.5f, yy), 0.7f, kStQueue);
                dl->AddLine(ImVec2(ix + 4.0f, yy), ImVec2(ix + 10.5f, yy), kStQueue, 1.0f);
            }
        }
        DrawTextRun(dl, tx + 7 + 12 + 4, TextTop(by, kQueueH, T_PILL, loc), qb, loc, kStQueue, T_PILL);
        float dx = tx + pw + 6.0f;
        for (int k = 0; k < 3; k++) {
            double ph = std::fmod(tn + k * 0.16, 1.1);
            float e = PingK(ph, 1.1f, kEaseInOut);            // .typing-dot = pb-dot 1.1s ease-in-out
            dl->AddCircleFilled(ImVec2(dx + 1.5f + k * 6.0f, by + kQueueH * 0.5f - 2.0f * e), 1.5f,
                                WithA(kStQueue, (int)(64 + 191 * e)));
        }
        by += kQueueH;
    }
    // 进度槽：稿子的 turn-track —— 5px 凹槽（黑 34%→白 7% 竖向）里铺 115° 流动斜纹，
    // 右边跟一个「N 轮」。总轮数本机日志没有记录，所以 fill 宽 0%，只有流动（draft 的 !known 分支）。
    if (track_h > 0) {
        by += kTrackGap;
        // 稿子的 flex 是 items-center gap-2（8px），末尾还挂一个 fmtDuration(0) 渲染成
        // 空串的 span —— 它宽度 0，但前面的 gap 照算，所以 Spark 的右沿距行右边 8px。
        const float kSpW = 32.0f, kSpH = 12.0f, kSpGap = 8.0f;
        bool has_spark = row.spark.size() > 1;
        float spv = has_spark ? kSpW + kSpGap * 2.0f : 0.0f;
        char tb[32]; snprintf(tb, sizeof tb, "%d %s", row.turns, T("turns", loc));
        float lbW = row.turns > 0 ? TextWidth(tb, loc, T_TURNS) : 0.0f;
        float tw = rightEdge - tx - kSpGap - lbW - spv;
        if (tw < 16.0f) tw = 16.0f;
        float gy0 = by + (kTrackH - 5.0f) * 0.5f, gy1 = gy0 + 5.0f;
        GradRound(dl, tx, gy0, tw, 5.0f, 2.5f, IM_COL32(0, 0, 0, 87),
                  IM_COL32(255, 255, 255, 18), 0);
        FlowStripe(dl, tx + 1.0f, gy0 + 0.5f, tx + tw - 1.0f, gy1 - 0.5f, kStRun, tn);
        // .turn-rail 的两条 inset 是上黑下白：0 1px 2px black/55% + 0 -1px 0 white/7%
        dl->AddLine(ImVec2(tx + 3.0f, gy0 + 0.5f), ImVec2(tx + tw - 3.0f, gy0 + 0.5f),
                    IM_COL32(0, 0, 0, 140), 1.0f);
        dl->AddLine(ImVec2(tx + 3.0f, gy1 - 0.5f), ImVec2(tx + tw - 3.0f, gy1 - 0.5f),
                    IM_COL32(255, 255, 255, 18), 1.0f);
        if (lbW > 0)
            DrawTextRun(dl, rightEdge - spv - lbW, TextTop(by, kTrackH, T_TURNS, loc), tb,
                        loc, W(224), T_TURNS);
        if (has_spark)
            DrawSpark(dl, rightEdge - kSpGap - kSpW, by + (kTrackH - kSpH) * 0.5f, row.spark, st, tn);
        by += kTrackH;
    }
    return h;
}

// r20 版式：六屏都由这一个文件里的 R20Draw 出图，旧的一套 draw* 已不再接线。
#include "r20_views.inc"
static float g_panelH = 850.0f;   // 内容真正用到的高度：窗口收放跟着它走
// r31 版式（R31 依赖 kRPi/RCullHits/RToast，必须在 r20 之后 include）：
// 会话与信息架构六屏（0 总览 / 3 详情 / 5 历史 / 6 用量 / 7 账户 / 8 工具）。
#include "r31_views.inc"

static void RebuildPanel(const ap::Snapshot& s) {
    PanelData pd;
    const double now = s.scanned_at > 0 ? s.scanned_at : std::time(nullptr);

    for (const auto& ag : s.agents) {
        bool has_today = false;
        bool app_seen = false;
        int shown = 0;
        for (const auto& se : ag.sessions) {
            // 「今日已结束」＝今天有过动静、但已经不跑的会话（稿子 done 组）。
            // 昨天及更早的静置会话不进面板 —— 稿子的组名就写着「今日」。
            if (se.state == ap::ST_RESTING && se.last_activity < s.window_start) continue;
            has_today = has_today || (se.last_activity >= s.window_start);
            app_seen = app_seen || se.app_indexed;
            UIRow row;
            row.state = se.state;
            // 「等你多久」问的是这次停下来的时长。hook 说得出就按信号时刻算；
            // 否则退回日志最后一条的时间。
            const double since = (se.state == ap::ST_AWAIT && se.await_since > 0)
                                     ? se.await_since : se.last_activity;
            row.age = now - since;
            row.is_new = row.age < 900;            // 15 分钟内有过动静＝稿子的 isNew
            row.inferred = se.inferred_wait;
            row.title = se.title;
            row.project = se.project;
            row.agent = ag.name;
            row.agent_id = ag.id;
            row.client = se.client.empty() ? ClientTagOf(ag.id, se.app_indexed) : se.client;
            row.key = ag.id + "/" + se.id;
            row.native_id = NativeId(ag.id, se.id);   // 前缀摘掉，规则与横幅点击同一份
            row.acked = g_ack.count(row.key) > 0;
            auto li = g_later.find(row.key);
            if (li != g_later.end()) {
                if (now >= li->second) g_later.erase(li);      // 到期：自动恢复，重新催
                else row.snoozed = true;
            }
            row.hue = HueFor(ag.name);
            row.initial = InitialOf(ag.name);
            row.turns = se.turns;
            row.spark = se.spark;
            row.queue_pos = se.queue_pos;
            row.question = se.question;
            row.options = se.options;
            row.option_desc = se.option_desc;
            row.tool = se.tool;
            row.await_src = se.await_src;
            // 采集层已经保证 first_activity 落在今天之内；这里再扣一次「最后有动静」，
            // 时长不为负。没有命令原文就留空，`.live` 那一行整行不画。
            row.span_sec = (se.first_activity > 0 && se.last_activity > se.first_activity)
                               ? se.last_activity - se.first_activity : 0.0;
            row.last_cmd = se.last_cmd;
            row.loop_count = se.loop_count;
            row.loop_from = se.loop_from;
            row.loop_events = se.loop_events;
            row.op_files = se.op_files;
            row.op_cmds = se.op_cmds;
            row.op_files_more = se.op_files_more;
            row.op_cmds_more = se.op_cmds_more;
            row.first_prompt = se.first_prompt;
            row.proc_dead = se.proc_dead;
            row.trigger = se.trigger;
            row.tokens = se.tokens;
            row.credits = se.credits;
            row.has_tokens = se.usage.total() > 0;
            row.has_credits = se.credits > 0;
            row.model = se.model;
            row.cwd = se.cwd;
            row.created = se.created;
            row.children = se.children;
            row.at = se.last_activity;
            row.unseen = GroupOf(row.state) == G_DONE && RowUnseen(row.key, (long long)row.at);
            if (se.state == ap::ST_FAILED) row.detail = se.error_text;   // 出错才有原文可引
            pd.rows.push_back(std::move(row));
            shown++;
            pd.live++;
        }
        if (shown > 0) pd.chips.push_back({ag.name, InitialOf(ag.name), shown, HueFor(ag.name)});
        // 有源、能读、但今天没有任何一条动静 —— 才算「今天没活动」
        if (ag.available && ag.scan_error.empty() && !has_today) pd.quiet.push_back(ag.name);
        if (!ag.scan_error.empty()) pd.errors.push_back(ag.name + "：" + ag.scan_error);
        // 设置屏那一行：把上面三条判据原样带过去，不再另算一套（否则同一个采集器在
        // 两块屏上一块说「本机没有」、另一块说「今天没活动」）。
        Tool tl;
        tl.id = ag.id;
        tl.name = ag.name;
        tl.initial = InitialOf(ag.name);
        tl.available = ag.available;
        tl.unreadable = !ag.scan_error.empty();
        tl.quiet = ag.available && ag.scan_error.empty() && !has_today;
        tl.rows = shown;
        tl.hue = HueFor(ag.name);
        tl.usage = ag.usage;
        if (auto it = s.trend5.find(ag.id); it != s.trend5.end()) {
            tl.trend_known = it->second.known;
            tl.trend_pct_per_hour = it->second.pct_per_hour;
            tl.trend_recent = it->second.recent;
        }
        tl.credits = 0;
        for (const auto& se : ag.sessions) tl.credits += se.credits;
        tl.has_credits = tl.credits > 0;
        tl.models = ag.models;
        tl.hourly = ag.hourly;
        tl.yday_hourly = ag.yday_hourly;
        tl.credits_hourly = ag.credits_hourly;
        tl.yday_credits_hourly = ag.yday_credits_hourly;
        tl.quota = ag.quota;
        // 形态签按这一路今天真摆出来的会话给：Qoder 只要有一条被 App 的会话库索引到就写
        // IDE，一条都没有就留空（留空＝不知道，不等于「它是 CLI」）。屏上那颗小签只念这一件事。
        tl.client = (ag.id == "gemini" || ag.id == "antigravity") ? ag.client : ClientTagOf(ag.id, app_seen);
        pd.tools.push_back(std::move(tl));
    }
    pd.hook_live = s.hook_live;
    pd.today_tokens = s.today_tokens;
    pd.has_today_tokens = s.today_tokens > 0;
    pd.daily = s.daily;
    pd.week_tokens = s.week_tokens;
    pd.month_tokens = s.month_tokens;
    pd.agent_today = s.agent_today;
    pd.agent_daily = s.agent_daily;
    pd.model_daily = s.model_daily;
    pd.mirror_n = s.await_n;
    pd.mirror_avg = s.await_avg;
    pd.mirror_max = s.await_max;
    // 组内按「多久以前」升序：稿子 done 组就是 4 分钟前排在 14 小时前前面
    std::sort(pd.rows.begin(), pd.rows.end(), [](const UIRow& a, const UIRow& b) {
        int ga = GroupOf(a.state), gb = GroupOf(b.state);
        if (ga != gb) return ga < gb;
        return a.age < b.age;
    });
    // 总览顶部那张「在跑」卡：稿子只摆一个正在跑的会话。真机上可能同时有几路在跑，
    // 取「最近有动静」的那一条当主角，其余在「其它在跑」里逐行列出——不合并、不丢行。
    for (size_t i = 0; i < pd.rows.size(); i++) {
        const int g = GroupOf(pd.rows[i].state);
        if (g == G_RUN || g == G_QUEUE) { pd.hero = (int)i; break; }   // 已按 age 升序
    }
    // 顶栏两个数按稿子口径：needs you = 需要你介入 + 失败中断（稿子样本里没有失败行，
    // 所以它的公式看不见这一档；把失败算成 0 会让面板比真相慢），running = 运行中 + 排队中。
    for (const auto& r : pd.rows) {
        int g = GroupOf(r.state);
        // 「介入」这一档只数有正证的：反推那条仍画在会话列表里，但不推计数（见 DemandsYou）。
        if (g == G_AWAIT) { if (!r.inferred && !r.acked) { pd.needs++; pd.await_n++; } }
        else if (g == G_FAIL) { if (!r.acked) { pd.needs++; pd.fail_n++; } }
        else if (g == G_RUN) pd.run++;
        else if (g == G_QUEUE) { pd.run++; pd.queue_n++; }
        else if (g == G_DONE && r.unseen) pd.unseen_n++;   // 跑完但没人看过：待处理清单的第二段
    }
    // 今日用量是整轮口径（scan_all 已汇总），不由逐项拼出来
    pd.credits = s.today_credits;
    pd.yday_credits = s.yesterday_credits;
    pd.yday_tokens = s.yesterday_tokens;
    // 权益层与快照分开取：它读的是各家另外的日志，一轮 <10ms（实测），不必进快照缓存。
    pd.claims = ap::claims_scan(now);
    pd.now = now;
    pd.window_start = s.window_start;
    // 每个工具「在等」几条：R31 的工具列表要摆这一格，判据与总览队列同源。
    for (const auto& r : pd.rows) {
        if (!DemandsYou(r)) continue;
        for (auto& t : pd.tools)
            if (t.id == r.agent_id) { t.wait_n++; break; }
    }

    g_pd = std::move(pd);
    // 状态项上摆三个数：菜单栏那一行放不下词，数字只能按「介入 · 运行 · 失败」的固定顺序排。
    // 每个数是哪一档、以及「运行」里并进了排队，全部由悬停说明逐条对上——说明里连 0 的那档
    // 也念出来，不然「2 · 5」这种少了位的读法会让人以为第三档没数据而不是没有。
    char label[24], tip[256];
    {
        const int v[3] = {g_pd.await_n, g_pd.run, g_pd.fail_n};
        label[0] = '\0';
        char part[16];
        for (int i = 0; i < 3; i++) {
            if (!v[i]) continue;              // 空档不占字位：菜单栏宽度是全局共享的稀缺资源
            snprintf(part, sizeof part, "%s%d", label[0] ? " · " : "", v[i]);
            strncat(label, part, sizeof label - strlen(label) - 1);
        }
    }
    sb_set_label(label);
    {
        char q[48] = "";
        if (g_pd.queue_n) {
            char qs[40];
            snprintf(qs, sizeof qs, T("sb_queued", g_loc), g_pd.queue_n);
            snprintf(q, sizeof q, " %s", qs);
        }
        // 「待查看」不进菜单栏那串数字（它不催人），但悬停说明得把它念出来，
        // 否则面板里待处理 8 与这里 2+1 对不上，读的人只会以为哪边算错了。
        char us[48] = "";
        if (g_pd.unseen_n) {
            char one[40];
            snprintf(one, sizeof one, T("sb_unseen", g_loc), g_pd.unseen_n);
            snprintf(us, sizeof us, " · %s", one);
        }
        snprintf(tip, sizeof tip, "%s %d · %s %d%s · %s %d%s · %s",
                 T("grp_await", g_loc), g_pd.await_n,
                 T("grp_run", g_loc), g_pd.run, q,
                 T("grp_fail", g_loc), g_pd.fail_n, us,
                 T("sb_hint", g_loc));
    }
    sb_set_tooltip(tip);
    // 悬停说明只在变的时候记一行：面板条数和菜单栏那串数字对不上时，先看这里到底发了什么，
    // 不必去悬停菜单栏（那块屏的状态不许为了取证去动）。
    {
        static char last_tip[256] = "";
        if (strcmp(last_tip, tip) != 0) {
            snprintf(last_tip, sizeof last_tip, "%s", tip);
            printf("[状态项] 悬停＝%s\n", tip);
            fflush(stdout);
        }
    }
    g_relayout = true;
}

// ─────────────────────────────────────────────────────────────────────────────
// 提醒：每轮重扫之后跑一次，与面板可见与否无关。
// 排在可见性判断之前是有原因的：这个 App 的全部卖点就是「人不在屏幕前也能被叫回来」，
// 面板收起时主循环直接 continue —— 挂在那后面就等于最需要它的那一档永远不响。
// ─────────────────────────────────────────────────────────────────────────────
static std::set<std::string> g_ledger;
static long g_alert_seq = -1;
static bool g_alert_first = true;

// 采集器的 agent id → 那家桌面 App 的 bundle id（返回 nullptr＝没有桌面端）。
// bundle id 是 2026-10-31 从各自 Info.plist 里读出来的，不是凭名字猜的：
// WorkBuddy=com.tencent.workbuddy.mac、Qoder=com.qoder.app、ZCode=dev.zcode.app。
// 用来回答「他此刻是不是正盯着那个 App」——是的话横幅只是噪音。
static const char* AgentBundle(const std::string& agent_id) {
    if (agent_id == "workbuddy") return "com.tencent.workbuddy.mac";
    if (agent_id == "qoder") return "com.qoder.app";
    if (agent_id == "zcode") return "dev.zcode.app";
    if (agent_id == "gemini") return "com.google.GeminiMacOS";
    if (agent_id == "antigravity") return "com.google.antigravity";
    return nullptr;   // Codex/Claude/OpenCode 本机只有 CLI，没有可被「正在看」的窗口
}

/// AGENTPING_FRONTMOST=<bundle id> 让探针假装「这台机器正显示那家 App」。
/// 没有它这条判据没法在不动他桌面的前提下验：真把 WorkBuddy 调到前台就是抢他的焦点。
static bool AppIsFront(const char* bid) {
    if (const char* forced = getenv("AGENTPING_FRONTMOST"))
        return forced[0] && strcmp(forced, bid) == 0;
    return ap_app_frontmost(bid) != 0;
}

static void RunAlertRound(const ap::Snapshot& s) {
    // g_cfg 不在这里读盘：设置屏的每次点击都当场 save_alert_cfg 回写 g_cfg，
    // 启动时 main 里 load 一次就够；再在这里 load 会把「刚点的那一下」擦回旧值，
    // 于是关掉的提醒下一轮又响了。
    if (g_alert_first) g_ledger = ap::load_alerted();   // 跨重启留住：昨天响过的今天不许多响
    // 「本轮刚开始静置」＝上一轮还在动、这一轮静置。只有这个跳变才允许响「已完成」那一档。
    // 第一次跑时 g_active 是空的，所以刚启动那一大片静置会话一条都不算跳变 —— 这正是
    // alert.h 里那条门要防的「第一次打开已完成就连吵十几轮」。
    std::set<std::string> cur, just_finished;
    for (const auto& ag : s.agents)
        for (const auto& se : ag.sessions) {
            const std::string k = ap::alert_key(ag.id, se.id);
            if (se.state != ap::ST_RESTING) cur.insert(k);
            else if (g_active.count(k)) just_finished.insert(k);
        }
    std::set<std::string> next;
    ap::AlertRound r = ap::select_alerts(s, g_ledger, g_cfg, &next, &just_finished);

    // 面板里点过「已读」的行不再吵；点过「稍后」的还没到恢复时刻也不吵。
    // 两条都要**从账本里摘掉**，否则恢复时刻一到它就变成「已提醒过」而永远不再响 ——
    // 那等于把「稍后」变成了「永不」。
    std::vector<ap::Pending> keep;
    int held = 0, too_young = 0;
    const double now = s.scanned_at > 0 ? s.scanned_at : std::time(nullptr);
    for (const auto& p : r.to_post) {
        const std::string pk = p.agent_id + "/" + p.session_id;
        const bool acked = g_ack.count(pk) > 0;
        auto li = g_later.find(pk);
        const bool snoozed = li != g_later.end() && now < li->second;
        if (acked || snoozed) {
            held++;
            next.erase(ap::alert_key(p.agent_id, p.session_id));
            continue;
        }
        // 「等你回复」刚出现时可能只是回合交接的那几秒：磁盘上「上一轮无错收尾」与
        // 「球真的回到你这边」写着同一条记录，而新一轮的用户消息还没落盘。先按住不发、
        // **也不记账**——记了就再也不会响；下一轮还在才算数。真卡授权/失败中断不套这道窗。
        if (ap::alert_too_young(p.state, now - p.last_activity)) {
            too_young++;
            next.erase(ap::alert_key(p.agent_id, p.session_id));
            fprintf(stderr, "[提醒] 按住 %s｜%s：这条状态只有 %.0fs，可能是回合交接\n",
                    p.agent_name.c_str(), p.title.c_str(), now - p.last_activity);
            fflush(stderr);
            continue;
        }
        keep.push_back(p);
    }
    int watching = 0, posted_n = 0;
    for (const auto& p : keep) {
        // 他正盯着那家 App 时，结果已经写在他眼前的聊天里，横幅只是噪音。
        // 只跳过投递、**保留账本**：这也是一种「已经送达」，他切走时不该再补响一次。
        if (const char* bid = AgentBundle(p.agent_id)) {
            if (AppIsFront(bid)) {
                watching++;
                fprintf(stderr, "[提醒] 跳过 %s｜%s：你正在看这家 App\n",
                        p.agent_name.c_str(), p.title.c_str());
                fflush(stderr);
                continue;
            }
        }
        // 标题里的状态词与面板同一份表：横幅说「等你授权」、面板说「等待确认」
        // 这种两处各念一套的分裂，用户只能靠猜来对齐。
        const char* word = p.state == ap::ST_FAILED ? T("failed", g_loc)
                       : p.state == ap::ST_AWAIT ? T("awaiting", g_loc)
                                                 : T("st_done", g_loc);
        const std::string title = p.agent_name + " · " + word;
        char why[512] = {0};
        posted_n++;
        int rc = ap_notify_post(title.c_str(), p.title.c_str(), p.agent_id.c_str(),
                                p.session_id.c_str(), g_cfg.sound ? 1 : 0, why, (int)sizeof why);
        // rc==3＝系统没在时限内回执：这条到底发没发出去不知道，所以**从账本里摘掉**，
        // 下轮重扫再试。记进账本就是把它静默丢掉 —— 比多响一次更糟的失效方式。
        if (rc == 3) next.erase(ap::alert_key(p.agent_id, p.session_id));
        fprintf(stderr, "[提醒] %s｜%s｜%s：%s\n", title.c_str(), p.title.c_str(),
                rc == 0 ? "横幅已投" : rc == 1 ? "兜底出声" : rc == 3 ? "没回执，下轮再试"
                                                                     : "两边都不通", why);
        fflush(stderr);
    }
    if (too_young || watching) {
        printf("[提醒] 本轮按住 %d 条（太新）、跳过 %d 条（你正在看那家 App）\n",
               too_young, watching);
        fflush(stdout);
    }
    // ── 券到账这一轮：接在同一本账之后，靠 claim: 前缀各扫各的 ────────────────
    // 这里必须自己 scan，不能读 g_pd.claims：那一份是「画那一趟」的产物，
    // 面板收起时主循环根本不去画，而提醒恰恰要在收起的时候干活。
    // 面板开着的时候整段跳过，而且**不记账**：本机实测踩过——App 一启动面板就是开着的，
    // 当轮就把当天那张券判成「已提醒」写进账本，于是横幅永远弹不出来（只有一句两秒的
    // toast）。跳过而不记账，等他收起面板的那一轮再真弹，才是「有通知」这句话的意思。
    int claim_posted = 0, claim_retired = 0, claim_hits = 0, claim_fresh = 0;
    if (!g_panelVisible) {
        const std::vector<ap::Claim> cs = ap::claims_scan(now);
        std::set<std::string> cnext;
        const ap::AlertRound cr = ap::select_claim_alerts(cs, next, g_cfg, &cnext);
        claim_hits = cr.hits; claim_fresh = cr.fresh;
        claim_retired = cr.retired;
        for (const auto& p : cr.to_post) {
            const ap::Claim* c = nullptr;
            for (const auto& x : cs) if (x.vendor == p.agent_id) { c = &x; break; }
            // 正文优先报数字：WorkBuddy 那条每天 100 credits，读数里有就说读数里的。
            char line[192];
            if (c && c->credit_known)
                snprintf(line, sizeof line, T("claim_credit", g_loc), (long long)c->credit);
            else
                snprintf(line, sizeof line, "%s", T("claim_open", g_loc));
            const std::string body = std::string(line) + " · " + T("claim_goto", g_loc);
            const std::string title = p.agent_name + " · " + T("claim_word", g_loc);
            // 自己画，不发系统横幅（2026-10-30 用户拍板）。两条理由：
            // ① 系统那条通道先要过「系统设置→通知」这道闸，本机实测档位是被关着，
            //    发出去只返回 1（出声），人眼前什么都没有，而账本照记＝这一期再也不弹；
            // ② 一旦他哪天开了权限，系统横幅和我们自己的卡会同时出现，同一件事响两遍。
            BannerItem bi;
            bi.agent = p.agent_id; bi.key = p.session_id; bi.title = title; bi.body = body;
            // 常驻之后同一家可能连着来两张（昨天的他没点，今天这张又出了）：换字，不叠第二行。
            // 叠上去那块卡会长高，而两行写着同一家「有券可领」的卡看不出是两件事。
            bool rewrote = false;
            for (auto& b : g_banners)
                if (b.agent == p.agent_id) { b = bi; rewrote = true; break; }
            if (!rewrote) g_banners.push_back(bi);
            claim_posted++;
            fprintf(stderr, "[权益提醒] %s｜%s｜自绘横幅在屏 %d 条%s\n", title.c_str(),
                    body.c_str(), (int)g_banners.size(),
                    rewrote ? "（同厂商换期，没叠第二行）" : "");
            fflush(stderr);
        }
        if (claim_posted && g_cfg.sound) {
            // 只在「这一轮真推了新横幅」时响一次。挂在 g_banners 非空上会每 3 秒重扫
            // 就补一声——横幅改成常驻之后，那张卡会一路响个没完（2026-10-30 活机
            // 日志在 8 秒版上就实测到一张卡补了三声）。
            char why[256] = {0};
            const int sr = ap_sound_test(why, (int)sizeof why);
            fprintf(stderr, "[权益提醒] 提示音%s：%s\n", sr == 0 ? "已出" : "没出成", why);
            fflush(stderr);
        }
        // 「上次提醒」的时刻得活过重启，所以落 settings.txt；只在真推了横幅那一轮写盘——
        // 这一轮每 3 秒跑一次，无条件写就把设置文件当心跳文件刷了。
        if (claim_posted) {
            g_cfg.last_claim_at = (long long)std::time(nullptr);
            std::string serr;
            if (!ap::save_alert_cfg(g_cfg, &serr))
                fprintf(stderr, "[权益提醒] 上次提醒的时刻没写进去：%s\n",
                        serr.empty() ? "原因未回" : serr.c_str());
            fflush(stderr);
        }
        next = std::move(cnext);
        if (cr.posted || cr.retired) {
            printf("[权益提醒] 命中 %d｜首次 %d｜发出 %d｜压掉 %d｜摘账 %d｜开关%s｜免打扰%s\n",
                   cr.hits, cr.fresh, cr.posted, cr.capped, cr.retired,
                   g_cfg.claims ? "开" : "关", g_cfg.dnd ? "开" : "关");
            fflush(stdout);
        }
    }
    // 撤掉倒计时之后，「这张券其实已经不用提醒了」只能靠每轮拿当前读数对一次键来收。
    // 这一小段故意放在 !g_panelVisible 那道门外面：面板开着的时候横幅虽然不画，但卡还挂在
    // g_banners 里，等他领完券把面板一收，屏上就剩下几张永远点不完的旧卡。
    if (!g_banners.empty()) {
        const std::vector<ap::Claim> live = ap::claims_scan(now);
        std::set<std::string> still;
        for (const auto& c : live) if (c.ready) still.insert(c.vendor);
        const size_t before = g_banners.size();
        g_banners.erase(std::remove_if(g_banners.begin(), g_banners.end(),
                                       [&](const BannerItem& b) { return !still.count(b.agent); }),
                        g_banners.end());
        if (g_banners.size() != before) {
            printf("[横幅] 券已不在可领状态，撤下 %zu 条（屏上剩 %zu 条）\n",
                   before - g_banners.size(), g_banners.size());
            fflush(stdout);
        }
    }
    g_ledger = next;
    std::string err;
    if (!ap::save_alerted(g_ledger, &err)) {
        fprintf(stderr, "[提醒] 账本写失败：%s —— 去重失效，下一轮会重发同一批\n",
                err.empty() ? "原因未回" : err.c_str());
        fflush(stderr);
    }
    if (g_alert_first || r.posted || r.retired || held || too_young || watching ||
        claim_posted || claim_retired) {
        printf("[提醒] 命中 %d｜首次 %d｜发出 %d｜压掉 %d｜摘账 %d｜已读/稍后按住 %d｜"
               "太新按住 %d｜正在看不发 %d｜券 %d/%d/%d｜账本 %zu 条｜免打扰%s｜刚静置 %zu 条\n",
               r.hits, r.fresh, posted_n, r.capped, r.retired, held,
               too_young, watching,
               claim_hits, claim_fresh, claim_posted, g_ledger.size(),
               g_cfg.dnd ? "开" : "关", just_finished.size());
        fflush(stdout);
    }
    // 跳变记忆每轮都要换，与「这一轮响没响」无关：挂着上一轮的旧集合，下一轮打开
    // 「已完成」就会拿几分钟前的动静的对家来响。
    g_active = std::move(cur);
    g_alert_first = false;
}

// drawPanel 每帧回填：内容真正用到的高度（R31 自适应收放；定义在 include 前供 r31 用）
// 能摆多高的预算。必须与「窗口现在多高」解耦：窗口是按内容收的，
// 若预算取当前窗口高，收窗→能摆更多行→再收窗会形成正反馈，每轮重扫只走一步，
// 实拍就会拍到「内容 340pt / 窗口 285pt」这种半收敛态（实测踩过）。
static float g_budgetH = 850.0f;

/// 窗口该收到多高：r20 是固定 640 高的浮层，内容超出走屏内滚动；只有屏幕放不下时才压到预算。
static int WantedWindowH() {
    // 右缘手柄那一档＝整条工作区高：卡片要能贴着指针停在任意高度，窗口本身不跟着收。
    if (g_winMode == WIN_EDGE) return g_waKnown ? g_waH : 900;
    // 横幅那一档不套 400 的下限：通知卡就该只有通知卡那么大，撑到 400 会变成一块空玻璃。
    // 认档不认 g_bannerActive：面板刚点开的那一帧两个标志都还立着，按标志取会把面板撑成横幅高。
    if (g_winMode == WIN_BANNER) return (int)(g_bannerH + 0.5f);
    // R31 的面板高跟内容走：几行会话就收成几行高（下不再挂一大截空白），
    // 上限仍是屏预算与 850。r20 三屏画不满 640，由各自 Draw 返回值兜住。
    float h = g_panelH;
    if (h < 400.0f) h = 400.0f;
    if (h > g_budgetH) h = g_budgetH;
    if (h > kCanvasH) h = (float)kCanvasH;
    return (int)(h + 0.5f);
}

/// r20 六屏同宽：都是 340pt 的浮层（设置也是同一张卡，不再单独 420）。
static int WantedWindowW() {
    if (g_winMode == WIN_EDGE) return kEdgeW;
    return kPanelW;
}

// ─────────────────────────────────────────────────────────────────────────────
// 右缘唤出手柄：几何、状态机、输入、绘制
// 稿子＝evidence/2026-11-01-edge-dock2/{dock.html,dock.css}（v5，2026-11-01 用户拍板那张深色舱）。
// 坐标全是窗口本地（窗口＝工作区 kEdgeW×H，右沿＝屏幕右沿），所以稿子的 right:14px 就是这里的
// kEdgeInset。每个盒子的尺寸都注了它抄自哪一条声明，几何以 measure_geom.py 量出的真渲染框为准
// （flex／line-height／mask contain 会让渲染框和声明值差 0.5pt，量出来才算抄对）。
// ─────────────────────────────────────────────────────────────────────────────
static bool EdgeAvailable() {
    return g_edgeHost && !g_edgeOff && g_waKnown && g_waW > kEdgeW + 40 && g_waH > 360;
}
static float EdgeZoneTop() { return 40.0f; }
static float EdgeZoneBot() { return (float)g_waH - 40.0f; }
/// 舱位：稿子 top:520px @1080 ≈ 工作区竖直中线。v5 的舱是常驻的，不跟指针上下走。
static float EdgeHome() { return (EdgeZoneTop() + EdgeZoneBot()) * 0.5f; }
static int EdgeWinX() { return g_waX + g_waW - kEdgeW; }
static int EdgeWinY() { return g_waY; }

struct ERect { float x, y, w, h; };
static bool Inside(const ERect& r, float x, float y) {
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}
/// 0 条静止：贴屏幕右沿的一道 3×56pt 细线（右头方、左头圆，不投影）。
/// 指针进右缘 kEdgeRevealX 带内，才长成 22×46pt 的小胶囊（右头方、左头圆）。
/// a 是这段生长的进度：几何从细线插值到胶囊，a＝1 时右缩进与窄柱同为 kEdgeInset。
static ERect EdgeNubRect() { return { (float)kEdgeW - 3.0f, g_edgeHy - 28.0f, 3.0f, 56.0f }; }
static ERect EdgeSliverRect(float a = 1.0f) {
    const float w = 3.0f + 19.0f * a;
    const float h = 56.0f - 10.0f * a;
    const float inset = kEdgeInset * a;   // a＝0 时右沿贴屏幕，与 EdgeNubRect 接得上
    return { (float)kEdgeW - inset - w, g_edgeHy - h * 0.5f, w, h };
}

/// 待处理清单：判据与段序都抄面板的 R31Waits——① 要你动手的（介入／失败）在前，
/// ② 今天跑完但还没看过的在后。段内是 age 升序，翻过来就是「等最久的在最上面」。
/// 柱摆不摆、剪影的一击跳哪，都从这一份来。
/// 11-02 用户实拍「面板里待处理 3、右缘却缩成一根箭头」＝这几处各自只认 G_AWAIT。
static std::vector<const UIRow*> EdgePendingRows() {
    std::vector<const UIRow*> seg[3];   // 0=介入 1=失败 2=跑完没看
    if (!g_edgeEmpty) {
        for (const auto& r : g_pd.rows) {
            const int g = GroupOf(r.state);
            if (g == G_AWAIT) { if (!r.inferred) seg[0].push_back(&r); }
            else if (g == G_FAIL) seg[1].push_back(&r);
            else if (g == G_DONE && r.unseen) seg[2].push_back(&r);
        }
    }
    std::vector<const UIRow*> out;
    for (int i = 0; i < 3; i++) {
        std::reverse(seg[i].begin(), seg[i].end());
        out.insert(out.end(), seg[i].begin(), seg[i].end());
    }
    return out;
}
/// 上面那份清单有几条。不 alloc，热路径（每帧判穿透）也用它。
static int EdgePendingN() {
    if (g_edgeEmpty) return 0;
    int n = 0;
    for (const auto& r : g_pd.rows) {
        const int g = GroupOf(r.state);
        if (DemandsYou(r) || (g == G_DONE && r.unseen)) n++;
    }
    return n;
}
/// 琥珀那类＝「要你动手」的条数＝待授权＋失败中断，与面板 R31Waits 第一段同一判据。
/// 数行而不是读 await_n：柱上的数字、表头计数、页脚「全部 N 条」必须是同一份清单，
/// 否则预览卡摆着 3 行、柱上却写 2（样例夹具就把 await_n 钉在 2 而与行数分叉过）。
static int EdgeCount() {
    if (g_edgeEmpty) return 0;
    int n = 0;
    for (const auto& r : g_pd.rows) {
        if (DemandsYou(r)) n++;
    }
    return n;
}
/// 待查看＝跑完了但没人看过的条数。与面板 G_DONE＋unseen 同一判据，同样数行不读
/// g_pd.unseen_n：柱上那行微计数和预览卡、面板表头必须指向同一份清单。
static int EdgeUnseenCount() {
    if (g_edgeEmpty) return 0;
    int n = 0;
    for (const auto& r : g_pd.rows)
        if (GroupOf(r.state) == G_DONE && r.unseen) n++;
    return n;
}

/// 柱上一枚剪影＝一家 agent 的点名。na＝要你动手的条数（待授权＋失败），ns＝今天跑完
/// 还没看过的条数；run＝这家此刻有会话在跑/排队。同一家 na>0 且 run 就是复合态：
/// 琥珀徽标照挂，外面再套薄荷环＋旋转弧（稿子 .cv-a.ar）；na>0 且 ns>0 时右下多一颗
/// 钢蓝小点（.b2），告诉你这家还有跑完没看的。
struct EdgeAgent {
    std::string id, initial;
    int na = 0, ns = 0;
    bool run = false;
    double ageA = 0;                  // 这家最久的那条「等你」
    const UIRow* jump = nullptr;      // 点这枚剪影跳到哪：最该动手的那条；只在跑＝那条在跑的
    const UIRow* runJump = nullptr;   // 跑条 chip 跳哪：这家最近有动静的在跑会话
};
static std::vector<EdgeAgent> g_edgeAgents;
static double g_edgeAgeA = 0, g_edgeAgeS = -1;  // 微计数行的代表时长：最久等你／最新完成

/// 每帧从 g_pd.rows 重摆。排序抄稿子 agentRows()：有「等你」的在前、按最久等你降序，
/// 其余按未看条数降序——只在跑的那几家自然落到最后。
static void EdgeBuildAgents() {
    g_edgeAgents.clear();
    g_edgeAgeA = 0; g_edgeAgeS = -1;
    if (g_edgeEmpty) return;
    std::map<std::string, size_t> idx;
    for (const auto& r : g_pd.rows) {
        const int g = GroupOf(r.state);
        const bool aw = DemandsYou(r);
        const bool un = g == G_DONE && r.unseen;
        const bool rn = !g_edgeNoRun && (g == G_RUN || g == G_QUEUE);
        if (!aw && !un && !rn) continue;
        auto it = idx.find(r.agent_id);
        if (it == idx.end()) {
            EdgeAgent a;
            a.id = r.agent_id; a.initial = r.initial;
            it = idx.emplace(r.agent_id, g_edgeAgents.size()).first;
            g_edgeAgents.push_back(std::move(a));
        }
        EdgeAgent& a = g_edgeAgents[it->second];
        if (aw) {
            a.na++;
            if (r.age > g_edgeAgeA) g_edgeAgeA = r.age;
            if (r.age > a.ageA) a.ageA = r.age;
        }
        if (un) {
            a.ns++;
            if (g_edgeAgeS < 0 || r.age < g_edgeAgeS) g_edgeAgeS = r.age;
        }
        if (rn) {
            a.run = true;
            if (!a.runJump || r.age < a.runJump->age) a.runJump = &r;
        }
    }
    // 剪影的一击跳「最该动手的那条」：与待处理清单同序（介入→失败→跑完没看）。
    for (const auto* r : EdgePendingRows()) {
        const auto it = idx.find(r->agent_id);
        if (it == idx.end()) continue;
        EdgeAgent& a = g_edgeAgents[it->second];
        if (!a.jump) a.jump = r;
    }
    for (auto& a : g_edgeAgents) if (!a.jump) a.jump = a.runJump;
    std::stable_sort(g_edgeAgents.begin(), g_edgeAgents.end(),
                     [](const EdgeAgent& x, const EdgeAgent& y) {
        const int nx = x.na > 0 ? 1 : 0, ny = y.na > 0 ? 1 : 0;
        if (nx != ny) return nx > ny;
        if (x.ageA != y.ageA) return x.ageA > y.ageA;
        return x.ns > y.ns;
    });
}

/// 预览卡当前摆哪一类的哪几行（最多三行，稿子 .peek 就摆三行）。
/// 琥珀＝等待最久优先（age 降序）；钢蓝＝最新完成优先（age 升序）。自己排，不吃
/// g_pd.rows 的行序——样例夹具不排序，面板的组内升序也只对「最久优先」那一半成立。
static int g_edgeRowN = 0;   // 卡上摆了几行（每帧回填，卡片高度靠它）
static std::vector<const UIRow*> EdgePeekRows(int kind) {
    std::vector<const UIRow*> out;
    if (!g_edgeEmpty) {
        for (const auto& r : g_pd.rows) {
            const bool hit = kind == 0 ? DemandsYou(r)
                                       : (GroupOf(r.state) == G_DONE && r.unseen);
            if (hit) out.push_back(&r);
        }
    }
    std::sort(out.begin(), out.end(), [kind](const UIRow* a, const UIRow* b) {
        return kind == 0 ? a->age > b->age : a->age < b->age;
    });
    if (out.size() > 3) out.resize(3);
    g_edgeRowN = (int)out.size();
    return out;
}
/// 跑条 chip 的数据源：一家在跑的 agent 一颗，顺序跟柱上那列剪影（稿子 running()）。
static std::vector<const UIRow*> EdgeRunChips() {
    std::vector<const UIRow*> out;
    for (const auto& a : g_edgeAgents)
        if (a.run && a.runJump) out.push_back(a.runJump);
    return out;
}

/// 柱与卡的全部命中框：每帧先量后画（EdgeInput 判命中、DrawEdge 画、出图回读都吃这一份）。
struct EdgeLayout {
    ERect col{0, 0, 0, 0};
    ERect microA{0, 0, 0, 0}, microS{0, 0, 0, 0};
    bool sep = false;
    float sepY = 0;
    std::vector<ERect> marks;      // 与 g_edgeAgents 平行（.cv-a 26×24）
    ERect card{0, 0, 0, 0};
    std::vector<ERect> chips;      // 与 g_edgeChipRows 平行
};
static EdgeLayout g_edgeLay;
static std::vector<const UIRow*> g_edgeChipRows;   // nullptr＝末尾那颗「+N」（点它进面板）

/// .colv{width:44px;padding:9px 0;gap:3px}：总高由「真画了什么」决定——
/// 微计数行 12（0 的那类不画）、两类都在时一道 .cv-sep（1px＋上下 margin 2＝5）、
/// 每枚剪影 24，孩子之间一律 3pt 缝。
static float EdgeColH() {
    const int na = EdgeCount(), ns = EdgeUnseenCount();
    float h = 18.0f;                              // padding 9×2
    int n = (int)g_edgeAgents.size();
    h += 24.0f * (float)g_edgeAgents.size();
    if (na > 0) { h += 12.0f; n++; }
    if (ns > 0) { h += 12.0f; n++; }
    if (na > 0 && ns > 0) { h += 5.0f; n++; }
    if (n > 1) h += 3.0f * (float)(n - 1);
    return h;
}
static ERect EdgeColRect() {
    const float h = EdgeColH();
    return { (float)kEdgeW - kEdgeInset - 44.0f, g_edgeHy - h * 0.5f, 44.0f, h };
}
/// 卡高＝表头 38 ＋ 行 44×N ＋ 跑条 30（没人在跑整条不画）＋ 页脚 32（稿子 anchorPeek 同式）。
static float EdgeCardH(bool withRun) {
    return 38.0f + 44.0f * (float)g_edgeRowN + (withRun ? 30.0f : 0.0f) + 32.0f;
}
static ERect EdgeCardRect() {
    const float h = EdgeCardH(!g_edgeChipRows.empty());
    float y = g_edgeHy - h * 0.5f;                // 锚在柱的竖直中线（稿子 anchorPeek）
    const float lo = 34.0f, hi = (float)g_waH - h - 20.0f;
    if (hi < lo) y = lo;
    else y = y < lo ? lo : (y > hi ? hi : y);
    // 稿子 right ＝ 6 ＋ 柱 44 ＋ 缝 12 ＝ 62
    return { (float)kEdgeW - 62.0f - 300.0f, y, 300.0f, h };
}
static void EdgeComputeLayout() {
    g_edgeLay = EdgeLayout{};
    g_edgeChipRows.clear();
    const ERect col = EdgeColRect();
    g_edgeLay.col = col;
    const float cx = col.x + col.w * 0.5f;
    float y = col.y + 9.0f;
    const int na = EdgeCount(), ns = EdgeUnseenCount();
    if (na > 0) { g_edgeLay.microA = {col.x, y, col.w, 12.0f}; y += 15.0f; }
    if (ns > 0) { g_edgeLay.microS = {col.x, y, col.w, 12.0f}; y += 15.0f; }
    if (na > 0 && ns > 0) { g_edgeLay.sep = true; g_edgeLay.sepY = y + 2.0f; y += 8.0f; }
    for (size_t i = 0; i < g_edgeAgents.size(); i++) {
        g_edgeLay.marks.push_back({cx - 13.0f, y, 26.0f, 24.0f});
        y += 27.0f;
    }
    const std::vector<const UIRow*> run = EdgeRunChips();
    const float h = EdgeCardH(!run.empty());
    float cy = g_edgeHy - h * 0.5f;
    const float lo = 34.0f, hi = (float)g_waH - h - 20.0f;
    if (hi < lo) cy = lo;
    else cy = cy < lo ? lo : (cy > hi ? hi : cy);
    const ERect card = { (float)kEdgeW - 62.0f - 300.0f, cy, 300.0f, h };
    g_edgeLay.card = card;
    if (run.empty()) return;
    // 跑条：标签「在跑」＋一家一颗 chip（9pt 旋转弧＋agent 名）。摆不下就截断，
    // 末尾补一颗「+N」——点它进面板，不让任何一家在卡上够不着。
    const float ry = card.y + 38.0f + 44.0f * (float)g_edgeRowN;
    const float labelW = TextWidth(T("edge_run", g_loc), g_loc, T_CHIP);
    float x = card.x + 14.0f + labelW + 7.0f;
    const float x1 = card.x + card.w - 14.0f;
    std::vector<float> widths;
    float total = -7.0f;
    for (const auto* r : run) {
        const float w = 23.0f + TextWidth(r->agent_id, g_loc, T_S115B);  // 7+9+5+文字+7
        widths.push_back(w);
        total += w + 7.0f;
    }
    size_t n = run.size();
    if (x + total > x1) {
        n = 0;
        float used = 0;
        while (n < run.size()) {
            const float plusW = 14.0f + TextWidth("+" + std::to_string(run.size() - n), g_loc, T_S115B);
            if (x + used + widths[n] + 7.0f + plusW > x1) break;
            used += widths[n] + 7.0f;
            n++;
        }
    }
    for (size_t i = 0; i < n; i++) {
        g_edgeChipRows.push_back(run[i]);
        g_edgeLay.chips.push_back({x, ry + 6.0f, widths[i], 18.0f});
        x += widths[i] + 7.0f;
    }
    if (n < run.size()) {
        const std::string plus = "+" + std::to_string(run.size() - n);
        const float w = 14.0f + TextWidth(plus, g_loc, T_S115B);
        g_edgeChipRows.push_back(nullptr);
        g_edgeLay.chips.push_back({x, ry + 6.0f, w, 18.0f});
    }
}

/// 有待处理或有会话在跑就摆 44pt 的柱；两者都没有时，静止是一道细线、指针推到跟前才长成胶囊。
/// 命中框跟着「长成什么样」走：还没长出来就只吃那 3pt 细线，别把桌面右侧凭空挡出一条。
static bool EdgeRunOn();
static bool EdgeHasWork() { return EdgePendingN() > 0 || EdgeRunOn(); }
static ERect EdgeHandleRect() {
    if (EdgeHasWork()) return g_edgeLay.col;
    return g_edgeReveal > 0.35f ? EdgeSliverRect(1.0f) : EdgeNubRect();
}
/// 指针落在这上面时窗口必须接收鼠标；其余地方一律穿透（见文件顶部那段）。
/// 展开时要连卡带柱一起吃鼠标，中间那 12pt 缝也算：手在两个零件之间挪一下不算「离开」，
/// 否则预览卡会在指尖底下自己崩掉（稿子里横移是活的）。
static bool EdgeWantsMouse(float x, float y) {
    if (Inside(EdgeHandleRect(), x, y)) return true;
    if (g_edgeState != EDGE_PEEK) return false;
    const ERect c = g_edgeLay.card, h = EdgeHandleRect();
    const float top = std::fmin(c.y, h.y), bot = std::fmax(c.y + c.h, h.y + h.h);
    return x >= c.x && x <= (float)kEdgeW && y >= top && y <= bot;
}
/// 指针这一处该预览哪一类：剪影按这家自己的构成（等你→琥珀，只有未看→钢蓝，
/// 只在跑→不指名），微计数行各认各类。-1＝这一处不指名（柱 padding／只在跑的剪影）。
static int EdgeKindAt(float x, float y) {
    for (size_t i = 0; i < g_edgeAgents.size() && i < g_edgeLay.marks.size(); i++) {
        if (!Inside(g_edgeLay.marks[i], x, y)) continue;
        const EdgeAgent& a = g_edgeAgents[i];
        return a.na > 0 ? 0 : (a.ns > 0 ? 1 : -1);
    }
    if (EdgeCount() > 0 && Inside(g_edgeLay.microA, x, y)) return 0;
    if (EdgeUnseenCount() > 0 && Inside(g_edgeLay.microS, x, y)) return 1;
    return -1;
}
static int EdgeDefaultKind() { return EdgeCount() > 0 ? 0 : 1; }
/// 当前这类被清空了就落到另一类（稿子：点完最后一条待查看→有待处理就切琥珀）。
static void EdgeKindFallback() {
    const int n = g_edgeKind == 0 ? EdgeCount() : EdgeUnseenCount();
    if (n == 0) g_edgeKind = EdgeDefaultKind();
}

static void EdgeSetState(int st, double now, const char* why) {
    if (g_edgeState == st) return;
    if (g_edgeTrace)
        fprintf(stderr, "[边缘] %.3f %d → %d（%s）hy=%.0f\n", now, g_edgeState, st, why, g_edgeHy);
    g_edgeState = st;
    g_edgeStateAt = now;
    g_edgeAnimUntil = now + (st == EDGE_PEEK ? 0.14 : 0.15);
    g_edgeRow = -1;
}
/// 收回预览卡：灯舱留在原位不动（v5 的舱是常驻的，不再跟着一起消失）。
/// 行数一并归零，否则下一次展开会拿上一轮的旧高度摆卡，第一帧短一截。
static void EdgeClose(double now, const char* why) {
    EdgeSetState(EDGE_IDLE, now, why);
    g_edgeHideAt = 0;
    g_edgeRow = -1;
    g_edgeRowN = 0;
}
static void EdgeLeave() {
    g_edgeHideAt = 0;
    g_edgeRow = -1;
    g_edgeRowN = 0;
    g_edgeState = EDGE_IDLE;
    g_edgeHy = EdgeHome();
}
static void EdgeOpenPanel() {
    ShowPanel();
    g_focusNext = true;
    g_modeDirty = true;
    printf("[边缘] 唤出面板\n");
    fflush(stdout);
}
/// 点预览卡的一行：先展面板再跳——落到会话级时 JumpTo 会把它收回去，
/// 落不到时面板留在屏上，LandingToast 那句回执才有地方显示（回执只画在 drawPanel 里）。
/// clearSeen＝这一击要不要记「看过」：预览卡上点待查看要记（稿子 pk-rows 的 splice），
/// 柱上点剪影不记（稿子 colv 的 click 只 jump）——那枚徽标报的是「等你动手」，
/// 顺手把人家跑完没看的也清掉，钢蓝那类就再也看不见了。
static void EdgeClickRow(const UIRow& r, int idx, bool clearSeen) {
    Hit h;
    h.act = HIT_JUMP;
    h.row = 300 + idx;
    h.zid = Zid(g_loc, 300 + idx, HIT_JUMP, 0);
    h.key = r.key;
    h.agent_id = r.agent_id;
    h.native_id = r.native_id;
    h.title = r.title;
    h.cwd = r.cwd;
    h.created = r.created;
    h.label = r.title;
    ShowPanel();
    // 预览卡的每一击都必须与面板里双击同一套账。只跳不记账，屏上那行就永远消不掉
    // （2026-11-02 用户实拍「右缘点开的不消失，面板点开的会消失」）。
    if (clearSeen) MarkSeen(r);
    JumpAndReport(h);
}
/// 一次点击落在谁身上。返回 true＝已处理（用于日志）。
static bool EdgeClick(float lx, float ly, double now) {
    if (g_edgeState == EDGE_PEEK) {
        const ERect card = g_edgeLay.card;
        if (Inside(card, lx, ly)) {
            const float yIn = ly - card.y;
            if (yIn >= 38.0f && yIn < 38.0f + 44.0f * (float)g_edgeRowN) {
                const int idx = (int)((yIn - 38.0f) / 44.0f);
                const std::vector<const UIRow*> rows = EdgePeekRows(g_edgeKind);
                if (idx >= 0 && idx < (int)rows.size()) {
                    printf("[边缘] 点预览卡第 %d 行：%s\n", idx + 1,
                           rows[(size_t)idx]->title.c_str());
                    fflush(stdout);
                    EdgeClickRow(*rows[(size_t)idx], idx, true);
                    // 钢蓝那类点一条少一条：清空了有待处理就切琥珀，都没有就收卡（稿子同径）。
                    if (g_edgeKind == 1 && EdgeUnseenCount() == 0) {
                        if (EdgeCount() > 0) { g_edgeKind = 0; EdgePeekRows(0); }
                        else EdgeClose(now, "待查看清空");
                    }
                    return true;
                }
            }
            for (size_t i = 0; i < g_edgeLay.chips.size(); i++) {
                if (!Inside(g_edgeLay.chips[i], lx, ly)) continue;
                const UIRow* r = g_edgeChipRows[i];
                if (r) {
                    printf("[边缘] 点跑条 chip：%s\n", r->agent_id.c_str());
                    fflush(stdout);
                    EdgeClickRow(*r, 40 + (int)i, false);
                } else {
                    EdgeOpenPanel();   // 「+N」：摆不下的那几家进面板看
                }
                return true;
            }
            EdgeOpenPanel();   // 表头 / 页脚：进面板
            return true;
        }
    }
    if (EdgeHasWork() && Inside(g_edgeLay.col, lx, ly)) {
        // 柱上点剪影：跳到这家最该动手的那条，不清「待查看」账（稿子 colv 的 click）。
        for (size_t i = 0; i < g_edgeLay.marks.size() && i < g_edgeAgents.size(); i++) {
            if (!Inside(g_edgeLay.marks[i], lx, ly)) continue;
            const EdgeAgent& a = g_edgeAgents[i];
            if (a.jump) {
                printf("[边缘] 点柱上剪影：%s\n", a.id.c_str());
                fflush(stdout);
                EdgeClickRow(*a.jump, 20 + (int)i, false);
            }
            return true;
        }
        EdgeOpenPanel();   // 微计数行与柱 padding：进面板（v5 那枚展开箭头的老路）
        return true;
    }
    if (!EdgeHasWork() && Inside(EdgeHandleRect(), lx, ly)) {   // 细线／小胶囊：进面板
        EdgeOpenPanel();
        return true;
    }
    if (g_edgeState == EDGE_PEEK) {   // 展开后点外面：收起（稿子的全局 click）
        EdgeClose(now, "卡外一击");
        return true;
    }
    return false;
}

static void EdgeInput(double now, float gx, float gy, bool have) {
    if (!have) return;
    const float lx = gx - (float)EdgeWinX();
    const float ly = gy - (float)EdgeWinY();
    // 柱高由「真画了什么」决定：先量，后面判命中才用得上真几何。
    EdgeKindFallback();
    EdgeBuildAgents();
    if (g_edgeState == EDGE_PEEK || g_edgeForce == EDGE_PEEK) EdgePeekRows(g_edgeKind);
    EdgeComputeLayout();

    // 取证：状态由环境变量钉死，不跑计时器；只按逻辑指针更新行悬停与点击。
    if (g_edgeForce >= 0) {
        const ERect card = g_edgeLay.card;
        if (g_edgeRowForce >= 0) g_edgeRow = g_edgeRowForce;
        else g_edgeRow = (g_edgeState == EDGE_PEEK && Inside(card, lx, ly))
                             ? (int)((ly - card.y - 38.0f) / 44.0f) : -1;
        if (g_edgeRow < 0 || g_edgeRow >= g_edgeRowN) g_edgeRow = g_edgeRowForce;
        g_edgeMark = g_edgeMarkForce;
        g_edgeChip = g_edgeChipForce;
        g_edgeColHot = Inside(g_edgeLay.col, lx, ly);
        if (g_edgeMark < 0) {
            for (size_t i = 0; i < g_edgeLay.marks.size(); i++)
                if (Inside(g_edgeLay.marks[i], lx, ly)) { g_edgeMark = (int)i; break; }
        }
        if (g_edgeChip < 0) {
            for (size_t i = 0; i < g_edgeLay.chips.size(); i++)
                if (Inside(g_edgeLay.chips[i], lx, ly)) { g_edgeChip = (int)i; break; }
        }
        // AGENTPING_EDGE_CLICK=N：对第 N 行发一次合成点击，走的是与真点击同一个 EdgeClick
        // 分发（含它那段行带命中算术），不另搭一条假路径。
        // 要等卡上真的摆了行才发：第一帧 EdgeInput 跑在 DrawEdge 前面时清单可能还没建，
        // 11-02 首次实跑就是被这一帧吃掉并消耗掉了这一次。
        if (g_edgeClickRow >= 0 && g_edgeState == EDGE_PEEK && g_edgeRowN > 0) {
            const int n = g_edgeClickRow;
            g_edgeClickRow = -1;                    // 一次性：连着发会把同一行消两次、行数越界
            if (n >= 0 && n < g_edgeRowN)
                EdgeClick(card.x + card.w * 0.5f, card.y + 38.0f + 44.0f * (float)n + 22.0f, now);
            else
                fprintf(stderr, "[边缘] AGENTPING_EDGE_CLICK=%d 越界（卡上摆 %d 行）\n", n, g_edgeRowN);
        }
        // 剪影与 chip 的合成点击同规：钉序号不钉坐标，几何漂了序号仍落在同一枚上。
        if (g_edgeMarkClick >= 0 && EdgeHasWork() && !g_edgeLay.marks.empty()) {
            const int n = g_edgeMarkClick;
            g_edgeMarkClick = -1;
            if (n >= 0 && n < (int)g_edgeLay.marks.size()) {
                const ERect m = g_edgeLay.marks[(size_t)n];
                EdgeClick(m.x + m.w * 0.5f, m.y + m.h * 0.5f, now);
            } else {
                fprintf(stderr, "[边缘] AGENTPING_EDGE_MARK_CLICK=%d 越界（柱上摆 %zu 枚）\n",
                        n, g_edgeLay.marks.size());
            }
        }
        if (g_edgeChipClick >= 0 && g_edgeState == EDGE_PEEK && !g_edgeLay.chips.empty()) {
            const int n = g_edgeChipClick;
            g_edgeChipClick = -1;
            if (n >= 0 && n < (int)g_edgeLay.chips.size()) {
                const ERect c = g_edgeLay.chips[(size_t)n];
                EdgeClick(c.x + c.w * 0.5f, c.y + c.h * 0.5f, now);
            } else {
                fprintf(stderr, "[边缘] AGENTPING_EDGE_CHIP_CLICK=%d 越界（跑条摆 %zu 颗）\n",
                        n, g_edgeLay.chips.size());
            }
        }
        const bool down = ap_mouse_down();
        const bool clicked = down && !g_edgeDownPrev;
        g_edgeDownPrev = down;
        if (clicked && !g_shot_to) EdgeClick(lx, ly, now);
        return;
    }

    const bool onHandle = Inside(EdgeHandleRect(), lx, ly);
    // 唤出带：右缘 34pt、柱位上下各 80pt。指针一进这条带，细线就开始往胶囊长；
    // 它比胶囊宽得多，所以「推过来」这件事不会因为差一两 pt 而落空。
    g_edgeNear = onHandle || (lx >= (float)kEdgeW - kEdgeRevealX &&
                              std::fabs(ly - g_edgeHy) <= kEdgeRevealY);
    // 柱上悬停：指针压着哪枚剪影，哪枚出 hover 底。
    g_edgeMark = -1;
    g_edgeChip = -1;
    g_edgeColHot = EdgeHasWork() && Inside(g_edgeLay.col, lx, ly);
    if (g_edgeColHot) {
        for (size_t i = 0; i < g_edgeLay.marks.size(); i++)
            if (Inside(g_edgeLay.marks[i], lx, ly)) { g_edgeMark = (int)i; break; }
    }
    if (g_edgeState == EDGE_PEEK) {
        const ERect card = g_edgeLay.card;
        g_edgeRow = Inside(card, lx, ly) ? (int)((ly - card.y - 38.0f) / 44.0f) : -1;
        if (g_edgeRow < 0 || g_edgeRow >= g_edgeRowN) g_edgeRow = -1;
        for (size_t i = 0; i < g_edgeLay.chips.size(); i++)
            if (Inside(g_edgeLay.chips[i], lx, ly)) { g_edgeChip = (int)i; break; }
        // 悬停即换类（稿子 hoverOpen）：剪影/微计数指到哪类就摆哪类；只在跑的剪影
        // 不指名，卡保持当前类。换类不重进入场动画——卡没收，只是内容换了。
        if (g_edgeColHot) {
            const int k = EdgeKindAt(lx, ly);
            if (k >= 0 && k != g_edgeKind) {
                const int n = k == 0 ? EdgeCount() : EdgeUnseenCount();
                if (n > 0) {
                    g_edgeKind = k;
                    EdgePeekRows(k);
                    EdgeComputeLayout();
                    g_edgeRow = -1;
                }
            }
        }
        if (EdgeWantsMouse(lx, ly)) {
            g_edgeHideAt = 0;
        } else if (g_edgeHideAt == 0) {
            g_edgeHideAt = now + 0.42;
        }
        if (g_edgeHideAt > 0 && now >= g_edgeHideAt) EdgeClose(now, "离开窄柱");
    } else {
        g_edgeHideAt = 0;
        g_edgeRow = -1;
        // 指针压到柱上就展，不再先等 120ms（11-02 用户实拍：「移过去半天才展示」）。
        // 清单空了才不展——卡要摆的就是这份清单，空着展出来是张空卡。
        if (onHandle && EdgePendingN() > 0) {
            const int k = EdgeKindAt(lx, ly);
            g_edgeKind = k >= 0 ? k : EdgeDefaultKind();
            EdgePeekRows(g_edgeKind);   // 先量行数，卡片高度进场那一帧就得是对的
            EdgeComputeLayout();
            EdgeSetState(EDGE_PEEK, now, "指针落到窄柱");
        }
    }

    if (EdgeWantsMouse(lx, ly)) {
        const bool down = ap_mouse_down();
        const bool clicked = down && !g_edgeDownPrev;
        g_edgeDownPrev = down;
        if (clicked && !g_shot_to) EdgeClick(lx, ly, now);
    } else {
        g_edgeDownPrev = ap_mouse_down();
    }
}

// ── 绘制原子 ────────────────────────────────────────────────────────────────
// 每条颜色后面写着它抄自稿子的哪一句；alpha 都是 声明值×255 四舍五入，没有自己加的。
// F 窄柱（2026-11-07 拍板）回到半透明渐变底：.92/.95 的柱、.95/.96 的卡压在白桌面上
// 合成后仍接近实心（稿子在浅色壁纸上逐格量过对比度），与 11-02 那版 .50 的「假通透」
// 不是一档——那一版字掉到 WCAG 4.5 以下才改的实心，这一版没有那个问题。
static const ImU32 kEdgeSteelHi = IM_COL32(195, 212, 238, 255);   // --steel-hi #C3D4EE
static const ImU32 kColTop      = IM_COL32(26, 29, 35, 235);     // .colv 渐变上 rgba(26,29,35,.92)
static const ImU32 kColBot      = IM_COL32(10, 12, 16, 242);     // .colv 渐变下 rgba(10,12,16,.95)
static const ImU32 kCardTop     = IM_COL32(28, 33, 41, 242);     // .peek 渐变上 rgba(28,33,41,.95)
static const ImU32 kCardBot     = IM_COL32(18, 22, 28, 245);     // .peek 渐变下 rgba(18,22,28,.96)
static const ImU32 kBageHi      = IM_COL32(246, 190, 99, 255);   // 琥珀徽标/计数丸渐变上 #F6BE63
static const ImU32 kBageLo      = IM_COL32(221, 145, 38, 255);   // 琥珀徽标/计数丸渐变下 #DD9126
static const ImU32 kBageInk     = IM_COL32(43, 26, 2, 255);      // .cv-a.ka .b{color:#2B1A02}
static const ImU32 kMint        = IM_COL32(124, 232, 207, 255);  // 在跑薄荷 #7CE8CF
static const ImU32 kKnockout    = IM_COL32(10, 12, 16, 230);     // 徽标/小点的挖空边 rgba(10,12,16,.9)
static const ImU32 kMicroAN     = IM_COL32(253, 244, 227, 255);  // .cv-t.a .n{color:#FDF4E3}
static const ImU32 kMicroAT     = IM_COL32(243, 183, 90, 204);   // .cv-t.a .t{rgba(243,183,90,.80)}
static const ImU32 kMicroSN     = IM_COL32(220, 230, 245, 255);  // .cv-t.s .n / .ks .b{color:#DCE6F5}
static const ImU32 kMicroST     = IM_COL32(195, 212, 238, 140);  // .cv-t.s .t{rgba(195,212,238,.55)}
static const ImU32 kMarkAmber   = IM_COL32(246, 190, 99, 242);   // .cv-a.ka .g i{rgba(246,190,99,.95)}
static const ImU32 kMarkSteel   = IM_COL32(195, 212, 238, 217);  // .cv-a.ks .g i{rgba(195,212,238,.85)}
static const ImU32 kMarkRun     = IM_COL32(124, 232, 207, 242);  // .cv-a.kr .g i{rgba(124,232,207,.95)}
static const ImU32 kMarkLetter  = IM_COL32(240, 244, 251, 224);  // 字母回退/卡上剪影 rgba(240,244,251,.88)
static const ImU32 kPeekInk     = IM_COL32(238, 242, 248, 255);  // .peek{color:#EEF2F8}
static const ImU32 kPeekAge     = IM_COL32(238, 242, 248, 128);  // .row .age{rgba(238,242,248,.50)}
static const ImU32 kPeekSort    = IM_COL32(238, 242, 248, 117);  // .sort/.rl{rgba(238,242,248,.46)}
static const ImU32 kPeekUp      = IM_COL32(238, 242, 248, 102);  // footer .up{rgba(238,242,248,.40)}
static const ImU32 kPeekAll     = IM_COL32(238, 242, 248, 199);  // footer .all/.rchip{rgba(238,242,248,.78)}
static const ImU32 kChevInkSlim = IM_COL32(255, 255, 255, 143);  // .sliver{color:rgba(255,255,255,.56)}

/// CSS 的 0.5px 描边落在半像素上：AddRect 的 thickness 直接给 .5 就是这一条。
static void EdgeStroke(ImDrawList* dl, const ERect& r, ImU32 col, float rad, float th = 1.0f) {
    dl->AddRect(ImVec2(r.x + th * 0.5f, r.y + th * 0.5f),
                ImVec2(r.x + r.w - th * 0.5f, r.y + r.h - th * 0.5f), col, rad, 0, th);
}
/// 落影＝形状与二维高斯的卷积。以前在 GPU 上现算：一圈圈套起来的矩形，每圈沿边再切成渐变条。
/// 三代都留下台阶——10:42 白桌面上四块矩形鬼影（带按「那条边中段」一个常数铺）；11:23 断点列上
/// 一排 1–5 灰阶的竖纹（相邻渐变条在共边上各少半覆盖）；11:37 整片等高梯田（改成一层套一层的
/// 等高矩形后，每层自己的边界就成了台阶）。根因是同一个：连续场由有限个仿射片元拼出来，拼缝
/// 就是台阶，换一种切法只是换一种缝。
/// 现在把卷积挪到 CPU 上，烘成一张只存浓淡的纹理（按形状缓存，只在形状变了的那一帧重烘），
/// 一帧发一个带纹理的四边形：双线性连续，没有缝可留。纹理与颜色、浓淡、位置、位移 dy 都无关——
/// RGB 恒白、A 存覆盖率，颜色和 a0 由顶点色乘进去（本机后端的 shader 就是 Frag_Color * texel）。
/// 算法：纵轴先积成闭式（形状在第 u 列是区间 [-h(u),h(u)]，一竖条对高斯的积分＝两个 erf），
/// 再沿横轴对它做一次高斯卷积（中点法，步长＝纹素）。与逐点二维积分同值，但一次烘的 erf 从
/// 60 万次降到 20 万次，而且只在重建时跑。
/// 形状内那一片在烘完置 0：CSS 的 box-shadow 被元素自己的底挡在背后，透不上来（实测 .dock 正中
/// α=0.503 正是声明的 .50 底）。预览卡入场那 190ms 底是半透明的，不置零就会在卡里糊出一层墨。
/// 置零按**没下移的形状**裁——稿子藏掉的是元素底下那块，不是「影」底下那块：11:47 第一版按
/// 下移后的形状裁，卡下方 dy 那一条影被整条抹掉，白桌面上描出一圈比卡还大的圆角轮廓线。
/// 所以纹理的坐标原点取在形状形心（不是影本体形心），dy 烘进图里，四边形也按形心摆。
static GLuint BakeShadowTex(float w, float h, float rr, float sig, float dy, float texel,
                            int& pw, int& ph) {
    const float halfW = w * 0.5f, halfH = h * 0.5f;
    const float ext = 3.6f * sig;                                  // 3.6σ 外覆盖率 <0.02%，截在这
    pw = std::max(2, (int)std::ceil(2.0f * (halfW + ext) / texel));
    ph = std::max(2, (int)std::ceil(2.0f * (halfH + ext + std::fabs(dy)) / texel));
    const int nj = std::max(1, (int)std::ceil(2.0f * halfW / texel));   // 形状横轴切 nj 格
    if (((pw - nj) & 1) != 0) pw++;                                // 两套栅格同相位：格心差整数个纹素
    const int delta = (pw - nj) / 2;
    const int taps = std::max(1, (int)std::ceil(ext / texel));     // 核的半宽（格）
    const float inv = 1.0f / (sig * kSqrt2), s2 = 2.0f * sig * sig;
    const float ksc = texel / (sig * 2.5066282746f);               // 1/(σ√2π) × 步长

    std::vector<float> kern((size_t)pw + nj, 0.0f);                // 下标 = (i - j) + nj
    for (int p = -(nj - 1); p <= pw - 1; p++) {
        const float t = ((float)p - (float)delta) * texel;
        if (std::fabs(t) > ext) continue;
        kern[(size_t)(p + nj)] = ksc * std::exp(-t * t / s2);
    }
    std::vector<float> hy((size_t)ph * nj, 0.0f);                  // hy[k*nj+j]：第 j 竖条在第 k 行的纵向覆盖
    for (int j = 0; j < nj; j++) {
        const float u = ((float)j + 0.5f - 0.5f * (float)nj) * texel;
        const float o = std::min(std::fabs(u) - (halfW - rr), rr);
        const float hh = o <= 0.0f ? halfH
                       : (halfH - rr) + std::sqrt(std::max(0.0f, rr * rr - o * o));
        for (int k = 0; k < ph; k++) {
            const float v = ((float)k + 0.5f - 0.5f * (float)ph) * texel - dy;   // 影本体下移 dy
            hy[(size_t)k * nj + j] = 0.5f * ((float)std::erf((hh - v) * inv)
                                             + (float)std::erf((hh + v) * inv));
        }
    }
    std::vector<unsigned char> rgba((size_t)pw * ph * 4, 255);      // RGB 恒白，浓淡全在 A
    for (int k = 0; k < ph; k++) {
        const float* src = &hy[(size_t)k * nj];
        unsigned char* dst = &rgba[(size_t)k * pw * 4];
        const float y = ((float)k + 0.5f - 0.5f * (float)ph) * texel;
        const bool yin = std::fabs(y) <= halfH;
        for (int i = 0; i < pw; i++) {
            int j0 = i - delta - taps, j1 = i - delta + taps + 1;
            if (j0 < 0) j0 = 0;
            if (j1 > nj) j1 = nj;
            float acc = 0.0f;
            for (int j = j0; j < j1; j++) acc += src[j] * kern[(size_t)(i - j + nj)];
            const float x = ((float)i + 0.5f - 0.5f * (float)pw) * texel;
            const float qx = std::fabs(x) - (halfW - rr), qy = std::fabs(y) - (halfH - rr);
            if (yin && std::fabs(x) <= halfW &&
                (qx <= 0.0f || qy <= 0.0f || qx * qx + qy * qy <= rr * rr)) acc = 0.0f;
            const float a = acc * 255.0f + 0.5f;
            dst[i * 4 + 3] = (unsigned char)(a < 0.0f ? 0 : (a > 255.0f ? 255.0f : a));
        }
    }
    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, pw, ph, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    glBindTexture(GL_TEXTURE_2D, 0);
    return tex;
}

/// 落影纹理的缓存：键是**形状**（尺寸／夹过的圆角／σ／位移 dy／纹素），与颜色、浓淡、摆在哪都无关。
/// 纹理是 GL 资源，换窗口就是另一个命名空间（离屏取证自己起一个 context），键里必须带 context。
struct ShadowTex {
    float w = 0, h = 0, rr = 0, sig = 0, dy = 0, texel = 0;
    GLFWwindow* ctx = nullptr;
    GLuint tex = 0;
    int pw = 0, ph = 0;
};
static std::vector<ShadowTex> g_shadowTex;

/// 灯舱／预览卡／琥珀胶囊的落影。稿子：`box-shadow: 0 18px 40px rgba(0,0,0,.34), 0 3px 10px …`
/// ——CSS 的 blur 值是高斯直径，σ＝blur/2；dy 已经烘进图里，四边形就按形状的形心摆。
static void EdgeShadow(ImDrawList* dl, const ERect& r, float rad, float blur, float dy, ImU32 col) {
    const float sig = blur * 0.5f;
    if (sig < 0.3f || (col >> 24) == 0 || r.w <= 0.0f || r.h <= 0.0f) return;
    GLFWwindow* ctx = glfwGetCurrentContext();
    if (!ctx) return;
    const float halfW = r.w * 0.5f, halfH = r.h * 0.5f;
    const float rr = std::min(rad, std::min(halfW, halfH));   // CSS 的圆角也这么夹：.sliver 声明 12 实得 11
    const float texel = std::max(0.5f, std::min(1.0f, sig * 0.125f));   // 每个 σ 至少 8 个采样，且不粗于 1pt
    ShadowTex* e = nullptr;
    for (auto& c : g_shadowTex)
        if (c.ctx == ctx && c.w == r.w && c.h == r.h && c.rr == rr && c.sig == sig &&
            c.dy == dy && c.texel == texel) { e = &c; break; }
    if (!e) {
        if (g_shadowTex.size() > 24) {
            for (auto& c : g_shadowTex)
                if (c.ctx == ctx && c.tex) glDeleteTextures(1, &c.tex);
            g_shadowTex.clear();
        }
        ShadowTex ne;
        ne.w = r.w; ne.h = r.h; ne.rr = rr; ne.sig = sig; ne.dy = dy;
        ne.texel = texel; ne.ctx = ctx;
        ne.tex = BakeShadowTex(r.w, r.h, rr, sig, dy, texel, ne.pw, ne.ph);
        g_shadowTex.push_back(ne);
        e = &g_shadowTex.back();
    }
    const float cx = r.x + halfW, cy = r.y + halfH;
    const float sx = 0.5f * (float)e->pw * texel, sy = 0.5f * (float)e->ph * texel;
    dl->AddImage(ImTextureRef((ImTextureID)(intptr_t)e->tex),
                 ImVec2(cx - sx, cy - sy), ImVec2(cx + sx, cy + sy),
                 ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), col);
}
/// 稿子那枚展开箭头：viewBox 11×11、`M6.6 2.4 3.8 5.5 l2.8 3.1`、描边 1.35、圆头圆角。
/// ImGui 的 AddPolyline 没有圆线帽，折点两头各补一颗半径＝线宽一半的实心圆，折角本身也要补
/// （否则 12pt 处会豁一个口）——与 DrawIcon 同一套补法。
static void EdgeChevron(ImDrawList* dl, float cx, float cy, float size, ImU32 ink) {
    const float k = size / 11.0f, th = 1.35f * k;
    const ImVec2 p[3] = {ImVec2(cx + (6.6f - 5.5f) * k, cy + (2.4f - 5.5f) * k),
                         ImVec2(cx + (3.8f - 5.5f) * k, cy),
                         ImVec2(cx + (6.6f - 5.5f) * k, cy + (8.6f - 5.5f) * k)};
    dl->AddPolyline(p, 3, ink, 0, th);
    for (int i = 0; i < 3; i++) dl->AddCircleFilled(p[i], th * 0.5f, ink, 10);
}

/// F 窄柱（2026-11-07 拍板）：44pt 柱 = 微计数行 + 各家剪影 + 在跑薄荷晕。
/// 这一区只画；数据与命中框在上面的 EdgeBuildAgents／EdgeComputeLayout 里已经量好。
static bool EdgeMotionReduced();

/// 稿子 SIZE 表：qoder 13.8 / workbuddy 16.7 / zcode 14.1 / claude 16.0——
/// 柱上剪影盒子只有 18pt，这一套按柱稿自己的墨量配（各家字形粗细不同，同号画出来重量不一）。
static float EdgeMarkPx(const std::string& agent) {
    return agent == "qoder" ? 13.8f : agent == "workbuddy" ? 16.7f
         : agent == "zcode" ? 14.1f : agent == "claude" ? 16.0f
         : agent == "opencode" ? 15.0f : agent == "qwenworkcn" ? 15.0f
         : agent == "pi" ? 13.5f : agent == "codex" ? 16.7f
         : agent == "dsh" ? 18.0f : agent == "gemini" ? 16.0f
         : agent == "antigravity" ? 16.8f : 0.0f;
}
/// 一枚剪影：有位图按 SIZE 表画；没有的回退 11px/600 首字母（稿子 markHTML 的 fallback）。
static void EdgeMark(ImDrawList* dl, float cx, float cy, const std::string& agent,
                     const std::string& initial, ImU32 ink) {
    // codex 的剪影 2026-11-13 重抠：OpenAI 结花（icon-chatgpt.icns 深色本体，最大连通域
    // + 紧 bbox 方化）。用户拍板「OpenAI 是这个结花，且柱上其他几家都不是彩色的」——
    // 蓝花瓷贴那版在这里扎眼，已撤；monochrome 剪影走回 MarkTex 主路，尺寸 16.7 对齐
    // workbuddy（结花紧裁满幅，观感一致）。
    const ImU64 tex = MarkTex(agent);
    if (tex) {
        const float px = EdgeMarkPx(agent);
        dl->AddImage((ImTextureID)tex, ImVec2(cx - px * 0.5f, cy - px * 0.5f),
                     ImVec2(cx + px * 0.5f, cy + px * 0.5f), ImVec2(0, 0), ImVec2(1, 1), ink);
        return;
    }
    // 没有剪影的五路（opencode/qwenworkcn/pi/codex）退回各自的官方 RGBA 瓷贴——
    // 字母块是最后手段，不再给「有贴图可用的路」用（2026-11-12 用户拍板）。
    const ImU64 tile = agent == "opencode" ? g_agent31TexOpenCode
                     : agent == "pi"       ? g_agent31TexPi
                     : 0;
    if (tile) {
        const float px = EdgeMarkPx(agent);
        dl->AddImageRounded((ImTextureID)tile, ImVec2(cx - px * 0.5f, cy - px * 0.5f),
                            ImVec2(cx + px * 0.5f, cy + px * 0.5f), ImVec2(0, 0), ImVec2(1, 1),
                            IM_COL32_WHITE, px * 0.22f);
        return;
    }
    const std::string g = initial.empty() ? std::string("?") : initial;
    DrawTextRun(dl, cx - TextWidth(g, g_loc, T_S11B) * 0.5f, TextMid(cy, T_S11B, g_loc),
                g, g_loc, ink, T_S11B);
}
// 44pt 柱宽只够「数＋单单位时长」："20h 35m" 会顶出两侧圆角；完整时长在预览卡行里。
static std::string EdgeAgeShort(double sec) {
    char buf[16];
    if (sec < 0) sec = 0;
    if (sec < 60) snprintf(buf, sizeof buf, "%ds", (int)sec);
    else if (sec < 3600) snprintf(buf, sizeof buf, "%dm", (int)(sec / 60));
    else if (sec < 86400) snprintf(buf, sizeof buf, "%dh", (int)(sec / 3600));
    else snprintf(buf, sizeof buf, "%dd", (int)(sec / 86400));
    return buf;
}
/// .cv-t：12pt 行里「数 11px/700 ＋ 时长 9px/600」gap 3，baseline 对齐——
/// 数的行框垂直居中，时长按同一根基线落（各自居中会让小字飘上半格）。
static void EdgeMicro(ImDrawList* dl, const ERect& r, const std::string& num,
                      const std::string& age, ImU32 nCol, ImU32 tCol) {
    const int fN = RefFace(T_S11B, g_loc), fT = RefFace(T_S9B, g_loc);
    const float cy = r.y + r.h * 0.5f;
    const float base = cy - Bake(T_S11B, fN) * 0.5f + AscentPx(T_S11B, fN);
    const float wn = TextWidth(num, g_loc, T_S11B), wt = TextWidth(age, g_loc, T_S9B);
    const float x = r.x + (r.w - wn - 3.0f - wt) * 0.5f;
    DrawTextRun(dl, x, base - AscentPx(T_S11B, fN), num, g_loc, nCol, T_S11B);
    DrawTextRun(dl, x + wn + 3.0f, base - AscentPx(T_S9B, fT), age, g_loc, tCol, T_S9B);
}
/// .cv-a .b：右上角计数徽标。min-w 11 / h 11 / pad 3 / r6；挖空边 1.5pt 先画一圈 inflated 底。
/// 琥珀＝渐变底深字；钢蓝＝.30 底＋1px .5 内环浅字（稿子两条分开写，照抄）。
static void EdgeBadge(ImDrawList* dl, const ERect& m, int n, bool amber) {
    const std::string num = std::to_string(n);
    const float tw = TextWidth(num, g_loc, T_TICKB);
    const float w = std::fmax(11.0f, tw + 6.0f);
    const ERect b = { m.x + m.w + 1.0f - w, m.y - 1.0f, w, 11.0f };
    const ERect ko = { b.x - 1.5f, b.y - 1.5f, b.w + 3.0f, b.h + 3.0f };
    GradRound(dl, ko.x, ko.y, ko.w, ko.h, 7.5f, kKnockout, kKnockout, 0);
    if (amber) {
        GradRound(dl, b.x, b.y, b.w, b.h, 6.0f, kBageHi, kBageLo, 0);
    } else {
        const ImU32 fill = IM_COL32(143, 169, 206, 77);   // rgba(143,169,206,.30)
        GradRound(dl, b.x, b.y, b.w, b.h, 6.0f, fill, fill, 0);
        EdgeStroke(dl, b, WithA(kEdgeSteelHi, 128), 6.0f, 1.0f);
    }
    DrawTextRun(dl, b.x + (b.w - tw) * 0.5f, TextMid(b.y + 5.5f, T_TICKB, g_loc),
                num, g_loc, amber ? kBageInk : kMicroSN, T_TICKB);
}
/// 稿子 border-top 那 90° 弧：24pt 盒、1.5pt 边 → 笔画中线 r11.25，顶象限，2.4s 一圈顺时针。
/// 减弱动效：相位钉 0、浓淡降到 .6——弧还在（「在跑」的可见标记），只是不再转。
static void EdgeSpinArc(ImDrawList* dl, float cx, float cy, float radius, double now) {
    const bool still = EdgeMotionReduced();
    const float rot = still ? 0.0f : (float)(6.28318530718 * std::fmod(now, 2.4) / 2.4);
    dl->PathClear();
    dl->PathArcTo(ImVec2(cx, cy), radius, rot - 2.35619449f, rot - 0.78539816f, 24);
    dl->PathStroke(WithA(kMint, still ? 153 : 242), 1.5f);
}
/// .cv-a.kr/ar::before：24pt 圆的 1px 实环（r12→13）＋ 8px 薄荷晕（.28）。
static void EdgeRunRing(ImDrawList* dl, float cx, float cy) {
    const ERect box = { cx - 12.0f, cy - 12.0f, 24.0f, 24.0f };
    EdgeShadow(dl, box, 12.0f, 8.0f, 0.0f, WithA(kMint, 71));
    dl->AddCircle(ImVec2(cx, cy), 12.5f, WithA(kMint, 89), 32, 1.0f);
}
/// .colv.run::after：inset -1 的 23r 外晕，14px/.34 ＋ 32px/.16 两层，2.8s 呼吸
/// （opacity .5→1，ease-in-out＝三角波过 smoothstep）。减弱动效：恒 1，晕不撤。
static void EdgeColBloom(ImDrawList* dl, const ERect& col, double now) {
    float op = 1.0f;
    if (!EdgeMotionReduced()) {
        const float t = (float)(std::fmod(now, 2.8) / 2.8);
        const float tri = t < 0.5f ? t * 2.0f : 2.0f - t * 2.0f;
        op = 0.5f + 0.5f * tri * tri * (3.0f - 2.0f * tri);
    }
    const ERect r = { col.x - 1.0f, col.y - 1.0f, col.w + 2.0f, col.h + 2.0f };
    EdgeShadow(dl, r, 23.0f, 14.0f, 0.0f, WithA(kMint, (int)(87.0f * op + 0.5f)));
    EdgeShadow(dl, r, 23.0f, 32.0f, 0.0f, WithA(kMint, (int)(41.0f * op + 0.5f)));
}
/// 44pt 窄柱本体。微计数行（0 不画）→ 双类分隔线 → 各家剪影（等你琥珀／没看钢蓝／只在跑薄荷）。
/// 同一 agent 等待＋在跑＝琥珀剪影＋薄荷环＋右下钢蓝小点（复合态，11-07 拍板）；
/// 弧最后画（稿子 ::after 在 DOM 末尾，压过徽标那一格）。
static void EdgeDrawColumn(ImDrawList* dl, double now) {
    const ERect r = g_edgeLay.col;
    const bool run = EdgeRunOn();
    const bool hot = g_edgeColHot;
    // 落影：静止/在跑 22px/.36＋5px/.30；悬停只留 22px/.40（稿子 :hover 那条；
    // .run 与 :hover 同优先级但写在后面，所以在跑时悬停不换影）。
    if (hot && !run) {
        EdgeShadow(dl, r, 22.0f, 22.0f, 8.0f, IM_COL32(0, 0, 0, 102));
    } else {
        EdgeShadow(dl, r, 22.0f, 22.0f, 8.0f, IM_COL32(0, 0, 0, 92));
        EdgeShadow(dl, r, 22.0f, 5.0f, 2.0f, IM_COL32(0, 0, 0, 77));
    }
    GradRound(dl, r.x, r.y, r.w, r.h, 22.0f, kColTop, kColBot, 0);
    // 内沿：在跑＝薄荷环；否则白环（悬停提亮）。顶/底沿受光只画圆角允许的那段弦。
    EdgeStroke(dl, r, run ? WithA(kMint, 128) : WithA(IM_COL32_WHITE, hot ? 66 : 46), 22.0f, 1.0f);
    {
        const float ins = R31InsetAt(r.y + 1.0f, r.y, r.h, 22.0f);
        const float x0 = r.x + ins, x1 = r.x + r.w - ins;
        if (x1 - x0 > 1.0f)
            dl->AddLine(ImVec2(x0, r.y + 0.5f), ImVec2(x1, r.y + 0.5f),
                        WithA(IM_COL32_WHITE, run ? 56 : (hot ? 92 : 77)), 1.0f);
    }
    if (!hot || run) {   // 稿子 :hover 那条没有底沿；.run 有 .05
        const float ins = R31InsetAt(r.y + r.h - 1.0f, r.y, r.h, 22.0f);
        const float x0 = r.x + ins, x1 = r.x + r.w - ins;
        if (x1 - x0 > 1.0f)
            dl->AddLine(ImVec2(x0, r.y + r.h - 0.5f), ImVec2(x1, r.y + r.h - 0.5f),
                        WithA(IM_COL32_WHITE, run ? 13 : 15), 1.0f);
    }
    if (run) EdgeColBloom(dl, r, now);
    const float cx = r.x + r.w * 0.5f;
    const int na = EdgeCount(), ns = EdgeUnseenCount();
    if (na > 0) EdgeMicro(dl, g_edgeLay.microA, std::to_string(na), EdgeAgeShort(g_edgeAgeA),
                          kMicroAN, kMicroAT);
    if (ns > 0) EdgeMicro(dl, g_edgeLay.microS, std::to_string(ns), EdgeAgeShort(g_edgeAgeS),
                          kMicroSN, kMicroST);
    if (g_edgeLay.sep)
        dl->AddLine(ImVec2(cx - 10.0f, g_edgeLay.sepY), ImVec2(cx + 10.0f, g_edgeLay.sepY),
                    WithA(IM_COL32_WHITE, 26), 1.0f);
    for (size_t i = 0; i < g_edgeAgents.size() && i < g_edgeLay.marks.size(); i++) {
        const EdgeAgent& a = g_edgeAgents[i];
        const ERect m = g_edgeLay.marks[i];
        const float mcx = m.x + m.w * 0.5f, mcy = m.y + m.h * 0.5f;
        if ((int)i == g_edgeMark)
            dl->AddRectFilled(ImVec2(m.x, m.y), ImVec2(m.x + m.w, m.y + m.h),
                              WithA(IM_COL32_WHITE, 18), 8.0f);   // .cv-a:hover{white .07}
        if (a.run) EdgeRunRing(dl, mcx, mcy);
        EdgeMark(dl, mcx, mcy, a.id, a.initial,
                 a.na > 0 ? kMarkAmber : (a.ns > 0 ? kMarkSteel : kMarkRun));
        if (a.na > 0) EdgeBadge(dl, m, a.na, true);
        else if (a.ns > 0) EdgeBadge(dl, m, a.ns, false);
        if (a.na > 0 && a.ns > 0) {   // .b2：右下 5pt 钢蓝小点＋1.5pt 挖空
            const ImVec2 c(m.x + m.w - 2.5f, m.y + m.h - 2.5f);
            dl->AddCircleFilled(c, 4.0f, kKnockout, 16);
            dl->AddCircleFilled(c, 2.5f, WithA(kEdgeSteelHi, 217), 16);
        }
        if (a.run) EdgeSpinArc(dl, mcx, mcy, 11.25f, now);
    }
}
/// 静止那一档：贴屏幕右沿的一道细线。没有落影、没有箭头——它只说「这里能推」，
/// 不承诺任何内容。浅色桌面上它是一条浅灰、深底上是一道中灰，两头都不再是一块死灰。
static void EdgeDrawNub(ImDrawList* dl, float k) {
    const int a = (int)(150.0f * k + 0.5f);
    if (a <= 0) return;
    const ERect r = EdgeNubRect();
    dl->AddRectFilled(ImVec2(r.x, r.y), ImVec2(r.x + r.w, r.y + r.h),
                      IM_COL32(140, 145, 154, a), r.w * 0.5f, ImDrawFlags_RoundCornersLeft);
}
/// 0 条、指针已到跟前：同一副材质收成 .sliver{width:22px;height:46px;border-radius:12px}，
/// 只剩那颗箭头。**不投落影**——这一档只在指针到跟前那 0.13 秒里存在，
/// 那圈 σ=12 的高斯在浅色桌面上糊成一条脏边（11-01 用户实拍指的就是它）。
static void EdgeDrawSliver(ImDrawList* dl, float a) {
    const ERect r = EdgeSliverRect(a);
    const float rad = r.w * 0.5f;
    const int A = (int)(255.0f * a + 0.5f);
    auto C = [&](ImU32 c) { return WithA(c, (int)(((c >> 24) & 0xFF) * A / 255)); };
    GradRound(dl, r.x, r.y, r.w, r.h, rad, C(kColTop), C(kColBot), 0);
    EdgeStroke(dl, r, WithA(IM_COL32_WHITE, (int)(46 * a)), rad, 0.5f);
    const float ins = R31InsetAt(r.y + 1.0f, r.y, r.h, rad);
    const float x0 = r.x + ins, x1 = r.x + r.w - ins;
    if (x1 - x0 > 1.0f)
        dl->AddLine(ImVec2(x0, r.y + 0.5f), ImVec2(x1, r.y + 0.5f),
                    WithA(IM_COL32_WHITE, (int)(66 * a)), 1.0f);
    EdgeChevron(dl, r.x + r.w * 0.5f, r.y + r.h * 0.5f, 10.0f * a,
                WithA(kChevInkSlim, (int)(143 * a)));
}

/// 预览卡（F 稿 .peek）：300pt、r18，右沿离屏幕 62pt（柱 44＋右缩 6＋缝 12）。
/// 琥珀＝待处理（等待最久优先）；钢蓝＝待查看（最新完成优先）——类别跟着柱上悬停的那一枚走。
/// 行最多三；下面一条 30pt 跑条（没人在跑整条撤）；页脚 32pt。高度在 EdgeCardH 里按同一份构成量。
static void EdgeDrawPeek(ImDrawList* dl, double now) {
    const int kind = g_edgeKind;
    const std::vector<const UIRow*> rows = EdgePeekRows(kind);
    const ERect r = g_edgeLay.card;
    // 入场：translateX(6) + 淡入 140ms（稿子 transition .14s ease）。
    float p = (float)((now - g_edgeStateAt) / 0.14);
    if (p < 0.0f) p = 0.0f;
    if (p > 1.0f) p = 1.0f;
    const float ease = 1.0f - (1.0f - p) * (1.0f - p);
    const float dx = 6.0f * (1.0f - ease);
    const int A = (int)(255.0f * ease + 0.5f);
    auto C = [&](ImU32 c) { return WithA(c, (int)(((c >> 24) & 0xFF) * A / 255)); };

    dl->PushClipRect(ImVec2(0, 0), ImVec2((float)kEdgeW, (float)g_waH), false);
    ERect q = r; q.x += dx;
    EdgeShadow(dl, q, 18.0f, 38.0f, 14.0f, C(IM_COL32(0, 0, 0, 117)));   // 0 14px 38px rgba(0,0,0,.46)
    EdgeShadow(dl, q, 18.0f, 8.0f, 3.0f, C(IM_COL32(0, 0, 0, 87)));      // 0 3px 8px rgba(0,0,0,.34)
    GradRound(dl, q.x, q.y, q.w, q.h, 18.0f, C(kCardTop), C(kCardBot), 0);
    EdgeStroke(dl, q, C(WithA(IM_COL32_WHITE, 38)), 18.0f, 1.0f);        // inset 0 0 0 1px white .15
    {
        const float ins = R31InsetAt(q.y + 1.0f, q.y, q.h, 18.0f);
        const float x0 = q.x + ins, x1 = q.x + q.w - ins;
        if (x1 - x0 > 1.0f)
            dl->AddLine(ImVec2(x0, q.y + 0.5f), ImVec2(x1, q.y + 0.5f),
                        C(WithA(IM_COL32_WHITE, 51)), 1.0f);             // inset 0 1px 0 white .20
    }

    const float hx = q.x + 14.0f, hr = q.x + q.w - 14.0f;
    const int total = kind == 0 ? EdgeCount() : EdgeUnseenCount();
    // 表头 38pt：题 12/600（letter-spacing .02em）＋计数丸＋右对齐排序说明。
    {
        const std::string lead = T(kind == 0 ? "r_needs_you" : "r_unseen_done", g_loc);
        const float ex = DrawTextRun(dl, hx, TextMid(q.y + 19.0f, T_S12B, g_loc), lead, g_loc,
                                     C(kPeekInk), T_S12B, 0.24f);
        const std::string cnt = std::to_string(total);
        const float cw = TextWidth(cnt, g_loc, T_S11B);
        const ERect pill = { ex + 7.0f, q.y + 19.0f - 8.0f, std::fmax(18.0f, cw + 10.0f), 16.0f };
        if (kind == 0) {
            GradRound(dl, pill.x, pill.y, pill.w, pill.h, 8.0f, C(kBageHi), C(kBageLo), 0);
        } else {
            const ImU32 fill = IM_COL32(143, 169, 206, 46);   // rgba(143,169,206,.18)
            GradRound(dl, pill.x, pill.y, pill.w, pill.h, 8.0f, C(fill), C(fill), 0);
            EdgeStroke(dl, pill, C(WithA(kEdgeSteelHi, 128)), 8.0f, 1.0f);
        }
        DrawTextRun(dl, pill.x + (pill.w - cw) * 0.5f, TextMid(q.y + 19.0f, T_S11B, g_loc),
                    cnt, g_loc, C(kind == 0 ? kBageInk : kEdgeSteelHi), T_S11B);
        const std::string sort = T(kind == 0 ? "r_longest_first" : "edge_newest", g_loc);
        DrawTextRight(dl, hr, TextMid(q.y + 19.0f, T_CHIP, g_loc), sort, g_loc, C(kPeekSort), T_CHIP);
        dl->AddLine(ImVec2(q.x + 1.0f, q.y + 37.5f), ImVec2(q.x + q.w - 1.0f, q.y + 37.5f),
                    C(WithA(IM_COL32_WHITE, 18)), 1.0f);
    }
    // 行 44pt：剪影 18pt 盒＋题 13/500＋时长 12；悬停整行 white .065、时长换成「打开 ›」12/600。
    for (int i = 0; i < (int)rows.size(); i++) {
        const UIRow& row = *rows[(size_t)i];
        const float y0 = q.y + 38.0f + 44.0f * (float)i, cy = y0 + 22.0f;
        const bool hot = g_edgeRow == i;
        if (hot)
            dl->AddRectFilled(ImVec2(q.x, y0), ImVec2(q.x + q.w, y0 + 44.0f),
                              C(WithA(IM_COL32_WHITE, 17)));      // .row:hover{white .065}
        EdgeMark(dl, q.x + 23.0f, cy, row.agent_id, row.initial, C(kMarkLetter));
        const std::string age = Dur(row.age, g_loc);
        const std::string open = T("edge_open", g_loc);
        const float rightW = hot ? TextWidth(open, g_loc, T_S12B) : TextWidth(age, g_loc, T_S12);
        const float tx = q.x + 42.0f;
        const float tmax = hr - rightW - 10.0f - tx;
        const std::string title = ClipToWidth(row.title.empty() ? row.project : row.title,
                                              tmax > 8.0f ? tmax : 8.0f, g_loc, T_S13M);
        DrawTextRun(dl, tx, TextMid(cy, T_S13M, g_loc), title, g_loc, C(kPeekInk), T_S13M);
        if (hot)
            DrawTextRight(dl, hr, TextMid(cy, T_S12B, g_loc), open, g_loc, C(kEdgeSteelHi), T_S12B);
        else
            DrawTextRight(dl, hr, TextMid(cy, T_S12, g_loc), age, g_loc, C(kPeekAge), T_S12);
        if (i + 1 < (int)rows.size())   // :last-of-type 没有下边线
            dl->AddLine(ImVec2(q.x + 1.0f, y0 + 43.5f), ImVec2(q.x + q.w - 1.0f, y0 + 43.5f),
                        C(WithA(IM_COL32_WHITE, 13)), 1.0f);
    }
    float fy = q.y + 38.0f + 44.0f * (float)rows.size();
    // 跑条 30pt：「在跑」＋一家一颗 chip（9pt 旋转弧＋名 11.5/600）。没人在跑整条不画。
    if (!g_edgeLay.chips.empty()) {
        dl->AddLine(ImVec2(q.x + 1.0f, fy + 0.5f), ImVec2(q.x + q.w - 1.0f, fy + 0.5f),
                    C(WithA(IM_COL32_WHITE, 18)), 1.0f);
        DrawTextRun(dl, hx, TextMid(fy + 15.0f, T_CHIP, g_loc), T("edge_run", g_loc), g_loc,
                    C(kPeekSort), T_CHIP);
        const int runN = (int)EdgeRunChips().size();
        for (size_t i = 0; i < g_edgeLay.chips.size(); i++) {
            ERect c = g_edgeLay.chips[i]; c.x += dx;
            const bool plus = g_edgeChipRows[i] == nullptr;
            const bool hot = (int)i == g_edgeChip;
            const ImU32 fill = WithA(kMint, hot ? 38 : 20);   // .08／hover .15
            GradRound(dl, c.x, c.y, c.w, c.h, 8.0f, C(fill), C(fill), 0);
            EdgeStroke(dl, c, C(WithA(kMint, 56)), 8.0f, 1.0f);   // inset mint .22
            std::string text;
            float tx = c.x + 7.0f;
            if (plus) {
                text = "+" + std::to_string(runN - (int)i);
            } else {
                EdgeSpinArc(dl, c.x + 11.5f, c.y + 9.0f, 3.75f, now);
                tx += 14.0f;   // 9pt 弧盒＋5pt gap
                text = g_edgeChipRows[i]->agent_id;
            }
            DrawTextRun(dl, tx, TextMid(c.y + 9.0f, T_S115B, g_loc), text, g_loc,
                        C(kPeekAll), T_S115B);
        }
        fy += 30.0f;
    }
    // 页脚 32pt：左「更新于 hh:mm」11/.40，右「查看全部 N 条 ›」12/500/.78。
    {
        dl->AddLine(ImVec2(q.x + 1.0f, fy + 0.5f), ImVec2(q.x + q.w - 1.0f, fy + 0.5f),
                    C(WithA(IM_COL32_WHITE, 18)), 1.0f);
        char fresh[64];
        snprintf(fresh, sizeof fresh, T("edge_updated", g_loc), ClockOf(g_pd.now).c_str());
        DrawTextRun(dl, hx, TextMid(fy + 16.0f, T_CHIP, g_loc), fresh, g_loc, C(kPeekUp), T_CHIP);
        char all[64];
        snprintf(all, sizeof all, T("edge_all", g_loc), total);
        DrawTextRight(dl, hr, TextMid(fy + 16.0f, T_TOOL, g_loc), all, g_loc, C(kPeekAll), T_TOOL);
    }
    dl->PopClipRect();
}

/// 这位用户要不要少动。开机读一次并缓存：macOS 那一格偏好没有公开的「值变了」通知可挂
/// （只有 HIServices 里下划线开头的私有符号，不链），所以翻完系统设置要重启 Agent Ping 才
/// 生效——这是明写的边界，不是漏的。
/// AGENTPING_REDUCE_MOTION=1/0 把这条分支钉住给取证用：实拍那台机器上系统值是 0，
/// 不钉就拍不到冻结那一格（也不去动他的无障碍设置）。
static bool EdgeMotionReduced() {
    static const bool reduced = [] {
        char src[160] = "";
        int v = ap_reduce_motion(src, (int)sizeof src);
        const char* ov = getenv("AGENTPING_REDUCE_MOTION");
        const bool forced = ov && *ov;
        if (forced) v = (*ov == '0') ? 0 : 1;
        fprintf(stderr, "[减弱动效] %d · %s%s\n", v, src,
                forced ? "（AGENTPING_REDUCE_MOTION 覆盖）" : "");
        fflush(stderr);
        return v != 0;
    }();
    return reduced;
}

/// 细线↔胶囊的进度：进带 130ms、离带 200ms（收回比展开慢，手在边缘蹭来蹭去时不会抖）。
/// 有待介入时恒为 1——那块舱是提醒的本体，不能藏。
static void EdgeRevealStep(double now, bool hasWork) {
    bool want = hasWork || g_edgeNear || g_edgeState == EDGE_PEEK;
    if (g_edgeRevealForce >= 0) want = g_edgeRevealForce > 0;
    if (g_edgeRevealAt < 0) g_edgeRevealAt = now;
    const float dt = (float)std::min(0.05, std::max(0.0, now - g_edgeRevealAt));
    g_edgeRevealAt = now;
    const float to = want ? 1.0f : 0.0f;
    if (g_edgeReveal == to) return;
    g_edgeRevealTo = to;
    // 减弱动效时这一步直接落到位：130/200ms 那一段是「尺寸变化」，正是要被减掉的东西。
    const float sp = EdgeMotionReduced() ? 1.0e6f
                                         : 1.0f / (to > g_edgeReveal ? 0.13f : 0.20f);
    g_edgeReveal = to > g_edgeReveal ? std::min(to, g_edgeReveal + dt * sp)
                                     : std::max(to, g_edgeReveal - dt * sp);
    if (g_edgeReveal != to) g_edgeRevealUntil = now + 0.05;
}

/// 「有会话在跑」的一句话判据：柱的薄荷晕、剪影环、卡上跑条都吃它，出帧闸门也认它。
/// g_edgeEmpty 是「空态版面」取证口——空态就是连在跑也没有，否则 nub/sliver 两张拍不出。
static bool EdgeRunOn() { return g_pd.run > 0 && !g_edgeNoRun && !g_edgeEmpty; }

/// 在跑的那些环与弧动不停。「减弱动效」开着时它们仍然要画——撤掉等于把「有会话在跑」
/// 弄回看不见——只是相位钉死。出帧闸门认这句而不是 EdgeRunOn()：不动时画面是静的，
/// 还按动画每帧刷就是空转。
static bool EdgeRunMoves() { return EdgeRunOn() && !EdgeMotionReduced(); }

/// 右缘一帧：有待处理或有在跑＝44pt 窄柱；两者都无＝细线，指针推到跟前才长成胶囊。
/// 预览卡后画——稿子 z-index .peek 45 压 .colv 30，卡的落影落在柱那一侧。
static void DrawEdge(ImDrawList* dl, double now) {
    const bool has = EdgeHasWork();
    EdgeRevealStep(now, has);
    if (has) {
        // EdgeInput 在无指针位置的第一帧会早退，这里把同一份量再算一遍（幂等），
        // 保证出图的第一帧柱高／卡位就是真几何，不是上一轮的旧值。
        EdgeKindFallback();
        EdgeBuildAgents();
        if (g_edgeState == EDGE_PEEK) EdgePeekRows(g_edgeKind);
        EdgeComputeLayout();
        EdgeDrawColumn(dl, now);
    } else {
        const float a = g_edgeReveal;
        if (a < 1.0f) EdgeDrawNub(dl, 1.0f - a);
        if (a > 0.004f) EdgeDrawSliver(dl, a);
    }
    if (g_edgeState == EDGE_PEEK) EdgeDrawPeek(dl, now);
}

static const char* WinModeName(int m) {
    switch (m) {
        case WIN_PANEL:  return "面板";
        case WIN_BANNER: return "横幅";
        case WIN_EDGE:   return "灯舱";
        default:         return "收着";
    }
}
/// 切换鼠标穿透走平台层：GLFW 3.4 以下没有 GLFW_MOUSE_PASSTHROUGH（Debian 12 停在 3.3.8），
/// 那条路得由 X11 的 ShapeInput 补。做不到时明说一句并且只说一次——静默继续等于在桌面上
/// 留一条吞点击的透明竖条；每帧一条又会把真信号埋掉。
static void ApPass(GLFWwindow* w, bool on) {
    char reason[96] = {0};
    const int r = ap_set_mouse_passthrough(w, on ? 1 : 0, reason, (int)sizeof reason);
    static bool complained = false;
    if (r < 0 && !complained) {
        complained = true;
        printf("[穿透] 做不到：%s｜这条带会挡住它覆盖区域的点击\n", reason);
        fflush(stdout);
    }
    if (getenv("AGENTPING_EDGE_HITPROBE"))
        printf("[穿透] 设为%s → %s%s\n", on ? "穿透" : "收点击", reason, r < 0 ? "（未生效）" : "");
}
/// 同一块窗口换形态只走这一处：show/hide、尺寸、位置、焦点、鼠标穿透全在这里落地。
/// 别处只改意图（g_panelVisible / g_bannerActive）并置 g_modeDirty——两处各自 show/hide
/// 会在同一帧里把窗口横竖各摆一次，实测闪成一条线。
/// 目标优先级：横幅 > 面板 > 右缘手柄 > 收着（横幅只在面板没占着窗口时才露脸）。
static int ApplyWindowMode() {
    if (!g_win) return 0;
    int target;
    if (g_bannerActive && !g_panelVisible) target = WIN_BANNER;
    else if (g_panelVisible) target = WIN_PANEL;
    else if (EdgeAvailable()) target = WIN_EDGE;
    else target = WIN_HIDDEN;
    if (!g_modeDirty && target == g_winMode) return 0;

    const int prev = g_winMode;
    // 离开面板前把真位置记下来：手柄/横幅把窗口挪走之后，回来还得落在拖到的地方。
    if (prev == WIN_PANEL && target != WIN_PANEL) {
        int px = 0, py = 0;
        glfwGetWindowPos(g_win, &px, &py);
        if (px > -100000 && py > -100000) {
            g_panelX = px;
            g_panelY = py;
            g_panelPosKnown = true;
        }
    }
    if (prev == WIN_EDGE && target != WIN_EDGE) EdgeLeave();

    const bool wasEdge = prev == WIN_EDGE;
    g_winMode = target;   // 先落档：WantedWindowW/H 按档给尺寸
    const int wantW = WantedWindowW();
    int wantH = WantedWindowH();
    if (target == WIN_BANNER && wantH < 1) wantH = 1;
    int wx = 0, wy = 0;
    switch (target) {
        case WIN_EDGE:
            wx = EdgeWinX();
            wy = EdgeWinY();
            // 手柄窗口整条工作区高，默认穿透：只有指针落在零件上时才由主循环放开。
            ApPass(g_win, true);
            glfwSetWindowAttrib(g_win, GLFW_FOCUS_ON_SHOW, GLFW_FALSE);
            g_edgePass = true;
            // 灯舱钉在工作区竖直居中，不再跟指针：只有窗口高度变了才重算。
            g_edgeHy = EdgeHome();
            g_edgeState = g_edgeForce >= 0 ? g_edgeForce : EDGE_IDLE;
            g_edgeStateAt = glfwGetTime() - 1.0;   // 钉死态直接给满不透明度，不等入场动画
            g_edgeAnimUntil = glfwGetTime();
            glfwSetWindowSize(g_win, wantW, wantH);
            glfwSetWindowPos(g_win, wx, wy);
            glfwShowWindow(g_win);
            break;
        case WIN_PANEL:
            wx = g_panelPosKnown ? g_panelX : (g_waKnown ? g_waX + g_waW - kPanelW - 14 : 40);
            wy = g_panelPosKnown ? g_panelY : (g_waKnown ? g_waY + 34 : 40);
            ApPass(g_win, false);
            glfwSetWindowAttrib(g_win, GLFW_FOCUS_ON_SHOW, g_shot_to ? GLFW_FALSE : GLFW_TRUE);
            g_edgePass = false;
            glfwSetWindowSize(g_win, wantW, wantH);
            glfwSetWindowPos(g_win, wx, wy);
            glfwShowWindow(g_win);
            if (!g_shot_to && (g_focusNext || prev != WIN_PANEL)) glfwFocusWindow(g_win);
            break;
        case WIN_BANNER:
            wx = g_panelPosKnown ? g_panelX : (g_waKnown ? g_waX + g_waW - kPanelW - 14 : 40);
            wy = g_panelPosKnown ? g_panelY : (g_waKnown ? g_waY + 34 : 40);
            ApPass(g_win, false);
            glfwSetWindowAttrib(g_win, GLFW_FOCUS_ON_SHOW, GLFW_FALSE);
            g_edgePass = false;
            glfwSetWindowSize(g_win, wantW, wantH);
            glfwSetWindowPos(g_win, wx, wy);
            glfwShowWindow(g_win);   // 不抢焦点：他可能正在别的 App 里打字
            break;
        default:
            ApPass(g_win, false);
            glfwHideWindow(g_win);
            break;
    }
    g_focusNext = false;
    g_modeDirty = false;
    g_relayout = true;
    printf("[窗口形态] %s → %s（%dx%d @ %d,%d）%s\n", WinModeName(prev), WinModeName(target),
           wantW, wantH, wx, wy, wasEdge ? "｜手柄态已归位" : "");
    fflush(stdout);
    // 灯舱这一档把系统阴影关掉：舱和预览卡各自已经把落影画进帧缓冲，而系统的阴影是照
    // 窗口 alpha 蒙版的外沿生成的——落影在 3.5σ 处仍 α>0，于是外沿被再描一道硬边。
    sb_float_window(target != WIN_EDGE);
    return 1;
}

static double g_focus_hide_at = -10;    // 上一次「失焦自动收」的时刻：托盘那一击要认它

/// 切到别的 App 就收面板。它是浮层不是常驻窗口：留在最上层只会盖住别人（2026-10-31
/// 用户实测「点其他软件时它依然展示在最上层，只有点菜单图标才收回」）。
/// macOS 走应用退前台通知（点自己菜单栏那颗不算退前台，不会误伤开关那一击）；
/// X11 没有这条通知，主循环挂 GLFW 焦点回调顶，代价是点托盘会先失焦一次，靠
/// g_focus_hide_at 把那紧随其后的一击按「收」处理。横幅不在这条里：它拍板过不点不收。
static void HideOnFocusLoss() {
    if (g_shot_to || g_bannerActive || !g_panelVisible) return;
    // 读 Gemini 用量页要 AXPress 它的「设置…」：那 1–2 秒里 Gemini 会被激活成前台，
    // App 跟着退前台。这是自家流程，不是用户切走了——不乱收面板（平台层读完把前台还回来）。
    if (ap::google_desktop_auto_refresh_active()) return;
    HidePanel();
    g_focus_hide_at = glfwGetTime();
    printf("[面板] 切到别的 App，自动收起\n");
    fflush(stdout);
}

static void TogglePanel(void*) {
    if (!g_win) return;
    // 出图轮不许收面板：收了主循环就跳过 HandleInput，AGENTPING_CLICK 序列冻在半路，
    // 窗口永远等不到那张 PPM。真点菜单栏那颗只打一行账，面板留在屏上直到拍完自收。
    if (g_shot_to) {
        printf("[面板] 出图轮忽略状态项切换\n");
        fflush(stdout);
        return;
    }
    // X11：点托盘先让窗口失焦 → 自动收已经发生过；这一击的意图是「收」，不是再展开。
    if (!g_panelVisible && glfwGetTime() - g_focus_hide_at < 0.4) {
        printf("[面板] 状态项这一击紧跟失焦自动收，按「收」处理\n");
        fflush(stdout);
        return;
    }
    g_panelVisible = !g_panelVisible;
    // 打这一行是为了让总线点击可被外部核对：宿主调 Activate 只能证明「回包没报错」，
    // 证明不了面板真的动了。取证轮比对 app.log 里这行的出现次数与点击次数。
    printf("[面板] %s\n", g_panelVisible ? "展开" : "收起");
    fflush(stdout);
    // 真 show/hide 只走 ApplyWindowMode 一处：同一块窗口还要换到手柄/横幅那两副形态。
    // 这里只落意图；展开时记一笔「要焦点」，由下一帧的形态切换去激活（手柄点开也走这个口）。
    g_modeDirty = true;
    if (g_panelVisible) { g_focusNext = true; g_relayout = true; }
#ifndef __APPLE__
    if (g_panelVisible) { glfwShowWindow(g_win); glfwFocusWindow(g_win); g_relayout = true; }
    else glfwHideWindow(g_win);
#endif
}

/// 离屏探针专用的样例快照（AGENTPING_FIXTURE=1）。
/// 只为一件事：本机今天恰好没有待回答/待授权时，详情两屏仍能对版式。
/// 窗口路径不读它；探针标题会写明「样例数据」，产物不会被当成实拍。
static void LoadProbeFixture() {
    PanelData pd;
    struct tm tm0;
    time_t seed = std::time(nullptr);
    localtime_r(&seed, &tm0);
    tm0.tm_hour = 0; tm0.tm_min = 0; tm0.tm_sec = 0;
    const double midnight = (double)mktime(&tm0);
    // 稿子的快照时刻是 23:35；钉住它，「多久以前」与历史刻度才能逐屏对得上。
    const double now = midnight + 23 * 3600.0 + 35 * 60.0;
    auto at = [&](int hh, int mm) { return now - (midnight + hh * 3600.0 + mm * 60.0); };

    auto row = [&](ap::State st, const char* proj, const char* agent, const char* aid,
                   const char* sess, double age, int turns) {
        UIRow r;
        r.state = st;
        r.project = proj;
        r.agent = agent;
        r.agent_id = aid;
        // 样例数据：这一条按「桌面 App 的会话库里有它」摆，好让形态签那一格仍能对版式。
        r.client = ClientTagOf(aid, true);
        r.native_id = sess;
        r.key = std::string(aid) + ":" + sess;
        r.initial = InitialOf(agent);
        r.hue = HueFor(agent);
        r.age = age;
        r.turns = turns;
        r.inferred = false;
        // 样例数据里的「等你」行都是按 hook 契约摆的（带 trigger/question），来源那一格
        // 就念 hook；真数据的通道归属由采集层给，见 SourceKeyOf。
        r.await_src = st == ap::ST_AWAIT ? ap::QS_HOOK : ap::QS_LOG;
        pd.rows.push_back(std::move(r));
        return &pd.rows.back();
    };

    UIRow* live = row(ap::ST_WORKING, "image-tools", "Qoder CLI", "qoder", "a1b2c3d4", 12.0, 77);
    live->title = "【样例】多 Agent 监控工具调研";   // R31RowName 标题优先
    live->span_sec = 4 * 3600.0 + 12 * 60.0;      // .live「连续 4h 12m」
    live->last_cmd = "rg -n \"safe-delete\" src/"; // .live 的 `$ cmd`
    live->loop_count = 6;                          // N1：样例循环证据（chip 演示用）
    live->loop_from = now - 32 * 60.0;             // 重复了约 32 分钟
    // N2/N3 样例：详情屏「循环证据」「操作记录」卡与接力简报的数据源。
    live->loop_events = {
        {at(22, 41), "pytest -x tests/auth_test.py"}, {at(22, 47), "pytest -x tests/auth_test.py"},
        {at(22, 53), "pytest -x tests/auth_test.py"}, {at(22, 59), "pytest -x tests/auth_test.py"},
        {at(23, 05), "pytest -x tests/auth_test.py"}, {at(23, 35), "pytest -x tests/auth_test.py"}};
    live->op_files = {"src/auth/token.ts", "src/auth/refresh.ts", "tests/auth_test.ts"};
    live->op_cmds = {"npm run build", "pytest -x tests/auth_test.py"};
    live->first_prompt = "把 CSV 导入的记账流程补上测试";
    live->children = {                             // 任务下挂着的子代理对话（展开用样例）
        {"c-a1", "你是调研员。收集三款同类产品的定价页与收费方式。", true, now - 300},
        {"c-a2", "你是 UI 调研员。只读它们的设置屏，列出可借鉴的三处。", false, now - 4320},
        {"c-a3", "你是数据整理员。把上面的结论合成一张对比表。", false, now - 7800},
    };
    (void)live;

    UIRow* q1 = row(ap::ST_AWAIT, "budget-app", "Qoder CLI", "qoder", "a1", at(22, 46), 0);
    q1->children = {
        {"c-b1", "你是产品调研员。读这三款产品的公开文档，找出各自的限制。", false, now - 900},
        {"c-b2", "你是技术调研员。对比三种本地存储方案的迁移成本。", false, now - 1500},
    };
    q1->question = "这批改动要一起提交吗？还是先拆成两笔？";
    q1->options = {"一起提交", "拆成两笔", "先不提交"};
    q1->option_desc = {"一次进主干", "按功能与测试分开", "留在工作区等明天"};

    UIRow* q2 = row(ap::ST_AWAIT, "image-tools", "Qoder CLI", "qoder", "b2", at(8, 35), 0);
    q2->question = "这个模块的旧版本还挂在别处，怎么处理？";
    q2->options = {"先搬再删", "只留新的", "两个都停"};
    q2->option_desc = {"补齐后再移除", "旧的继续挂着", "等下周再说"};

    UIRow* p1 = row(ap::ST_AWAIT, "image-tools", "Qoder CLI", "qoder", "c3", at(22, 28), 0);
    p1->tool = "Bash";
    p1->question = "rm '/tmp_cache.txt'";
    p1->trigger = "Dangerous rm operation detected";
    UIRow* p2 = row(ap::ST_AWAIT, "budget-app", "Qoder CLI", "qoder", "d4", at(14, 35), 0);
    p2->tool = "Bash";
    p2->question = "cd /Users/you/projects/mobile-app";
    p2->trigger = "Allow Bash to run";
    UIRow* p3 = row(ap::ST_AWAIT, "photo-sorter", "Claude Code", "claude", "e5", at(10, 35), 0);
    p3->tool = "Write";
    p3->question = "write ~/…/app-icon.svg";
    p3->trigger = "Writing to paths outside the workspace";
    (void)p1; (void)p2; (void)p3;
    // AGENTPING_FIXTURE_SUSPECT=1：补一条「反推出来的待授权」（inferred）。11-02 起这一档
    // 走的是另一套展示——画在列表里、胶囊写「疑似等你授权」、不挂呼吸环，但不进任何计数。
    // 本机此刻不一定有真会话落在这一档，所以要留一个能把它摆出来的口；默认不开，
    // 前面每一轮已拍板的样例条数与舱上数字都不受影响。
    if (getenv("AGENTPING_FIXTURE_SUSPECT")) {
        UIRow* s1 = row(ap::ST_AWAIT, "novel-reader", "ZCode", "zcode", "s1", at(9, 12), 0);
        s1->inferred = true;
        s1->tool = "Bash";
        s1->question = "npm run build && npm test";
        (void)s1;
    }
    // AGENTPING_EDGE_FIXTURE=1：只给右缘灯舱出图用。默认样例的待处理只有 qoder/claude
    // 两家，舱上永远摆不满一列三枚剪影——那条路径（gap 9 累加、各家墨形边长不同、舱随之
    // 变高）在真二进制上就没被看过一次。补两条最久等的 WorkBuddy/ZCode，把三枚凑齐；
    // 不开这个口，前面每一轮面板实拍都会跟着多两行。
    if (getenv("AGENTPING_EDGE_FIXTURE")) {
        UIRow* w1 = row(ap::ST_AWAIT, "trip-log", "WorkBuddy", "workbuddy", "w1", at(3, 0), 0);
        w1->question = "这版行程要不要按天气重排？";
        UIRow* z1 = row(ap::ST_AWAIT, "novel-reader", "ZCode", "zcode", "z1", at(5, 0), 0);
        z1->tool = "Edit";
        z1->question = "Allow Edit on src/books.ts";
        (void)w1; (void)z1;
    }
    // AGENTPING_EDGE_F_FIXTURE=1：F 窄柱的三格新形状——只在跑的 codex（薄荷剪影＋转弧）、
    // 跑完没看的 workbuddy/zcode（钢蓝徽标）。与 EDGE_FIXTURE 叠加＝「琥珀 7 ＋ 钢蓝 5 ＋
    // 在跑 2」的满配柱；单开＝「琥珀 5 ＋ 钢蓝 5 ＋ 在跑 2」。不开则前面每轮实拍不多一行。
    if (getenv("AGENTPING_EDGE_F_FIXTURE")) {
        UIRow* fr = row(ap::ST_WORKING, "sheet-music", "Codex", "codex", "f-run1", 38.0, 12);
        fr->title = "【样例】MIDI 转五线谱";
        UIRow* fd1 = row(ap::ST_RESTING, "invoicekit", "WorkBuddy", "workbuddy", "f-done1",
                         at(23, 33), 42);
        fd1->title = "【样例】发票批量导出";
        fd1->at = midnight + 23 * 3600.0 + 33 * 60.0;
        UIRow* fd2 = row(ap::ST_RESTING, "dailybox", "ZCode", "zcode", "f-done2",
                         at(22, 33), 18);
        fd2->title = "【样例】每日清单同步";
        fd2->at = midnight + 22 * 3600.0 + 33 * 60.0;
        // 与 kDone 同一本已读账：合成点击消「待查看」的那一轮重装载不许把它抹回未看。
        for (UIRow* d : {fd1, fd2}) {
            const long long kat = (long long)d->at;
            const auto kit = g_seen.find(d->key);
            d->unseen = kit == g_seen.end() || kit->second < kat;
        }
    }
    // AGENTPING_EDGE_F_GOOGLE=1：柱上再补 Gemini / Antigravity 两枚。这两家 2026-12-19
    // 之前没有剪影位图，一直掉回 11px 首字母（用户看到的就是「一个大 G」），开这个口是为
    // 了让那两枚在实拍里真的出现一次。不并进 F_FIXTURE：那个版面已经拍过定稿图。
    if (getenv("AGENTPING_EDGE_F_GOOGLE")) {
        UIRow* gg = row(ap::ST_WORKING, "trip-notes", "Gemini", "gemini", "g-run1", 26.0, 7);
        gg->title = "【样例】周末行程怎么排";
        UIRow* ga = row(ap::ST_RESTING, "site-refresh", "Antigravity", "antigravity", "g-done1",
                        at(20, 12), 24);
        ga->title = "【样例】官网文案改版";
        ga->at = midnight + 20 * 3600.0 + 12 * 60.0;
        for (UIRow* d : {gg, ga}) {
            const long long kat = (long long)d->at;
            const auto kit = g_seen.find(d->key);
            d->unseen = kit == g_seen.end() || kit->second < kat;
        }
    }

    const struct { const char* proj; const char* agent; const char* aid; const char* sess;
                   int hh, mm; int turns; } kDone[] = {
        {"budget-app", "Qoder CLI", "qoder", "h1", 22, 57, 331},
        {"kitchen-timer", "Claude Code", "claude", "h2", 21, 17, 16},
        {"image-tools", "Qoder CLI", "qoder", "h3", 19, 3, 28},
        {"poetry-site", "Claude Code", "claude", "h4", 16, 48, 18},
        {"photo-sorter", "Claude Code", "claude", "h5", 14, 22, 196},
        {"budget-app", "Qoder CLI", "qoder", "h6", 12, 5, 31},
        {"habit-box", "Claude Code", "claude", "h7", 10, 40, 130},
        {"image-tools", "Qoder CLI", "qoder", "h8", 8, 12, 17},
    };
    for (const auto& d : kDone) {
        UIRow* r2 = row(ap::ST_RESTING, d.proj, d.agent, d.aid, d.sess, at(d.hh, d.mm), d.turns);
        r2->at = midnight + (d.hh * 3600.0 + d.mm * 60.0);   // 完成时刻：未读点按它对水位线
        // 样例也要认已读账本：MarkSeen 落的是这些键＋那一轮的时刻，重装载却把它们抹回
        // 「未看」，「点哪条哪条消失」在样例轮就永远拍不出来（2026-10-31 取证发现）。
        // 不走 RowUnseen：它那道水位线在样例里由 d.hh>=19 表达，样例日没有「首次启动」。
        const long long kat = (long long)r2->at;
        const auto kit = g_seen.find(r2->key);
        r2->unseen = (d.hh >= 19) && (kit == g_seen.end() || kit->second < kat);
    }
    // AGENTPING_EDGE_F_RUNONLY=1：只留「在跑/排队」的行——柱上没有微计数、只有薄荷剪影
    // 的那一格（稿子 state=run）。不撑这个口，真二进制上「只在跑」的柱高就没被拍过。
    if (getenv("AGENTPING_EDGE_F_RUNONLY")) {
        pd.rows.erase(std::remove_if(pd.rows.begin(), pd.rows.end(),
                                     [](const UIRow& r) {
                                         const int g = GroupOf(r.state);
                                         return g != G_RUN && g != G_QUEUE;
                                     }),
                      pd.rows.end());
    }

    // 行级用量也各留缺口：Qoder 只有 Credits（JSONL 没有 token 明细 → has_tokens 假），
    // Claude 只有 tokens —— 与本机真实数据同形状，「缺哪格整格不画」才有得验。
    for (auto& r : pd.rows) {
        if (r.agent_id == "claude") {
            r.has_tokens = true;
            r.tokens = 18000 + (r.turns * 137) % 220000;
        } else if (r.agent_id == "qoder") {
            r.has_credits = true;
            r.credits = 12.5 + (double)(r.turns % 60) * 1.7;
        }
    }
    // 六路采集器全摆出来（导轨横向滚动、全部工具列表才摆得满），并按第 7 节的
    // 「缺数据」规矩故意留缺口：
    //   qoder     只有 Credits，没有 token 明细 → 拆解/按模型/peek tokens 整列不画
    //   zcode     只有一期余额、没有滚动窗口 → 余额格单列占满
    //   workbuddy 额度读数是一小时前拍的 → 整卡走「待更新」红字 + r_stale_note
    //   codex     有 token 但缓存两档为 0 → 拆解照画、0 值显示 0（稿子 js 的行为）
    //   opencode  只有缓存写入一档非零
    auto tool = [&](const char* id, const char* name, bool avail, bool quiet, int rows) {
        Tool tl;
        tl.id = id;
        tl.name = name;
        tl.initial = InitialOf(name);
        tl.available = avail;
        tl.quiet = quiet;
        tl.rows = rows;
        tl.hue = HueFor(name);
        tl.client = ClientTagOf(id, true);   // 同上面的样例口径：一律当成有正证那一档，好把格子摆满
        pd.tools.push_back(std::move(tl));
        return &pd.tools.back();
    };
    {
        Tool* t = tool("qoder", "Qoder CLI", true, false, 8);
        t->has_credits = true;
        t->credits = 4.21;                 // 今日消耗（Credits 口径）；469.72 是余额，在下面的余额卡里
        // 账户余额：与真机同形状 —— 有分母（100 Credits）但已被这期用尽，且读数停在四小时前
        // （App 关了就不再写盘）→ 走「已用尽 + 上次读数」那一格。
        t->quota.known = true;
        t->quota.balance.known = true;
        t->quota.balance.total = 100;
        t->quota.balance.remaining = 0;
        t->quota.balance.unit = "Credits";
        t->quota.balance.exceeded = true;
        t->quota.balance.seen_at = now - 4 * 3600.0 - 30 * 60.0;
    }
    {
        Tool* t = tool("claude", "Claude Code", true, false, 5);
        t->usage.input = 1234567;
        t->usage.output = 84551;
        t->usage.cache_read = 5678901;
        t->usage.cache_write = 210944;
        // M2 样例趋势（估算）：6 分钟里剩 78%→66%，约 −12%/h；折线数据同斜率。
        t->trend_known = true;
        t->trend_pct_per_hour = -12.0;
        for (int k = 0; k < 40; k++)
            t->trend_recent.push_back(78.0 - 12.0 * k / 40.0 * 1.0);
        t->models = {{"claude-opus-4-6", 4200000}, {"claude-sonnet-4-5", 2600000},
                     {"claude-haiku-4-5", 309933}};
        for (int i = 9; i <= 22; i++)
            t->hourly[(size_t)i] =
                (long)(120000.0 + 900000.0 * std::exp(-std::abs(i - 14) / 4.0));
        t->hourly[14] = 1200000;
        t->quota.known = true;
        t->quota.plan = "Max 20x";
        t->quota.five.known = true;
        t->quota.five.used = 0.34;
        t->quota.five.resets_at = now + 2 * 3600.0 + 16 * 60.0;
        t->quota.five.window_min = 300;
        t->quota.five.seen_at = now - 120.0;
        t->quota.week.known = true;
        t->quota.week.used = 0.12;
        t->quota.week.resets_at = now + 3 * 86400.0;
        t->quota.week.window_min = 10080;
        t->quota.week.seen_at = now - 120.0;
    }
    // M9/v5 样例日聚合在六路工具都建好之后统一摆（见 OpenCode 那段后面）：
    // 12 天 × 逐工具，含四档、额度快照、一天无记录、一天 Credits 为 0。
    {
        Tool* t = tool("codex", "Codex", true, false, 0);
        t->usage.input = 89012;
        t->usage.output = 43210;
        t->models = {{"gpt-5.2-codex", 132222}};
        t->hourly[11] = 40000;
        t->hourly[12] = 61000;
        t->hourly[13] = 31222;
    }
    {
        Tool* t = tool("zcode", "ZCode", true, false, 0);
        // ZCode 没有滚动窗口，采集层给的是这一期的账户余额（billing/balance 行）：
        // 有分母 500M tokens、带它自己的计划名和一个到期时刻。
        t->quota.known = true;
        t->quota.plan = "Pro";
        t->quota.balance.known = true;
        t->quota.balance.total = 500000000;
        t->quota.balance.remaining = 392476403;
        t->quota.balance.unit = "tokens";
        t->quota.balance.label = "GLM-5.3-Flash";
        t->quota.balance.period_end = now + 2 * 86400.0 - 6 * 3600.0;
        t->quota.balance.seen_at = now - 45.0;
    }
    {
        Tool* t = tool("workbuddy", "WorkBuddy", true, false, 0);
        t->quota.known = true;
        t->quota.plan = "Team";
        t->quota.five.known = true;
        t->quota.five.used = 0.71;
        t->quota.five.resets_at = now + 47 * 60.0;
        t->quota.five.window_min = 300;
        t->quota.five.seen_at = now - 3600.0;    // 一小时前的读数 → 整卡「待更新」
        t->quota.week.known = true;
        t->quota.week.used = 0.44;
        t->quota.week.resets_at = now + 2 * 86400.0;
        t->quota.week.window_min = 10080;
        t->quota.week.seen_at = now - 3600.0;
    }
    {
        Tool* t = tool("opencode", "OpenCode", true, false, 0);
        t->usage.cache_write = 51200;
        t->models = {{"qwen3-coder-plus", 51200}};
        t->hourly[20] = 51200;
    }
    // v5 样例日聚合：12 天 × 逐工具（今天 11-12）。11-08 整天没有行 → 月图空心槽；
    // 11-04 Qoder 的 Credits 行是 0 → 月图 2px 实线零槽。四档逐日拆开且和 tokens 恒等，
    // 老行没有四列的情况由 UI 自己说「只有合计」，这里不混。
    {
        auto toolp = [&](const char* id) -> Tool* {
            for (auto& t : pd.tools) if (t.id == id) return &t;
            return nullptr;
        };
        const long todayKey = day_key_ui((std::time_t)midnight);
        const long ydayKey = R31AddDays(todayKey, -1);
        // 列：claude, codex, zcode, workbuddy, opencode
        const long kTk[12][5] = {
            {2100000, 1200000, 40200000, 2600000, 1800000},
            {3200000,  890000, 36000000, 1500000, 1400000},
            {1800000,  450000, 28000000, 2800000,  900000},
            {2400000,  980000, 52000000, 3200000, 1200000},
            {5200000,  610000, 44000000, 4100000, 2100000},
            {6100000, 1100000, 39000000, 2800000, 2500000},
            {4200000,  760000, 16000000, 3600000, 1700000},
            {0, 0, 0, 0, 0},                                   // 11-08 无记录
            {2600000,  880000, 41000000, 1800000, 1600000},
            {6600000, 1200000, 47900000, 2400000, 2200000},
            {4200000,  980000, 35400000, 2900000, 1900000},
            {7208963,  132222,        0,       0,   51200},
        };
        const double kQoderCr[12] = {30.5, 21.0, 36.2, 0.0, 44.8, 39.1,
                                     16.6, 0.0, 41.3, 47.9, 35.4, 4.21};
        const int kClaudeWk[12] = {96, 95, 94, 92, 91, 90, 89, -1, 86, 85, 84, 88};
        const int kClaude5[12] = {80, 78, 76, 74, 70, 66, 60, -1, 58, 54, 50, 66};
        const int kWorkWk[12] = {74, 72, 70, 68, 66, 64, 62, -1, 60, 58, 57, 56};
        const int kWork5[12] = {26, 28, 30, 32, 35, 37, 40, -1, 42, 44, 46, 29};
        auto split = [](long total, int pin, int pout, int prd) {
            ap::UsageParts p;
            p.input = (long)std::llround((double)total * pin / 100.0);
            p.output = (long)std::llround((double)total * pout / 100.0);
            p.cache_read = (long)std::llround((double)total * prd / 100.0);
            p.cache_write = std::max(0L, total - p.input - p.output - p.cache_read);
            return p;
        };
        for (int i = 0; i < 12; i++) {
            if (i == 7) continue;
            const long day = R31AddDays(todayKey, i - 11);
            std::map<std::string, ap::Snapshot::DayUse> m;
            auto put = [&](const char* id, long tk, double cr, ap::UsageParts parts,
                           int five, int week) {
                ap::Snapshot::DayUse du;
                du.day = day;
                du.tokens = tk;
                du.credits = cr;
                du.parts = parts;
                du.five_pct = five;
                du.week_pct = week;
                m[id] = du;
            };
            put("claude", kTk[i][0], 0.0, split(kTk[i][0], 18, 12, 65), kClaude5[i], kClaudeWk[i]);
            put("codex", kTk[i][1], 0.0, split(kTk[i][1], 60, 40, 0), -1, -1);
            put("zcode", kTk[i][2], 0.0, split(kTk[i][2], 20, 5, 70), -1, -1);
            put("workbuddy", kTk[i][3], 0.0, split(kTk[i][3], 50, 20, 25), kWork5[i], kWorkWk[i]);
            put("opencode", kTk[i][4], 0.0, split(kTk[i][4], 20, 10, 65), -1, -1);
            put("qoder", 0, kQoderCr[i], ap::UsageParts{}, -1, -1);
            if (i == 11) {
                // 今天以现场账为准：展开口径必须和 tokens 账一模一样。
                for (const char* id : {"claude", "codex", "opencode"}) {
                    if (Tool* t = toolp(id)) {
                        m[id].tokens = t->usage.total();
                        m[id].parts = t->usage;
                    }
                }
                if (Tool* q = toolp("qoder")) m["qoder"].credits = q->credits;
            }
            pd.agent_daily[day] = m;
            ap::Snapshot::DayUse g;
            g.day = day;
            for (const auto& [id, du] : m) {
                g.tokens += du.tokens;
                g.credits += du.credits;
                g.parts.input += du.parts.input;
                g.parts.output += du.parts.output;
                g.parts.cache_read += du.parts.cache_read;
                g.parts.cache_write += du.parts.cache_write;
            }
            pd.daily.push_back(g);
        }
        auto norm = [](std::array<long, 24>& a, long total) {
            long s = 0;
            for (long v : a) s += v;
            if (s <= 0 || total <= 0) return;
            long acc = 0;
            for (int h = 0; h < 24; h++) {
                a[(size_t)h] = (long)std::llround((double)a[(size_t)h] / (double)s * (double)total);
                acc += a[(size_t)h];
            }
            if (acc != total)
                for (int h = 23; h >= 0; h--)
                    if (a[(size_t)h] > 0) { a[(size_t)h] += total - acc; break; }
        };
        auto fill = [&](Tool* t, bool yday, long total, int from, int to, int peak) {
            if (!t || total <= 0) return;
            auto& a = yday ? t->yday_hourly : t->hourly;
            for (int h = from; h <= to; h++)
                a[(size_t)h] = (long)(1000.0 + 1000.0 * std::exp(-std::abs(h - peak) / 3.0));
            norm(a, total);
        };
        auto filld = [&](Tool* t, bool yday, double total, int from, int to, int peak) {
            if (!t || total <= 0.0) return;
            auto& a = yday ? t->yday_credits_hourly : t->credits_hourly;
            double s = 0.0;
            for (int h = from; h <= to; h++) {
                a[(size_t)h] = 1000.0 + 1000.0 * std::exp(-std::abs(h - peak) / 3.0);
                s += a[(size_t)h];
            }
            if (s > 0.0)
                for (int h = 0; h < 24; h++) a[(size_t)h] = a[(size_t)h] / s * total;
        };
        Tool* claude = toolp("claude");
        Tool* codex = toolp("codex");
        Tool* zcode = toolp("zcode");
        Tool* work = toolp("workbuddy");
        Tool* open = toolp("opencode");
        Tool* qoder = toolp("qoder");
        if (claude) {
            fill(claude, false, claude->usage.total(), 9, 22, 14);
            fill(claude, true, kTk[10][0], 9, 22, 14);
        }
        if (codex) {
            fill(codex, false, codex->usage.total(), 11, 13, 12);
            fill(codex, true, kTk[10][1], 10, 14, 12);
        }
        if (zcode) fill(zcode, true, kTk[10][2], 8, 23, 14);
        if (work) fill(work, true, kTk[10][3], 9, 22, 15);
        if (open) {
            fill(open, false, open->usage.total(), 18, 22, 20);
            fill(open, true, kTk[10][4], 10, 23, 15);
        }
        if (qoder) {
            filld(qoder, false, qoder->credits, 9, 21, 13);
            filld(qoder, true, kQoderCr[10], 9, 21, 13);
        }
        std::tm mt{};
        const std::time_t tt = (std::time_t)midnight;
        localtime_r(&tt, &mt);
        const long monday = R31AddDays(todayKey, -(mt.tm_wday == 0 ? 6 : mt.tm_wday - 1));
        const long monthFirst = todayKey / 100 * 100 + 1;
        long week = 0, month = 0, yday = 0;
        double ydayCr = 0.0;
        for (const auto& du : pd.daily) {
            if (du.day >= monday) week += du.tokens;
            if (du.day >= monthFirst) month += du.tokens;
            if (du.day == ydayKey) { yday += du.tokens; ydayCr += du.credits; }
        }
        pd.week_tokens = week;
        pd.month_tokens = month;
        pd.yday_tokens = yday;
        pd.yday_credits = ydayCr;
        auto it = pd.agent_daily.find(todayKey);
        if (it != pd.agent_daily.end()) pd.agent_today = it->second;
    }
    for (auto& t : pd.tools) {
        for (auto& m : t.models) {
            m.parts.input = m.tokens;
            m.has_parts = true;
            m.sessions = 1;
        }
        for (const auto& [day, tools] : pd.agent_daily) {
            const auto it = tools.find(t.id);
            if (it == tools.end() || (it->second.tokens <= 0 && it->second.credits <= 0)) continue;
            ap::ModelUse m;
            m.name = t.id + "-fixture-model";
            m.tokens = it->second.tokens;
            m.credits = it->second.credits;
            m.parts = it->second.parts;
            m.has_parts = m.tokens > 0;
            m.sessions = 2;
            pd.model_daily[day][t.id][m.name] = m;
        }
    }
    if (const char* shape = getenv("AGENTPING_USAGE_CASE")) {
        const std::string kind = shape;
        if (kind == "empty") {
            pd.tools.clear();
            pd.agent_daily.clear();
            pd.model_daily.clear();
            pd.daily.clear();
            pd.today_tokens = 0;
            pd.has_today_tokens = false;
        } else if (kind == "noquota") {
            for (auto& t : pd.tools) t.quota = {};
        } else if (kind == "unknown-total") {
            for (auto& t : pd.tools)
                if (t.id == "zcode") t.quota.balance.total = 0;
        } else if (kind == "mixed") {
            for (auto& t : pd.tools) if (t.id == "claude") {
                t.has_credits = true;
                t.credits = 7.25;
                t.quota.balance.known = true;
                t.quota.balance.remaining = 42.5;
                t.quota.balance.unit = "Credits";
                t.models[0].name = "a-very-long-model-name-with-a-version-and-provider-suffix-2026";
                t.models[0].credits = 7.25;
                t.models[1].has_parts = false;
            }
        } else if (kind == "gemini") {
            // Gemini 桌面 App 的读数形状：「设置→用量限额」那一页的界面文本经 Accessibility
            // 读出，给 5 小时窗、周窗、「AI 点数」余额，外加日志里「几个模式被限」一格。
            Tool* t = tool("gemini", "Gemini", true, false, 0);
            t->quota.known = true;
            t->quota.five.known = true;
            t->quota.five.used = 0.0;
            t->quota.five.resets_at = now + 3 * 3600.0 + 27 * 60.0;
            t->quota.five.window_min = 300;
            t->quota.five.seen_at = now - 40.0;
            t->quota.week.known = true;
            t->quota.week.used = 0.04;
            t->quota.week.resets_at = now + 6 * 86400.0 + 3 * 3600.0;
            t->quota.week.window_min = 10080;
            t->quota.week.seen_at = now - 40.0;
            t->quota.balance.known = true;
            t->quota.balance.remaining = 0;
            t->quota.balance.total = 0;             // 后台不给总点数：只有剩余数，没有分母
            t->quota.balance.unit = "点数";
            t->quota.balance.label = "AI 点数";
            t->quota.balance.seen_at = now - 40.0;
            t->quota.blocked_models = 0;
            t->quota.availability_seen_at = now - 40.0;
            row(ap::ST_WORKING, "gemini-chat", "Gemini", "gemini", "gm1", 18.0, 4);
        }
    }
    // Codex 也要一条完成记录：完成记录屏 / 详情屏才有第二个工具可点。
    row(ap::ST_RESTING, "kitchen-timer", "Codex", "codex", "h9", at(11, 8), 9);

    // 权益屏（view 9）的样例读数。原先这一屏在探针里走的是「本机盘上没有读数」的空态，
    // 文档图没东西可拍。三家的形态按采集层真实能产出的形状各写一种：有面值+连续签到+
    // 失效时刻 / 只有面值和一个出现时刻 / 状态未知。最后这家不能写成「本期已领」——
    // ZCode 把权益留在服务端，本机日志零信号，from_zcode 恒为 known=false（见 claims.cpp）。
    // ZCode 的说明行用采集层同一个键：图上每个语言栏看到的是那一栏自己的语言。
    {
        auto ep = [&](int hh, int mm) { return now - at(hh, mm); };   // at() 给的是「多久以前」
        ap::Claim w;
        w.vendor = "workbuddy"; w.name = "WorkBuddy";
        w.known = w.ready = true;
        w.credit = 100; w.credit_known = true;
        w.streak = 6; w.streak_known = true;
        w.appears_at = ep(19, 0);
        w.expires_at = now + 5 * 3600.0 + 20 * 60.0;
        w.last_ready_at = now - 2 * 3600.0;
        w.seen_at = now - 45.0;
        w.log_mtime = now - 8 * 60.0;
        w.source = "~/.workbuddy/logs/main.log";
        pd.claims.push_back(w);

        ap::Claim q;
        q.vendor = "qoder"; q.name = "Qoder";
        q.known = q.ready = true;
        q.credit = 20; q.credit_known = true;
        q.notif = 3; q.notif_known = true;
        q.appears_at = ep(17, 30);
        q.last_ready_at = now - 10 * 60.0;
        q.seen_at = now - 30.0;
        q.log_mtime = now - 3 * 60.0;
        q.source = "~/Library/Application Support/com.qoder.app.stable/logs/<newest>/main.log";
        pd.claims.push_back(q);

        // ZCode：2026-10-30 起采集层能从它 app 日志的 billing/balance 响应读出本期额度，
        // 所以这张稿要按「有面值、有真作废时刻」的形状拍——面值单位是 tokens，不是 Credits。
        ap::Claim z;
        z.vendor = "zcode"; z.name = "ZCode";
        z.known = true; z.done = true;
        z.credit = 300000000; z.credit_known = true; z.credit_unit = "tokens";
        z.appears_at = now - 5 * 3600.0;
        z.expires_at = now + 14 * 3600.0;
        z.seen_at = now - 60.0;
        z.log_mtime = now - 20 * 60.0;
        z.source = "~/.zcode/v2/logs/2026-10-30.log";
        z.note_key = "cl_note_zc_done";
        pd.claims.push_back(z);
        g_cfg.last_claim_at = now - 2 * 3600.0;   // 屏上那行「上次提醒 2h 前」
    }

    pd.now = now;
    pd.window_start = midnight;
    pd.has_today_tokens = true;
    pd.today_tokens = 0;
    for (const auto& t : pd.tools) pd.today_tokens += t.usage.total();
    pd.hero = 0;
    pd.needs = 5;
    pd.await_n = 2;
    pd.run = getenv("AGENTPING_EDGE_F_FIXTURE") ? 2 : 1;   // F 夹具多一条 codex 在跑
    pd.live = 6;
    pd.credits = 4.21;      // Qoder 今日消耗；469.72 是余额，在余额卡里，不混进今日账
    // 空态探针：只留完成记录，队列真空才有得验（AGENTPING_EMPTY=1，仅探针路径）。
    if (getenv("AGENTPING_EMPTY")) {
        pd.rows.erase(std::remove_if(pd.rows.begin(), pd.rows.end(),
                                     [](const UIRow& r) { return GroupOf(r.state) != G_DONE; }),
                      pd.rows.end());
        // 完成未看的也进「待处理」，所以这一档要一起清掉：否则探针拍的不是空队列。
        for (auto& r : pd.rows) r.unseen = false;
        pd.needs = 0;
        pd.await_n = 0;
        pd.run = 0;
        pd.live = 0;
    }
    g_pd = std::move(pd);
    g_pd_seq = g_seq.load();
}

int main(int argc, char** argv) {
    bool windowed = false, dump = false, hook_status = false, repair_launch = false;
    std::string hook_install, hook_uninstall;
    std::vector<std::string> pos;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--window")) windowed = true;
        else if (!strcmp(argv[i], "--dump")) dump = true;
        else if (!strcmp(argv[i], "--hook-status")) hook_status = true;
        else if (!strcmp(argv[i], "--repair-autostart")) repair_launch = true;
        else if (!strcmp(argv[i], "--install-hook") && i + 1 < argc) hook_install = argv[++i];
        else if (!strcmp(argv[i], "--uninstall-hook") && i + 1 < argc) hook_uninstall = argv[++i];
        else pos.push_back(argv[i]);
    }
    // 无参数＝从访达双击：出窗口。带参数＝离屏探针，按老用法渲一帧存 PPM。
    if (pos.empty() && !dump && !hook_status && !repair_launch &&
        hook_install.empty() && hook_uninstall.empty())
        windowed = true;

    // 开机项对齐：登录时跑的是文件里记的那条路径，不是「现在这份」。换过安装方式
    // （开发构建 → brew 装到 /Applications）之后它仍指向旧副本，下次登录就把没公证的
    // 那份拉回来。CLI 与双击两条路共用同一个函数，CLI 是给沙盒 HOME 里验证用的。
    if (repair_launch) {
        char why[1024] = {0};
        const int rc = ap_autostart_repair(why, (int)sizeof why);
        if (rc < 0) {
            fprintf(stderr, "对齐开机项失败：%s\n", why);
            return 1;
        }
        if (rc == 1) printf("开机项已对齐：%s\n", why);
        else if (*why) printf("开机项不动：%s\n", why);
        else printf("没装开机项（开关文件不存在），什么都不写\n");
        return 0;
    }

    // 接线走命令行：与面板里那颗按钮调的是同一个 ap::install_hook（同一份字节、同一套备份）。
    // 退出码沿用全仓口径：0 成功 / 1 失败（原因打到 stderr）/ 2 用法错。
    if (hook_status || !hook_install.empty() || !hook_uninstall.empty()) {
        if (!hook_install.empty() && !hook_uninstall.empty()) {
            fprintf(stderr, "--install-hook 与 --uninstall-hook 不能同时给\n");
            return 2;
        }
        if (hook_status) {
            for (const auto& h : ap::probe_hooks()) {
                printf("%-10s %-14s supported=%d installed=%d stale=%d occupied=%d  %s%s%s\n",
                       h.id.c_str(), h.name.c_str(), h.supported ? 1 : 0, h.installed ? 1 : 0,
                       h.stale ? 1 : 0, h.occupied ? 1 : 0,
                       h.config.empty() ? "-" : h.config.c_str(),
                       h.note.empty() ? "" : "  # ", h.note.c_str());
            }
            return 0;
        }
        std::string backup, err;
        const bool ok = !hook_install.empty()
                            ? ap::install_hook(hook_install, &backup, &err)
                            : ap::uninstall_hook(hook_uninstall, &backup, &err);
        const std::string& who = hook_install.empty() ? hook_uninstall : hook_install;
        if (!ok) {
            fprintf(stderr, "%s %s 失败：%s\n", hook_install.empty() ? "撤销" : "接线", who.c_str(),
                    err.empty() ? "未知原因" : err.c_str());
            return 1;
        }
        printf("%s %s 完成", hook_install.empty() ? "撤销" : "接线", who.c_str());
        if (!backup.empty()) printf("；原配置备份在 %s", backup.c_str());
        printf("\n");
        return 0;
    }

    // 界面语言：先读系统，再让环境变量盖上去。
    // 顺序是有意的——AGENTPING_LANG 是取证口（同一次构建要能拍出六张不同语言的图），
    // 它盖在系统值上，但打印里会同时给出系统原本读到的是哪一语，不然「强制」会被
    // 读成「检测到了」。认不出的强制值不静默丢弃：明说没生效、继续用系统值。
    {
        char src[160] = {0};
        const int sys = ap_lang(src, (int)sizeof src);
        g_loc = sys;
        const char* want = getenv("AGENTPING_LANG");
        if (want && *want) {
            const int forced = ap_lang_from_tag(want);
            if (forced >= 0) {
                g_loc = forced;
                printf("[语言] 强制 AGENTPING_LANG=%s → %s｜系统读到 %s\n", want,
                       kLocTag[g_loc], src);
            } else {
                printf("[语言] AGENTPING_LANG=%s 不在六语里，忽略强制值｜系统读到 %s → %s\n",
                       want, src, kLocTag[g_loc]);
            }
        } else {
            printf("[语言] %s → %s\n", src, kLocTag[g_loc]);
        }
        fflush(stdout);
    }

    if (dump) {
        // 秒级 time() 量不出 0.5s 这一档，冷扫耗时必须能报准
        auto t0 = std::chrono::steady_clock::now();
        ap::Snapshot s = ap::scan_all((double)std::time(nullptr));
        printf("%s", ap::snapshot_dump(s).c_str());
        printf("[耗时] %.2fs（冷扫：进程内缓存为空）\n",
               std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
        return 0;
    }

    std::string bundled;
    const char* dir = pos.size() > 0 ? pos[0].c_str()
                    : (!(bundled = BundleFontDir()).empty() ? bundled.c_str() : ".");
    const char* out = pos.size() > 1 ? pos[1].c_str() : "pin-imgui.ppm";

    FT_Library ft; FT_Init_FreeType(&ft);
    fprintf(stderr, "[字体] 从「%s」取字形\n", dir);
    fflush(stderr);
    LoadCoverage(ft, dir);
    for (int f = 0; f < FACE_N; f++) printf("[覆盖] %-16s cmap 内 %zu 个码点，行高 %.3f em\n",
                                            kFace[f], g_cover[f].size(), g_line[f]);
    // 一张脸都没开到就没有字形可烘，后面每次量宽都会踩空指针（实测在这里段塞）。
    // 报清搜了哪个目录再退，别让他双击后只看到「没反应」。
    int loaded = 0;
    for (int f = 0; f < FACE_N; f++) if (!g_cover[f].empty()) loaded++;
    if (!loaded) {
        fprintf(stderr, "[字体] 「%s」里 8 张脸全打不开：命令行请把字体目录作为第一个参数传入\n", dir);
        FT_Done_FreeType(ft);
        return 2;
    }

    // 设置盘的八个开关在窗口建起来之前就要落进 g_cfg：常驻置顶是建窗 hint，
    // 先开窗再改会让他在启动瞬间看见一次「本该置顶却没置顶」的闪。
    g_cfg = ap::load_alert_cfg();
    // 「看过」账本启动一次读进内存：MarkSeen 只追加，不在每帧里读盘。
    // 一行「键<TAB>那一轮的完成时刻」。老格式只有键（10-31 那批）：按账本文件的 mtime
    // 当时刻——那次点击不会晚于最后一行追加，于是「升级前看过、之后又跑完一轮」的会话
    // 能重新出数，而当天更早完成的存量不会整批倒灌回待处理。同一键多行：留最晚那次。
    long long seen_legacy = 0;
    {
        struct stat sb{};
        if (stat(ap::seen_path().c_str(), &sb) == 0) seen_legacy = (long long)sb.st_mtime;
    }
    for (const auto& line : ap::load_seen()) {
        const size_t tab = line.find('\t');
        const std::string k = tab == std::string::npos ? line : line.substr(0, tab);
        const long long at = tab == std::string::npos
                                 ? seen_legacy
                                 : strtoll(line.c_str() + tab + 1, nullptr, 10);
        const auto it = g_seen.find(k);
        if (it == g_seen.end()) { g_seen.emplace(k, at); g_seen_order.push_back(k); }
        else if (at > it->second) it->second = at;
    }
    // 设置屏改过语言就得活过重启：HIT_LANG 把 lang=0..5 写进 settings.txt，但这一版
    // 原来只有「写」没有「读」——他选德语、重启，界面又回中文（2026-10-30 实拍发现）。
    // 优先级是 探测 < settings.txt < AGENTPING_LANG：环境变量是取证口，必须能盖过他
    // 存下来的偏好，否则同一份 settings.txt 只能拍出一种语言的图。
    if (g_cfg.lang >= 0 && !getenv("AGENTPING_LANG")) {
        g_loc = g_cfg.lang;
        printf("[语言] 用 settings.txt 存的 lang=%d → %s\n", g_cfg.lang, kLocTag[g_loc]);
        fflush(stdout);
    }
    if (const char* v = getenv("AGENTPING_VIEW")) {
        g_view = atoi(v);
        // 探针要拍「停在该屏」的样子：底部标签条的高亮跟 g_tab 走，不同步就每屏都亮总览。
        // R31 的根屏标签是 会话(0)/用量(6)/权益(9)，历史(5) 与设置(1) 也各认各的。
        g_tab = (g_view == 1) ? 1 : (g_view == 5) ? 5 : (g_view == 6 || g_view == 9) ? g_view : 0;
    }
    // 取证：把来源导轨钉在某一家的屏上（"all" 仍是不给这个变量的默认）。
    if (const char* src = getenv("AGENTPING_SRC"); src && *src) g_r31_src = src;
    // 取证（v5 用量屏）：钉时段/量纲/展开行，省得合成点击在多语并排轮里被语言差异卡住。
    // 正常窗口路径不读这三颗；它们只改初始状态，点一下仍是同一套 DoAction。
    if (const char* s = getenv("AGENTPING_USEG"); s && *s)
        g_r31_useg = std::max(0, std::min(5, atoi(s)));
    if (const char* u = getenv("AGENTPING_USEG_UNIT"); u && *u)
        g_r31_useg_unit = atoi(u) == 1 ? 1 : 0;
    if (const char* o = getenv("AGENTPING_USEG_OPEN"); o && *o) {
        std::string all = o;
        size_t p = 0;
        while (p <= all.size()) {
            const size_t q = all.find(',', p);
            const std::string key = all.substr(p, q == std::string::npos ? std::string::npos : q - p);
            if (!key.empty()) g_r31_useg_open.insert(key);
            if (q == std::string::npos) break;
            p = q + 1;
        }
    }
    // 真启动（访达双击 / open / launchd 拉起，一个参数都没有）才对齐开机项。
    // 取证的跑法不许碰 ~/Library —— 那会儿在跑的可能是开发构建，
    // 写进去等于把刚修好的问题再种回去。只带环境变量、不带参数的跑法以前会漏进来
    // （实测 `AGENTPING_SHOT=… 二进制` 的 argc 仍是 1），所以这里连环境变量一起判。
    bool forensic_run = false;
    {
        extern char** environ;
        for (char** e = environ; *e; ++e)
            if (strncmp(*e, "AGENTPING_", 10) == 0) { forensic_run = true; break; }
    }
    if (argc == 1 && !forensic_run) {
        char why[1024] = {0};
        if (ap_autostart_repair(why, (int)sizeof why) > 0) printf("[开机项] %s\n", why);
        fflush(stdout);
    }
    if (!glfwInit()) return 2;
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);   // 窗口先藏，定位好再 show，免得在默认位置闪一下
    // 出图轮不许抢键盘：取证实例出现在他正在打字的桌面上，一 show 就会成 key 窗口，
    // 他的拼音直接落进这块面板（2026-10-29 实测：没人碰面板，搜索框里却多了「xian」）。
    if (getenv("AGENTPING_SHOT")) glfwWindowHint(GLFW_FOCUS_ON_SHOW, GLFW_FALSE);
    glfwWindowHint(GLFW_FLOATING, g_cfg.on_top ? GLFW_TRUE : GLFW_FALSE);
    glfwWindowHint(GLFW_DECORATED, windowed ? GLFW_FALSE : GLFW_TRUE);
    // 稿子的 #win 是 rounded-16 + 1px hairline 的浮层，圆角外必须真透明，
    // 否则圆角处会露出一方底色，macOS 上就是一张贴在桌面上的矩形。
    glfwWindowHint(GLFW_TRANSPARENT_FRAMEBUFFER, windowed ? GLFW_TRUE : GLFW_FALSE);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 2);
    const int H = windowed ? (int)kCanvasH : 920;
    // 探针改两行：六语一排（416 面板＋24 间距＝pitch 440）。
    // 宽度＝14＋6×440＝2654，向上取 2660；高 ≥850＋tile 顶偏移 50 → 920。
    const int offW = windowed ? kPanelW : 2660;
    GLFWwindow* win = glfwCreateWindow(offW, H, "Agent Ping", nullptr, nullptr);
    if (!win) return 2;
    g_win = win;
    glfwMakeContextCurrent(win);
#ifndef __APPLE__
    {
        // 灯舱这条带要两样齐全才允许出现：点得穿（否则它是一块挡桌面的透明柱子）＋
        // 读得到全局指针（否则「推近才长开」永远不触发，摆出来的是一根打不开的柱子）。
        // 这一问不改窗口状态：置空/还原输入形状是 ApplyWindowMode 的活，建窗时动它会把
        // 「面板本来该收点击」这一档先写脏。Wayland 上 GLFW 的穿透属性给得了、X 的指针读不到，
        // 于是整条带关——这是要的效果，不是漏的。
        char pr[96] = {0};
        const bool canPass = ap_mouse_passthrough_supported(win, pr, (int)sizeof pr) > 0;
        double gx = 0, gy = 0;
        const bool canCur = ap_global_cursor(&gx, &gy);
        g_edgeHost = canPass && canCur;
        printf("[灯舱] 这条路＝%s（穿透 %s｜全局指针 %s｜%s）\n", g_edgeHost ? "有" : "没有",
               canPass ? "有" : "没有", canCur ? "读得到" : "读不到", pr);
        fflush(stdout);
    }
#endif

    std::vector<unsigned char> font_data[FACE_N];
    bool glfw_backend_initialized = false, opengl_backend_initialized = false;
    const auto destroy_context = [&](ImGuiContext* ctx) {
        if (opengl_backend_initialized) ImGui_ImplOpenGL3_Shutdown();
        if (glfw_backend_initialized) ImGui_ImplGlfw_Shutdown();
        ImGui::DestroyContext(ctx);
    };
    std::unique_ptr<ImGuiContext, decltype(destroy_context)> context(ImGui::CreateContext(), destroy_context);
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    // 全部坐标都是手算的绝对位置，ImGui 自己的边距/圆角/底色必须清零，
    // 否则整块面板会被默认的 8px WindowPadding 推移、被默认窗色蒙一层。
    ImGuiStyle& st = ImGui::GetStyle();
    st = ImGuiStyle();
    st.WindowPadding = ImVec2(0, 0);
    st.FramePadding = ImVec2(0, 0);
    st.ItemSpacing = ImVec2(0, 0);
    st.ItemInnerSpacing = ImVec2(0, 0);
    st.WindowRounding = 0.0f;
    st.WindowBorderSize = 0.0f;
    st.ChildRounding = 0.0f;
    st.GrabRounding = 0.0f;
    st.FrameRounding = 0.0f;
    // 卡底由 drawPanel 末尾自己画（要圆角），所以把 ImGui 窗口的默认方底压成全透明。
    st.Colors[ImGuiCol_WindowBg] = ImVec4(0, 0, 0, 0);

    // 只预烘「界面固定文案」的码点。会话标题是从盘上读来的、下一轮就换一批，
    // 所以不烘它 —— 这一版 ImGui 的字形库是按需栅格化的（OpenGL3 后端带
    // RendererHasTextures，imgui_draw.cpp:3507 那条全量预烘分支根本不走），
    // 首个用到的码点在当帧就补进图集并上传，不必重启也不必重建字体。
    ImFontGlyphRangesBuilder chrome;
    AddChromeText(chrome);
    ImVector<ImWchar> ranges; chrome.BuildRanges(&ranges);
    char path[1024];
    // 整张图集统一走 FreeType 加载器：1.93 还不支持逐字体换加载器
    // （imgui_draw.cpp:3127 明确断言 LoaderInit 必须为空）。默认的 stb 没有给轮廓
    // 加粗的能力，粗档只能靠画两遍错开一格，收尾处会留下双线/灰边。
    io.Fonts->SetFontLoader(ImGuiFreeType::GetFontLoader());
    for (int f = 0; f < FACE_N; f++) {
        snprintf(path, sizeof path, "%s/%s", dir, kFace[f]);
        std::ifstream input(path, std::ios::binary | std::ios::ate);
        const std::streamsize size = input.tellg();
        if (size <= 0 || size > 0x7fffffff) {
            fprintf(stderr, "字体读取失败 %s\n", path);
            return 2;
        }
        font_data[f].resize((size_t)size);
        input.seekg(0);
        if (!input.read((char*)font_data[f].data(), size)) {
            fprintf(stderr, "字体读取失败 %s\n", path);
            return 2;
        }
    }
    int baked = 0;
    for (int t = 0; t < TIER_N; t++) {
        for (int f = 0; f < FACE_N; f++) {
            if (!FaceUsed(t, f)) continue;
            snprintf(path, sizeof path, "%s/%s", dir, kFace[f]);
            ImFontConfig fc; fc.SizePixels = Bake(t, f);
            fc.FontDataOwnedByAtlas = false;
            // Bundled Noto named instances 4/5/6 are 400/500/600; CJK defaults to 100.
            fc.FontNo = f <= KR ? (4 << 16) : 0;
            // LightHinting＝ClearType 式纵向吸附：只竖向对齐像素格，横向保形。
            // 面板里大量文字画在分数 Y 上（TextMid 的居中算式），完全无吸附会让
            // 横向笔画落在两行像素之间——灰底小字发虚一半是它。
            fc.FontLoaderFlags = ImGuiFreeTypeLoaderFlags_LightHinting;
            g_font[t][f] = io.Fonts->AddFontFromMemoryTTF(font_data[f].data(), (int)font_data[f].size(), Bake(t, f), &fc, ranges.Data);
            if (!g_font[t][f]) { fprintf(stderr, "字体加载失败 %s @%.1fpx\n", path, Bake(t, f)); return 2; }
            baked++;
            if (kTierW[t] > 0 && !MonoTier(t)) {
                ImFontConfig fb; fb.SizePixels = Bake(t, f);
                fb.FontDataOwnedByAtlas = false;
                fb.FontNo = (4 + kTierW[t]) << 16;
                fb.FontLoaderFlags = ImGuiFreeTypeLoaderFlags_LightHinting;
                g_fontB[t][f] = io.Fonts->AddFontFromMemoryTTF(font_data[f].data(), (int)font_data[f].size(), Bake(t, f), &fb, ranges.Data);
                if (!g_fontB[t][f]) {
                    fprintf(stderr, "粗体字形加载失败 %s @%.1fpx\n", path, Bake(t, f));
                    return 2;
                }
                baked++;
            }
        }
    }

    // Retina 上必须告诉 ImGui 按几倍栅格化字形。它只在 g.Font 变化时自己Stamp
    // （imgui.cpp:9300），而我们的混排是直接对各档字体各调 AddText，
    // 不 Stamp 就会拿 1x 的字形画进 2x 帧缓冲 —— 实测整片文字发虚。
    {
        int ww = 0, wh = 0, fw = 0, fh = 0;
        glfwGetWindowSize(win, &ww, &wh);
        glfwGetFramebufferSize(win, &fw, &fh);
        float dens = wh > 0 ? (float)fh / (float)wh : 1.0f;
        for (int t = 0; t < TIER_N; t++)
            for (int f = 0; f < FACE_N; f++) {
                if (g_font[t][f]) g_font[t][f]->CurrentRasterizerDensity = dens;
                if (g_fontB[t][f]) g_fontB[t][f]->CurrentRasterizerDensity = dens;
            }
        printf("[字形] %d 档字号 × %d 字体＝烘了 %d 张，栅格密度 %.1fx（窗口 %dx%d / 帧缓冲 %dx%d）\n",
               TIER_N, FACE_N, baked, dens, ww, wh, fw, fh);
    }

    glfw_backend_initialized = ImGui_ImplGlfw_InitForOpenGL(win, true);
    if (!glfw_backend_initialized) return 2;
#ifdef __APPLE__
    {
        Class c = objc_getClass("GLFWContentView");
        Method m = c ? class_getInstanceMethod(c, sel_registerName("keyDown:")) : nullptr;
        if (m) g_origKeyDown = method_setImplementation(m, (IMP)KeyDownHook);
        if (c) class_addMethod(c, sel_registerName("inputContext"), (IMP)NoInputContext, "@@:");
        if (c) class_addMethod(c, sel_registerName("acceptsFirstMouse:"), (IMP)AcceptsFirstMouseOn,
                               "B@:@");
        // 搜索框的原生输入框：组词/候选/退格全在 NSTextField 里，中文不再只剩 ⌘V。
        ap_field_set_change_cb(FieldChanged);
        ap_field_set_done_cb(FieldDone);
    }
#endif
#ifdef __APPLE__
    opengl_backend_initialized = ImGui_ImplOpenGL3_Init("#version 150");
#else
    opengl_backend_initialized = ImGui_ImplOpenGL3_Init("#version 130");
#endif
    if (!opengl_backend_initialized) return 2;
    // 屏头/菜单栏的品牌图是 GL 纹理，必须在上下文就绪之后建一次。
    BrandUpload();
    MarkUpload();   // 灯舱的三枚白形遮罩同一条命：上下文就绪后才能烘

    // AGENTPING_FIXTURE：用探针样例数据顶掉活扫描（空态、定数版面的实拍验证要走这条）。
    const bool use_fixture = getenv("AGENTPING_FIXTURE") != nullptr;
    std::thread scanner;
    if (use_fixture) {
        LoadProbeFixture();
        g_seq.fetch_add(2);          // 实拍条件要求 g_seq≥2
        g_pd_seq = g_seq.load();
    } else {
        scanner = std::thread(ScanLoop);
    }

    auto drawPanel = [&](float x, float y, float w, int loc, int view) {
        g_fmt_loc = loc;   // R31Compact 的「亿/億/억」档按当前渲染语言选写法
        ImGui::SetNextWindowPos(ImVec2(x, y));
        // r20 是固定 640 高的浮层：宽度恒 340，内容超出走屏内滚动，窗口不跟着内容收放。
        ImGui::SetNextWindowSize(ImVec2(w, (float)WantedWindowH()));
        // 名字必须带上屏别与语种：探针一帧里同一语会 Begin 两次，撞了窗口 ID 就会叠裁剪矩形。
        char wname[32]; snprintf(wname, sizeof wname, "%s##%s", ViewTag(view),
                                 kLocTag[loc % kLocales]);
        ImGui::Begin(wname, nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                      ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus |
                                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        // AGENTPING_TN=<秒>：把动画时钟钉死在指定位相，取证才量得准呼吸/转圈的某一相。
        static const char* kTnLock = getenv("AGENTPING_TN");
        const double tn = kTnLock ? atof(kTnLock) : glfwGetTime();

        // 接线状态六屏共用（导航那颗的琥珀点也要它）；读两份小配置，两秒缓存。
        RefreshHooks(false);
        // 详情两屏要指一行具体会话。从别的屏直接切过来（探针按 VIEW 切）时自己挑第一条真有的，
        // 没有就照实画空态——不编一行假会话来填版面。
        if ((view == 3 || view == 4) && (g_sel_key.empty() || !SelectedRow(g_sel_key))) {
            g_sel_key.clear();
            g_sel_kind = view == 3 ? 1 : 2;
            for (const auto& r : g_pd.rows) {
                if (r.state != ap::ST_AWAIT || r.inferred) continue;
                if (view == 3 ? !RowAsksQuestion(r) : RowAsksQuestion(r)) continue;
                if (view == 4 && r.tool.empty() && r.question.empty()) continue;
                g_sel_key = r.key;
                g_sel_copy = r;
                break;
            }
        }

        // 账户屏同理：探针直接 VIEW=7 进来时挑第一路有额度的工具，没有就照实画空态。
        if (view == 7 && (g_r31_account.empty() || !R31ToolOf(g_r31_account))) {
            g_r31_account.clear();
            for (const auto& t : g_pd.tools) {
                if (!t.present()) continue;
                if (R31QuotaAny(t)) {
                    g_r31_account = t.id;
                    break;
                }
            }
            if (g_r31_account.empty())
                for (const auto& t : g_pd.tools)
                    if (t.present() && (t.usage.total() > 0 || t.has_credits)) { g_r31_account = t.id; break; }
        }

        // 分屏路由（§2.3.1）：设置 / 接线 / 授权聚焦仍是 r20 版面（产品未要求重做），
        // 其余六屏走 R31。两者都要回写 g_bodyTop/g_bodyBot/g_contentH/g_scrollMax。
        // 横幅那一档不在这张路由表里：它不是「一屏」，是同一块窗口换了一副尺寸。
        if (g_bannerActive)
            g_panelH = g_bannerH = R31Banner(dl, x, y, w, loc, tn);
        else if (view == 1 || view == 2 || view == 4)
            g_panelH = R20Draw(dl, x, y, w, (float)WantedWindowH(), loc, view, tn);
        else
            g_panelH = R31Draw(dl, x, y, w, (float)WantedWindowH(), loc, view, tn);
        ImGui::Dummy(ImVec2(w, g_panelH));
        ImGui::End();
    };


    if (windowed) {
        // 主显示器拿不到时不能拿窗口尺寸当屏幕宽——实测那样会把面板摆到 x=-14，
        // 整块内容跑到屏幕外，只留一条边，看起来像"双击没反应"。
        int mn = 0;
        GLFWmonitor** mons = glfwGetMonitors(&mn);
        GLFWmonitor* mon = glfwGetPrimaryMonitor();
        if (!mon && mn > 0) mon = mons[0];
        int mx = 0, my = 0, mw = 0, mh = 0;
        if (mon) {
            const GLFWvidmode* vm = glfwGetVideoMode(mon);
            glfwGetMonitorPos(mon, &mx, &my);
            if (vm) { mw = vm->width; mh = vm->height; }
        }
#if defined(__APPLE__)
        // 本机实测：命令行/nohup 起的进程里 CGGetActiveDisplayList 返回 0 块活动屏，
        // 于是 glfwGetMonitors 也是空——但 CGDisplayBounds(CGMainDisplayID()) 照样给得出
        // 1920x1080@(0,0)。所以 GLFW 这条路走不通时退回 CoreGraphics，而不是猜一个尺寸。
        if (!mw || !mh) {
            CGRect b = CGDisplayBounds(CGMainDisplayID());
            if (b.size.width > 1 && b.size.height > 1) {
                mx = (int)b.origin.x; my = (int)b.origin.y;
                mw = (int)b.size.width; mh = (int)b.size.height;
                printf("[窗口] GLFW 认不出显示器，改用 CoreGraphics 主屏\n");
            }
        }
#endif
        if (!mw || !mh) { mw = 1440; mh = 900; }   // 两条路都空（没有窗口服务器）时的最后兜底
        // 拖动过的位置优先（在屏内才用）；没拖过＝贴着菜单栏右下方
        if (g_cfg.win_x >= mx - 60 && g_cfg.win_x + offW <= mx + mw + 60 &&
            g_cfg.win_y >= my && g_cfg.win_y <= my + mh - 120)
            glfwSetWindowPos(win, g_cfg.win_x, g_cfg.win_y);
        else
            glfwSetWindowPos(win, mx + mw - offW - 14, my + 34);
        g_budgetH = (float)(mh - 34 - my - 12);   // 从 y=34 到屏底再留 12pt
        int px, py; glfwGetWindowPos(win, &px, &py);
        printf("[窗口] %d 个显示器，可视 %dx%d@(%d,%d) → 面板落在 (%d,%d)\n",
               mn, mw, mh, mx, my, px, py);
        fflush(stdout);
        // 面板位置记下来：窗口之后还要换成右缘手柄/横幅，回来时按这个位置落。
        g_panelX = px;
        g_panelY = py;
        g_panelPosKnown = true;
        // 右缘手柄贴的是工作区（去掉菜单栏与 Dock），不是整屏：用整屏会在 Dock 底下
        // 露出半截，卡片顶也会被菜单栏压住。拿不到才退回整屏，并在日志里写明走的哪条。
        {
            double wax = mx, way = my, waw = mw, wah = mh;
            const bool real = ap_work_area(&wax, &way, &waw, &wah);
            if (!real) { wax = mx; way = my; waw = mw; wah = mh; }
            g_waX = (int)std::lround(wax);
            g_waY = (int)std::lround(way);
            g_waW = (int)std::lround(waw);
            g_waH = (int)std::lround(wah);
            g_waKnown = g_waW > 0 && g_waH > 0;
            printf("[窗口] 工作区 %dx%d@(%d,%d)（%s）\n", g_waW, g_waH, g_waX, g_waY,
                   real ? "去掉菜单栏/Dock" : "取不到，退回整屏");
            fflush(stdout);
        }
        g_edgeHy = EdgeHome();
        // 右缘舱开不开由设置盘说了算（11-02 用户要求）：关掉时整条右缘什么都不留——
        // 常驻的舱、静止的细线、推近长出的胶囊一起没有。放在取证开关之前：
        // AGENTPING_EDGE=dock|peek 与 AGENTPING_EDGE_OFF 仍盖得过它，否则钉档出图轮
        // 会被他存下的偏好拦成一张空屏。
        g_edgeOff = !g_cfg.edge_dock;
        // 右缘灯舱的取证开关。状态用 AGENTPING_EDGE=dock|sliver|peek 钉死，
        // 指针用 AGENTPING_EDGE_CURSOR=x,y 喂逻辑点（真指针可能不在屏上，出图轮不许动它）。
        {
            const char* eo = getenv("AGENTPING_EDGE_OFF");
            if (eo && *eo && strcmp(eo, "0") != 0) g_edgeOff = true;
            const char* ee = getenv("AGENTPING_EDGE_EMPTY");
            if (ee && *ee && strcmp(ee, "0") != 0) g_edgeEmpty = true;
            // AGENTPING_EDGE_NORUN=1：有待处理、一个都没在跑。这一格以前没法出图，
            // 而「光只跟着在跑走」这条判据必须拍得出反证，不是写在注释里就算。
            const char* en = getenv("AGENTPING_EDGE_NORUN");
            if (en && *en && strcmp(en, "0") != 0) g_edgeNoRun = true;
            const char* et = getenv("AGENTPING_EDGE_TRACE");
            if (et && *et && strcmp(et, "0") != 0) g_edgeTrace = true;
            const char* er = getenv("AGENTPING_EDGE_ROW");
            if (er && *er) g_edgeRowForce = atoi(er);
            // AGENTPING_EDGE_CLICK=N：对预览卡第 N 行（从 0 数）发一次合成点击。
            // 钉行号不钉坐标——这张卡没有 g_hits 可认，行数一漂坐标就落到别的行上，
            // 与面板那条「展开N」同一个理由。出图轮里 JumpAndReport 本来就惰性，
            // 所以这一击只写「看过」账，不会真的把别的 App 唤到前台。
            const char* ek = getenv("AGENTPING_EDGE_CLICK");
            if (ek && *ek) g_edgeClickRow = atoi(ek);
            // F 窄柱的取证口：类别启动时钉一次（之后跟悬停/清空走）；剪影与 chip 的
            // 悬停钉序号、合成点击也钉序号——几何漂了序号仍落在同一枚上。
            const char* ekind = getenv("AGENTPING_EDGE_KIND");
            if (ekind && *ekind) g_edgeKind = !strcmp(ekind, "steel") ? 1 : 0;
            const char* em = getenv("AGENTPING_EDGE_MARK");
            if (em && *em) g_edgeMarkForce = atoi(em);
            const char* emc = getenv("AGENTPING_EDGE_MARK_CLICK");
            if (emc && *emc) g_edgeMarkClick = atoi(emc);
            const char* ech = getenv("AGENTPING_EDGE_CHIP");
            if (ech && *ech) g_edgeChipForce = atoi(ech);
            const char* ecc = getenv("AGENTPING_EDGE_CHIP_CLICK");
            if (ecc && *ecc) g_edgeChipClick = atoi(ecc);
            const char* ec = getenv("AGENTPING_EDGE_CURSOR");
            if (ec && *ec) {
                float cx0 = 0, cy0 = 0, cx1 = 0, cy1 = 0;
                double ct1 = 0;
                if (sscanf(ec, "%f,%f>%f,%f@%lf", &cx0, &cy0, &cx1, &cy1, &ct1) == 5) {
                    g_edgeCurX = cx0; g_edgeCurY = cy0; g_edgeCurSet = true;
                    g_edgeCur2X = cx1; g_edgeCur2Y = cy1; g_edgeCur2At = ct1;
                    g_edgeCur2Arm = true;
                } else if (sscanf(ec, "%f,%f", &cx0, &cy0) == 2) {
                    g_edgeCurX = cx0; g_edgeCurY = cy0; g_edgeCurSet = true;
                }
            }
            const char* es = getenv("AGENTPING_EDGE");
            if (es && *es) {
                if (!strcmp(es, "dock")) g_edgeForce = EDGE_IDLE;
                else if (!strcmp(es, "sliver")) { g_edgeForce = EDGE_IDLE; g_edgeEmpty = true; g_edgeRevealForce = 1; }
                else if (!strcmp(es, "nub")) { g_edgeForce = EDGE_IDLE; g_edgeEmpty = true; g_edgeRevealForce = 0; }
                else if (!strcmp(es, "peek")) g_edgeForce = EDGE_PEEK;
            }
            // 出图轮默认不插灯舱：老脚本的 AGENTPING_PANEL=0 要的是「窗口收起来」。
            // 要拍舱体就显式给 AGENTPING_EDGE=…；命中探针那档也要让舱体真的在。
            if (g_shot_to && !getenv("AGENTPING_EDGE") && !getenv("AGENTPING_EDGE_HITPROBE"))
                g_edgeOff = true;
            if (g_edgeForce >= 0) g_edgeOff = false;
        }

        std::string icon = BundleResources() + "/menubar-icon@2x.png";
        if (sb_show(icon.c_str(), T("sb_hint", g_loc), T("sb_show_hide", g_loc),
                    T("sb_quit", g_loc), TogglePanel, nullptr) != 0)
            fprintf(stderr, "[状态项] 本平台还没有实现，只有窗口\n");

        glfwSwapInterval(1);
        glfwShowWindow(win);
        sb_float_window(g_winMode != WIN_EDGE);
        // 切到别的 App 就收面板：macOS 走应用退前台通知；X11 没有这条通知，挂窗口焦点
        // 回调顶（点自己托盘会先失焦一次，TogglePanel 里按 0.4s 窗口把那一击认作「收」）。
        ap_set_app_deactivate_cb(HideOnFocusLoss);
#ifndef __APPLE__
        glfwSetWindowFocusCallback(win, [](GLFWwindow*, int focused) {
            if (!focused) HideOnFocusLoss();
        });
#endif
        // AGENTPING_SHOT=出图路径：把**真窗口**的帧缓冲回读出来存 PPM，然后自己收摊。
        // 为什么需要这一条：从命令行截屏（screencapture -x / -R）在本机只会得到一张纯黑图——
        // 驱动器没有「屏幕录制」授权，实测 3840x2160 全画面只有 1 种颜色 (0,0,0)。
        // 而 glReadPixels 读的是这个窗口自己合成后的像素，Retina 真实栅格，不依赖授权。
        const char* shot_to = getenv("AGENTPING_SHOT");
        // 出图与取证跑不许吵人：整层不响，否则一次截屏顺手发四条横幅。
        const bool alerts_on = windowed && !shot_to &&
                               strcmp(getenv("AGENTPING_ALERT") ? getenv("AGENTPING_ALERT") : "1", "0") != 0;
        if (alerts_on) ap_notify_on_click(OnBannerClick, nullptr);
        else fprintf(stderr, "[提醒] 本轮不响（出图／AGENTPING_ALERT=0／非窗口模式）\n");
        fflush(stderr);
        // AGENTPING_BANNER=1：把券横幅摆上屏取证。文案与数字都还走 claims_scan 的磁盘真读数，
        // 只是不等「本期第一次」那道判据——出图轮的账本本来就指向临时目录。
        {
            const char* seed = getenv("AGENTPING_BANNER");
            if (seed && *seed && strcmp(seed, "0") != 0) {
                const double nowSec = (double)std::time(nullptr);
                for (const auto& c : ap::claims_scan(nowSec)) {
                    if (!c.ready) continue;
                    char line[192];
                    if (c.credit_known)
                        snprintf(line, sizeof line, T("claim_credit", g_loc), (long long)c.credit);
                    else
                        snprintf(line, sizeof line, "%s", T("claim_open", g_loc));
                    BannerItem bi;
                    bi.agent = c.vendor; bi.key = "claim:" + c.vendor;
                    bi.title = c.name + " · " + T("claim_word", g_loc);
                    bi.body = std::string(line) + " · " + T("claim_goto", g_loc);
                    g_banners.push_back(bi);
                }
                g_panelVisible = false;
                g_modeDirty = true;
                printf("[横幅] 摆样 %d 条（AGENTPING_BANNER，只读磁盘上的真读数）\n",
                       (int)g_banners.size());
                fflush(stdout);
            }
        }
        double lastResize = glfwGetTime();
        int settle = 0;
        // AGENTPING_SNI_HOLD=毫秒：只挂着总线就收摊的取证模式。
        // 状态项的数不在我们这块窗口里（由宿主画），所以这一档不出图，只保证
        // 「宿主来读的时候进程还在」——没有它，自检脚本要么把窗口关掉导致总线名消失，
        // 要么一直跑不退出。
        static const char* kHolding = getenv("AGENTPING_SNI_HOLD");
        const double hold_ms = kHolding ? atof(kHolding) : 0.0;
        const double hold_until = hold_ms > 0.0 ? glfwGetTime() + hold_ms / 1000.0 : 0.0;
        // AGENTPING_PANEL=0：以「面板收着」起跑。真机上收面板是点菜单栏那颗，探针点不到它，
        // 而券横幅恰恰只在收着的时候才该出现——不补这个口，「开关能不能拦住横幅」就没法验。
        if (const char* pv = getenv("AGENTPING_PANEL")) {
            if (!strcmp(pv, "0")) {
                g_panelVisible = false;
                g_modeDirty = true;
#ifndef __APPLE__
                glfwHideWindow(win);
#endif
                printf("[面板] 按 AGENTPING_PANEL=0 起跑在收起态\n");
                fflush(stdout);
            }
        }
        double screen_checked_at = -1;
        while (!glfwWindowShouldClose(win)) {
            glfwPollEvents();
            sb_pump();
#ifdef __APPLE__
            if (glfwGetTime() - screen_checked_at >= 1.0) {
                screen_checked_at = glfwGetTime();
                double x, y, width, height;
                if (ap_work_area(&x, &y, &width, &height)) {
                    const int nx = (int)std::lround(x), ny = (int)std::lround(y);
                    const int nw = (int)std::lround(width), nh = (int)std::lround(height);
                    if (nx != g_waX || ny != g_waY || nw != g_waW || nh != g_waH) {
                        g_waX = nx; g_waY = ny; g_waW = nw; g_waH = nh;
                        g_waKnown = true;
                        g_budgetH = (float)nh;
                        if (g_panelPosKnown) {
                            const int panel_height = (int)(std::min({std::max(g_panelH, 400.0f), (float)nh, (float)kCanvasH}) + 0.5f);
                            g_panelX = std::clamp(g_panelX, nx, nx + std::max(0, nw - kPanelW));
                            g_panelY = std::clamp(g_panelY, ny, ny + std::max(0, nh - panel_height));
                        }
                        g_modeDirty = true;
                        g_relayout = true;
                        printf("[窗口] 工作区变化 %dx%d@(%d,%d)，重新定位\n", nw, nh, nx, ny);
                        fflush(stdout);
                    }
                }
            }
            // AGENTPING_REAL_CLICK="x,y"：在 HID 层发一次真鼠标按下/抬起（与用户的物理鼠标
            // 同一条系统路径，区别于 AGENTPING_CLICK 的合成按下）。诊断「真点击不生效」用。
            static const char* kRealClick = getenv("AGENTPING_REAL_CLICK");
            static bool realClickDone = false;
            if (kRealClick && !realClickDone && glfwGetTime() > 2.5 && g_seq.load() >= 1) {
                static int rcPhase = 0;
                float rx2 = 0, ry2 = 0;
                if (sscanf(kRealClick, "%f,%f", &rx2, &ry2) == 2) {
                    const CGPoint pt = CGPointMake(rx2, ry2);
                    if (rcPhase == 0) {
                        CGEventRef dn = CGEventCreateMouseEvent(nullptr, kCGEventLeftMouseDown, pt, (CGMouseButton)0);
                        CGEventPost(kCGHIDEventTap, dn);
                        CFRelease(dn);
                        rcPhase = 1;
                        fprintf(stderr, "[真点击] 按下 @ (%.0f,%.0f)\n", rx2, ry2);
                    } else if (rcPhase == 1 && glfwGetTime() > 2.65) {
                        CGEventRef up = CGEventCreateMouseEvent(nullptr, kCGEventLeftMouseUp, pt, (CGMouseButton)0);
                        CGEventPost(kCGHIDEventTap, up);
                        CFRelease(up);
                        rcPhase = 2;
                        realClickDone = true;
                        fprintf(stderr, "[真点击] 抬起\n");
                    }
                } else realClickDone = true;
                fflush(stderr);
            }
#endif
            if (hold_until > 0.0 && glfwGetTime() >= hold_until) {
                printf("[状态项] 挂总线 %.0fms 后收摊（AGENTPING_SNI_HOLD）\n", hold_ms);
                fflush(stdout);
                glfwSetWindowShouldClose(win, GLFW_TRUE);
            }
            // 提醒排在可见性判断之前：面板收着的时候正是它该干活的时候。
            if (alerts_on) {
                long aseq = g_seq.load();
                if (aseq != g_alert_seq) {
                    g_alert_seq = aseq;
                    ap::Snapshot copy;
                    { std::lock_guard<std::mutex> lk(g_mtx); copy = g_snap; }
                    RunAlertRound(copy);
                }
            }
            // AGENTPING_BANNER_CLICK=<agent>/<session>：自己灌一次「有人点了横幅」。
            // 为什么要这条：系统横幅要先有通知授权才存在，而本机档位是「系统里被关着」，
            // 于是「点横幅落到哪一屏」这条主张在活机上永远拍不到。这里把它接到平台回调
            // 同一个登记口，走的还是 DrainBannerClick 那条真路，不是另搭的假状态。
            {
                static bool injected = false;
                const char* bc = getenv("AGENTPING_BANNER_CLICK");
                if (!injected && bc && *bc) {
                    injected = true;
                    const std::string s = bc;
                    const size_t slash = s.find('/');
                    OnBannerClick(s.substr(0, slash).c_str(),
                                  slash == std::string::npos ? "" : s.c_str() + slash + 1, nullptr);
                }
            }
            DrainBannerClick();
            // ── 自绘横幅的开机与收起 ────────────────────────────────────────────
            // 排在这里（可见性判断之前）：面板收着的时候才是它干活的时候，而窗口本
            // 就是那块玻璃，只是换一副尺寸露一下脸。
            {
                // 面板开着就不换画面；横幅只在「面板没占着窗口」时才有屏可占。
                const bool want = !g_banners.empty() && !g_panelVisible;
                if (want && !g_bannerActive) {
                    g_bannerActive = true;
                    g_bannerH = BannerHeight((int)g_banners.size());
                    if (!g_bannerShown) {
                        g_bannerShown = true;
                        // 不许抢焦点：他正在别的 App 里打字，一块提示不该把输入法带出来。
                        // macOS 的 show 与「不抢焦点」由 ApplyWindowMode 一次做全；
                        // X11 没有那一层，仍在这里直接露脸。
                        g_modeDirty = true;
                        g_relayout = true;
#ifndef __APPLE__
                        glfwSetWindowAttrib(win, GLFW_FOCUS_ON_SHOW, GLFW_FALSE);
                        glfwShowWindow(win);
                        glfwSetWindowAttrib(win, GLFW_FOCUS_ON_SHOW, GLFW_TRUE);
#endif
                        printf("[横幅] 弹出 %d 条，不点不收\n", (int)g_banners.size());
                        fflush(stdout);
                    }
                } else if (!want && g_bannerActive) {
                    g_bannerActive = false;
                    g_relayout = true;
                    g_modeDirty = true;
                    if (g_panelVisible)
                        g_bannerShown = false;   // 窗口交给面板拿着了，收它归 TogglePanel 那条路
                    else if (g_bannerShown) {
                        g_bannerShown = false;
#ifndef __APPLE__
                        glfwHideWindow(win);
#endif
                        printf("[横幅] 画面撤了，窗口睡回去（不留在屏上占地方）\n");
                        fflush(stdout);
                    }
                }
            }
            // AGENTPING_EDGE_CYCLE：取证钩子——0.8s 从手柄唤出面板，2.2s 再按「再点一次/失焦」
            // 收回去。走的是真实入口 EdgeOpenPanel/HidePanel，不合成鼠标；出图轮不抢焦点。
            static int cyclePhase = getenv("AGENTPING_EDGE_CYCLE") ? 0 : -1;
            if (cyclePhase >= 0) {
                const double ct = glfwGetTime();
                if (cyclePhase == 0 && ct > 0.8 && g_winMode == WIN_EDGE) {
                    EdgeOpenPanel();
                    cyclePhase = 1;
                } else if (cyclePhase == 1 && ct > 2.2 && g_winMode == WIN_PANEL) {
                    HidePanel();
                    cyclePhase = 2;
                    printf("[边缘] 自检：按「收」把面板放回去\n");
                    fflush(stdout);
                }
            }
            // 同一块窗口换形态（面板/横幅/右缘手柄/收着）只在这里落地：show/hide、尺寸、
            // 位置、焦点、鼠标穿透。排在画面之前，下面的绘制才知道自己该画哪一副。
            if (ApplyWindowMode()) {
                lastResize = glfwGetTime();
                g_edgeBeatAt = 0;   // 换形态后立刻画一帧，别停在上一副的残影上
            }
            // ── 右缘手柄 ─────────────────────────────────────────────────────
            // 这块窗是「320×整条工作区的透明传感器带」：输入与穿透每帧都要跑，
            // 连跳帧时也不能停——否则指针推到边上，永远长不出手柄。
            if (g_winMode == WIN_EDGE) {
                double gx0 = 0, gy0 = 0;
                bool haveCur = false;
                const double enow = glfwGetTime();
                if (g_edgeFirstAt < 0) g_edgeFirstAt = enow;
                if (g_edgeCur2Arm && enow >= g_edgeFirstAt + g_edgeCur2At) {
                    g_edgeCurX = g_edgeCur2X; g_edgeCurY = g_edgeCur2Y;
                    g_edgeCur2Arm = false;
                    if (g_edgeTrace)
                        fprintf(stderr, "[边缘] %.3f 逻辑指针 → (%.0f,%.0f)（换位）\n",
                                enow, g_edgeCurX, g_edgeCurY);
                }
                if (g_edgeCurSet) { gx0 = g_edgeCurX; gy0 = g_edgeCurY; haveCur = true; }
                else haveCur = ap_global_cursor(&gx0, &gy0);
                if (haveCur) {
                    EdgeInput(enow, (float)gx0, (float)gy0, true);
                    const bool wantMouse = EdgeWantsMouse((float)(gx0 - EdgeWinX()),
                                                          (float)(gy0 - EdgeWinY()));
                    const bool flipped = wantMouse == g_edgePass;
                    if (flipped) {   // 要收点击却还穿透着（或反过来）
                        g_edgePass = !wantMouse;
                        ApPass(win, g_edgePass);
                    }
                    // 探针每秒报一次，不只报切换那一帧：静置时「系统命中是谁」才是穿透的证据，
                    // 只报切换等于永远看不见「没挡桌面」的那一半。
                    static double probeAt = 0;
                    if (getenv("AGENTPING_EDGE_HITPROBE") && (flipped || enow - probeAt > 1.0)) {
                        probeAt = enow;
                        const int who = sb_hit_test(gx0, gy0);
                        printf("[命中探针] (%.0f,%.0f) 穿透=%d → 系统命中=%s（%d）%s\n",
                               gx0, gy0, (int)g_edgePass,
                               who == 1 ? "我们的窗口" : who == 2 ? "别的窗口"
                               : who == 0 ? "桌面" : "问不到", who,
                               flipped ? "· 刚切换" : "");
                        fflush(stdout);
                    }
                }
                // 空闲且没有动画/数据变化就不空转 GPU；重扫有新数时借这一帧把 g_pd 重建，
                // 预览卡的行与计数才不是上一轮的快照。
                const long seqE = g_seq.load();
                // EdgeRunMoves() 必须在里面：弧的相位按墙上时钟算（2.4s 一圈）、晕在呼吸，
                // 少了这一项就只剩 2 秒一拍，桌面看到的是瞬移而不是流动。
                const bool dirty = g_edgeForce >= 0 || g_edgeState != EDGE_IDLE ||
                                   enow < g_edgeAnimUntil || enow < g_edgeRevealUntil ||
                                   g_edgeReveal != g_edgeRevealTo ||
                                   seqE != g_pd_seq ||
                                   EdgeRunMoves() ||
                                   enow - g_edgeBeatAt > 2.0;
                if (!dirty) { g_edgeRevealAt = -1; usleep(16000); continue; }   // 空转那几帧不计动画步长
                int fw, fh;
                glfwGetFramebufferSize(win, &fw, &fh);
                glViewport(0, 0, fw, fh);
                glClearColor(0, 0, 0, 0);
                glClear(GL_COLOR_BUFFER_BIT);
                ImGui_ImplOpenGL3_NewFrame();
                ImGui_ImplGlfw_NewFrame();
                ImGui::NewFrame();
                if (seqE != g_pd_seq && !use_fixture) {
                    g_pd_seq = seqE;
                    std::lock_guard<std::mutex> lk(g_mtx);
                    RebuildPanel(g_snap);
                }
                ImGui::SetNextWindowPos(ImVec2(0, 0));
                ImGui::SetNextWindowSize(ImVec2((float)kEdgeW, (float)WantedWindowH()));
                ImGui::Begin("edge##root", nullptr,
                             ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                             ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
                             ImGuiWindowFlags_NoScrollWithMouse |
                             ImGuiWindowFlags_NoBringToFrontOnFocus |
                             ImGuiWindowFlags_NoBackground |
                             ImGuiWindowFlags_NoSavedSettings);
                DrawEdge(ImGui::GetWindowDrawList(), enow);
                ImGui::End();
                ImGui::Render();
                ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
                glfwSwapBuffers(win);
                g_edgeBeatAt = enow;
                // 出图轮：窗口稳定满 2 秒再回读帧缓冲（与面板那一档同一套判据）。
                int cw_now, ch_now; glfwGetWindowSize(win, &cw_now, &ch_now);
                if (g_shot_to && seqE >= 2 && enow - lastResize > 2.0 &&
                    ch_now == WantedWindowH() && cw_now == WantedWindowW()) {
                    int sw, sh; glfwGetFramebufferSize(win, &sw, &sh);
                    std::vector<unsigned char> pix((size_t)sw * sh * 4);
                    glReadPixels(0, 0, sw, sh, GL_RGBA, GL_UNSIGNED_BYTE, pix.data());
                    // 灯舱的说服力全在"透"上：P6 会抹掉 alpha，未画处回读成实心黑，
                    // 这张实拍恰恰证明不了它要证明的东西。这里写 P7 RGB_ALPHA，取证脚本
                    // 用 `ffmpeg -i x.pam x.png` 转回带 alpha 的位图，再叠到桌面底图上。
                    std::ofstream of(g_shot_to, std::ios::binary);
                    const bool opened = of.is_open();
                    if (opened)
                        of << "P7\nWIDTH " << sw << "\nHEIGHT " << sh
                           << "\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n";
                    for (int y = sh - 1; opened && y >= 0; y--)
                        for (int x = 0; x < sw; x++) {
                            unsigned char* p = &pix[((size_t)y * sw + x) * 4];
                            // 帧缓冲里是**预乘**的（ImGui 的混合用 SRC_ALPHA 同时乘 RGB 与 A），
                            // 而 P7 RGB_ALPHA 声明的是直通 alpha。不除回来，叠到桌面上会被乘第二遍：
                            // 实测 .62 的卡底合成后近黑，稿子上同一处是中灰——那是假对比。
                            const int a = p[3];
                            if (a > 0 && a < 255) {
                                for (int c = 0; c < 3; c++) {
                                    const int v = (p[c] * 255 + a / 2) / a;   // 四舍五入的 /a
                                    p[c] = (unsigned char)(v > 255 ? 255 : v);
                                }
                            }
                            of << p[0] << p[1] << p[2] << p[3];
                        }
                    of.close();
                    struct stat sb_st;
                    const bool wrote = opened && ::stat(g_shot_to, &sb_st) == 0 && sb_st.st_size > 0;
                    // 透明与否只能在回读的 RGBA 里当场取三针：空白带必须 0（否则整条 440pt
                    // 宽的柱子在桌面上是块实心黑）；柱体/卡片中心必须落在稿子那档渐变上
                    // （柱 235→242、卡 242→245，否则该看见的反而透了）。
                    const float scl = cw_now > 0 ? (float)sw / (float)cw_now : 1.0f;
                    auto alphaAt = [&](float xpt, float ypt) {
                        const int px = (int)(xpt * scl), py = sh - 1 - (int)(ypt * scl);
                        if (px < 0 || px >= sw || py < 0 || py >= sh) return -1;
                        return (int)pix[((size_t)py * sw + (size_t)px) * 4 + 3];
                    };
                    const ERect hd = EdgeHandleRect();
                    const ERect cd = EdgeCardRect();
                    printf("[实拍] %s（%dx%d，灯舱态）｜状态=%d 行=%d 待处理=%d（介入 %d）"
                           "｜alpha 空白带=%d 舱体=%d 卡片=%d（空白非 0 ＝整条柱子挡桌面）\n",
                           wrote ? g_shot_to : "（未落盘）", sw, sh, g_edgeState, g_edgeRowN,
                           EdgePendingN(), EdgeCount(), alphaAt(160.0f, 20.0f),
                           alphaAt(hd.x + hd.w * 0.5f, hd.y + hd.h * 0.5f),
                           g_edgeState == EDGE_PEEK
                               ? alphaAt(cd.x + cd.w * 0.5f, cd.y + cd.h * 0.5f) : -999);
                    fflush(stdout);
                    glfwSetWindowShouldClose(win, GLFW_TRUE);
                }
                continue;
            }
            if (g_winMode == WIN_HIDDEN) {   // 收起时不空转 GPU，但扫描线程照跑，数字仍是活的
                g_hits.clear();             // 命中区跟着画面一起作废，放回来时不许点在旧几何上
                usleep(16000);
                continue;
            }
            int fw, fh;
            glfwGetFramebufferSize(win, &fw, &fh);
            glViewport(0, 0, fw, fh);
            glClearColor(0, 0, 0, 0);   // 全透明清屏：卡底由 drawPanel 自己画成圆角
            glClear(GL_COLOR_BUFFER_BIT);
            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplGlfw_NewFrame();
            // 系统说已经松开、这一侧还按着：补一次抬起（原因见 RealLeftDown 上那段）。
            // 出图轮不补：那一轮的按下是合成的，真指针本来就没按。
            if (!g_shot_to) {
                ImGuiIO& iio = ImGui::GetIO();
                if (iio.MouseDown[0] && !RealLeftDown()) iio.AddMouseButtonEvent(0, false);
            }
            ImGui::NewFrame();
            // 输入排在绘制之前：这一帧的悬停/按下用的是上一帧登记的命中区，
            // 算完过渡值才画，命中那一帧就亮（滞后的 16ms 比 150ms 的过渡短一个数量级）。
            // ── 标题栏拖动（无边框窗口没有系统拖动条）：按住表头空白拖动＝移动窗口 ──
            // 拖过 4pt 就把这一击作废（g_drag_moved，HandleInput 跳过它的 DoAction）；
            // 松手把位置写进设置盘，下次启动还落在拖到的地方。取证轮（SHOT/点击序列）不参与。
            {
                const ImGuiIO& io = ImGui::GetIO();
                static bool dragArm = false, dragMoved = false;
                static ImVec2 dragWin0(0, 0), dragMouse0(0, 0);
                const bool down = io.MouseDown[0] && !g_shot_to && g_click_seq.empty() &&
                                  g_panelVisible;
                int wx0 = 0, wy0 = 0;
                glfwGetWindowPos(win, &wx0, &wy0);
                const ImVec2 mp = io.MousePos;
                bool onHit = false;
                for (const auto& h2 : g_hits)
                    if (mp.x >= h2.x0 && mp.x < h2.x1 && mp.y >= h2.y0 && mp.y < h2.y1) {
                        onHit = true;
                        break;
                    }
                // 表头右端是图标簇（齿轮／搜索／折叠）：按在那儿是点按，绝不起拖。
                // 只靠命中区判不够——布局刚换帧时命中区还是上一帧的，正好漏掉刚点的那颗；
                // 所以再按几何划一条死线（图标簇宽 90pt 贴右沿）。
                const bool inHead = (mp.y <= 54.0f) && mp.x < io.DisplaySize.x - 90.0f;
                // 全局光标点优先走平台的全局读数：io.MousePos 只在指针位于窗口内时才更新，
                // 按住表头快速上拖、指针一出顶边就冻住，窗口跟着停摆再追——就是用户说的
                // 「不能稳定随鼠标移动，还有点飘」。全局点不掺窗口位置，算差值没有反馈回路；
                // 按下那一帧记基准，常数偏移（坐标系翻转的残余）自己消掉。平台拿不到才退回
                // 「窗口原点＋视口内鼠标」（X11 那一档）。
                // 叫醒这一下也允许起拖：面板从菜单栏打开时 App 尚未激活，头一次按表头就是
                // 激活那一按；以前跳过它，第一次拖永远没反应，得再按一次（2026-10-31 实测）。
                double gx = 0, gy = 0;
                const ImVec2 gCur = ap_global_cursor(&gx, &gy)
                                        ? ImVec2((float)gx, (float)gy)
                                        : ImVec2((float)wx0 + mp.x, (float)wy0 + mp.y);
                if (down && !dragArm && inHead && !onHit) {
                    dragArm = true;
                    dragMoved = false;
                    dragWin0 = ImVec2((float)wx0, (float)wy0);
                    dragMouse0 = gCur;
                }
                if (dragArm && !down) dragArm = false;    // 没拖就松手＝一次普通空白点击
                if (dragArm && down) {
                    const float dx = gCur.x - dragMouse0.x, dy = gCur.y - dragMouse0.y;
                    if (dragMoved || dx * dx + dy * dy > 16.0f) {
                        dragMoved = true;
                        g_drag_moved = true;
                        glfwSetWindowPos(win, (int)std::lround(dragWin0.x + dx),
                                         (int)std::lround(dragWin0.y + dy));
                    }
                }
                if (!down && dragMoved) {                 // 拖完松手：落盘位置，放行下一击
                    dragMoved = false;
                    g_cfg.win_x = wx0;
                    g_cfg.win_y = wy0;
                    std::string err;
                    if (!ap::save_alert_cfg(g_cfg, &err))
                        fprintf(stderr, "[窗口] 位置没存下：%s\n", err.c_str());
                }
            }
            HandleInput(ImGui::GetIO(), glfwGetTime());
            g_drag_moved = false;
            {   // 滚动缓动：每帧向目标推近 24%，差半像素内贴齐——滚轮不再是瞬移
                g_scroll[g_view] += (g_scrollTarget[g_view] - g_scroll[g_view]) * 0.24f;
                if (std::fabs(g_scrollTarget[g_view] - g_scroll[g_view]) < 0.5f)
                    g_scroll[g_view] = g_scrollTarget[g_view];
                g_scroll[g_view] = std::fmin(g_scrollMax[g_view],
                                             std::fmax(0.0f, g_scroll[g_view]));
                g_scrollTarget[g_view] = std::fmin(g_scrollMax[g_view],
                                                   std::fmax(0.0f, g_scrollTarget[g_view]));
            }
            g_hits.clear();
            // 重扫描落地就重摆行。必须放在 NewFrame 之后：RebuildPanel 里要量字宽，
            // 而量字宽会在图集还没建起来时就把字形烘进去（图集此时 RendererHasTextures
            // 还是 false，走的是旧的全量预烘路），实测整屏文字会掉到一成亮度。
            long seq = g_seq.load();
            if (seq != g_pd_seq && !use_fixture) {
                g_pd_seq = seq;
                std::lock_guard<std::mutex> lk(g_mtx);
                RebuildPanel(g_snap);
            }
            drawPanel(0, 0, (float)WantedWindowW(), g_loc, g_view);
            // AGENTPING_HITS=1：把这一帧真登记出来的命中区打到 stderr。
            // 取证要按坐标钉悬停/点击，而坐标只有绘制那一趟算得准——手按着稿子估一份，
            // 估错就会「钉在按钮旁边的空白上」然后判成命中失效。
            // 触发条件是「内容变了就打」而不是「只打第一帧」：点击发生在第 2~3 帧，
            // 只报首帧的话日志里根本没有点击后的版面，「点一下到底换了什么」就只能靠脑补。
            // 3 秒一轮的重扫数据相同 ⇒ 文本相同 ⇒ 不重复刷屏。
            if (getenv("AGENTPING_HITS") && !g_hits.empty()) {
                static const char* prev = nullptr;
                std::string dump;
                char line[1024];        // 折叠账最长 255，加上前缀与浮点数不会截（GCC 会报 -Wformat-truncation）
                // row 位对会话行是行号，对入口是 kFoldRow＋组号（80=介入…84=今日已结束，85=返回总览）：
                // 光看文案分不出两组都收 3 条时点的是哪一条，坐标钉法要靠这个数。
                for (const auto& h : g_hits) {
                    snprintf(line, sizeof line, "[命中区] %s r%d %s %s x %.0f..%.0f y %.0f..%.0f 「%s」\n",
                             ActName(h.act), h.row, h.agent_id.c_str(), h.native_id.c_str(),
                             h.x0, h.x1, h.y0, h.y1, h.label.c_str());
                    dump += line;
                }
                snprintf(line, sizeof line, "[版面] focus=%d page=%d 预算=%.1fpt 折叠账:%s\n",
                         g_focus, g_page, (double)g_budgetH, g_fold_diag);
                dump += line;
                if (prev == nullptr || strcmp(prev, dump.c_str()) != 0) {
                    static std::string keep;
                    keep = dump;
                    prev = keep.c_str();
                    fputs(dump.c_str(), stderr);
                    fflush(stderr);
                }
            }
            ImGui::Render();
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            glfwSwapBuffers(win);
            static float lastPanelH = 0.0f;
            if (std::fabs(g_panelH - lastPanelH) > 1.0f) {   // 内容高变了：窗口跟着收/放
                lastPanelH = g_panelH;
                g_relayout = true;
            }
            if (g_relayout && g_panelH > 0) {   // 内容行数变了就把窗口收到刚好包住
                int cw, ch; glfwGetWindowSize(win, &cw, &ch);
                int px0, py0; glfwGetWindowPos(win, &px0, &py0);
                int want = WantedWindowH(), wantW = WantedWindowW();
                if (ch != want || cw != wantW) {
                    glfwSetWindowSize(win, wantW, want);
                    // 换屏把窗口从 340 撑到 420：右沿必须钉住。Cocoa 的 setContentSize 钉的是
                    // 左上角，于是整块面板会往右挪 80pt 并越过屏幕右沿——日志里那条内容框坐标
                    // 和真实指针的落点就全对不上了。所以改完尺寸立刻按「右沿不动」回写位置。
                    if (cw != wantW) glfwSetWindowPos(win, px0 + cw - wantW, py0);
                    lastResize = glfwGetTime();
                    // 每次真收/放都报一次屏幕坐标，供外部按矩形实拍（无边框，内容框＝窗口框）。
                    // 只在尺寸变了时报，不然 3 秒一轮的重扫会把日志刷满。
                    int px, py; glfwGetWindowPos(win, &px, &py);
                    printf("[窗口] 内容 %dx%d @ (%d,%d)｜%s屏\n", wantW, want, px, py,
                           ViewName(g_view));
                    fflush(stdout);
                    // 高度已经与预算解耦，正常一帧就收敛；留 6 帧余量给异步生效，超了就放弃本轮，
                    // 免得系统真不给高（屏太小）时逐帧硬设尺寸刷日志。
                    if (++settle > 6) { g_relayout = false; }
                } else {
                    g_relayout = false;
                    settle = 0;
                }
            }
            // 行高稳住 2 秒（＝连续两轮重扫没改行数）才回读，不然拍到的是半截列表。
            // AGENTPING_CLICK 序列没走完也不拍：否则「A;B;C」三连点只会拍到 A 之后那一屏。
            int cw_now, ch_now; glfwGetWindowSize(win, &cw_now, &ch_now);
            const bool clicksDone = g_click_seq.empty() ||
                                    (g_click_at >= (int)g_click_seq.size() && g_click_gap == 0);
            if (shot_to && g_seq.load() >= 2 && glfwGetTime() - lastResize > 2.0 && clicksDone &&
                ch_now == WantedWindowH() && cw_now == WantedWindowW()) {   // 窗口收到＝「该摆的高度」才算摆稳；被屏高截断也算稳，否则拍到被裁的一截
                int sw, sh; glfwGetFramebufferSize(win, &sw, &sh);
                std::vector<unsigned char> pix((size_t)sw * sh * 4);
                glReadPixels(0, 0, sw, sh, GL_RGBA, GL_UNSIGNED_BYTE, pix.data());
                std::ofstream of(shot_to, std::ios::binary);
                const bool opened = of.is_open();
                if (opened) of << "P6\n" << sw << "\n" << sh << "\n255\n";
                for (int y = sh - 1; opened && y >= 0; y--)
                    for (int x = 0; x < sw; x++) {
                        unsigned char* p = &pix[((size_t)y * sw + x) * 4];
                        of << p[0] << p[1] << p[2];
                    }
                of.close();
                // 落不了盘就不许报成功：曾经出现过日志写着「实拍 680x1678」、磁盘上什么
                // 都没有的一轮，相对路径在 .app 里跑时按不存在的 cwd 解析。取证只认文件。
                struct stat sb_st;
                const bool wrote = opened && ::stat(shot_to, &sb_st) == 0 && sb_st.st_size > 0;
                if (!wrote) {
                    char cwd[1024] = "?";
                    if (getcwd(cwd, sizeof cwd)) { /* keep */ }
                    fprintf(stderr, "[实拍] 没写成：%s（打不开或写完仍不存在；进程 cwd=%s）——本轮不算出图\n",
                            shot_to, cwd);
                    fflush(stderr);
                }
                time_t when = (time_t)g_snap.scanned_at;
                char stamp[32];
                strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S", localtime(&when));
                // 左上/左下角的 alpha：圆角外应当是 0；圆角内应当是 255。
                // 取样点横向 30pt：面板半径 23pt，顶行在 20pt 处正好压在抗锯齿边上（实测 170）。
                int tl = pix[(sh - 1) * sw * 4 + 3], tlin = pix[(sh - 1) * sw * 4 + 60 * 4 + 3];
                int bl = pix[3];
                printf("[实拍] %s (%dx%d，窗口帧缓冲原样) 数据扫描于 %s｜内容高 g_panelH=%.1fpt，"
                       "窗口内容框 %dx%dpt｜alpha 左上=%d 左下=%d 圆角内=%d（左上 0 才说明透明浮层真的生效）\n",
                       wrote ? shot_to : "（未落盘）", sw, sh, stamp, g_panelH, cw_now, ch_now, tl, bl, tlin);
                if (getenv("AGENTPING_USAGE_AUDIT"))
                    printf("[usage-final] view=%d src=%s scroll=%.1f target=%.1f max=%.1f\n",
                           g_view, g_r31_src.c_str(), g_scroll[g_view], g_scrollTarget[g_view], g_scrollMax[g_view]);
                fflush(stdout);
                sb_float_window(g_winMode != WIN_EDGE);   // 收摊前再报一次：resize 之后浮层属性有没有被 GLFW 改回去
                // 菜单栏那颗不在我们这块窗口里，而外部截屏在这台机器上只会得到纯黑
                // （驱动器没有屏幕录制授权），所以「数字到底挂上去没有」只能让按钮自绘一张。
                if (const char* sb = getenv("AGENTPING_SB_SHOT")) {
                    const int rc = sb_capture(sb);
                    if (rc) fprintf(stderr, "[状态项] 实拍没成：这一档没有可拍的按钮（码 %d）\n", rc);
                    fflush(stderr);
                }
                glfwSetWindowShouldClose(win, GLFW_TRUE);
            }
        }
        g_quit.store(true);
        if (scanner.joinable()) scanner.join();
        FT_Done_FreeType(ft);
        return 0;
    }

    // 离屏探针：一屏一跑（AGENTPING_VIEW 0–8），六语横向并排渲一帧存 PPM。
    // 面板现在是固定 416×850 的浮层，内容超出走屏内滚动；探针这里把预算给足，
    // 让 WantedWindowH() 落到 850 —— 与真窗口同高，量出来的版面才有可比性。
    // kTileGap 必须 > kPanelW(416)，否则相邻 tile 压叠 62pt，六语并排图整张作废。
    const float kTileY = 50.0f, kTileGap = 440.0f;
    g_budgetH = 850.0f;
    g_probe_round = true;   // 从这一行起，合成点击只许走假落点，见 g_probe_round 的声明
    // 至少两轮扫描再拍：Antigravity 的已用 tokens 要第二轮才随 steps 取回，
    // 真实 App 里也就是启动后 3 秒的事。
    for (int i = 0; i < 400 && g_seq.load() < 2; i++) usleep(50000);
    for (int pass = 0; pass < 3; pass++) {
        glClearColor(0, 0, 0, 1);   // 探针窗口不透明：底色清成纯黑，卡框边缘才量得准
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_NewFrame(); ImGui_ImplGlfw_NewFrame(); ImGui::NewFrame();
        if (pass == 0) {   // 图集建起来之后才允许量字宽，见窗口循环里那条注释
            long seq = g_seq.load();
            std::lock_guard<std::mutex> lk(g_mtx);
            g_pd_seq = seq;
            RebuildPanel(g_snap);
            if (getenv("AGENTPING_FIXTURE")) LoadProbeFixture();   // 只影响探针这一段
        }
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(ImVec2((float)offW, (float)H));
        ImGui::Begin("root", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                      ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus |
                                      ImGuiWindowFlags_NoBackground);
        ImGui::PushFont(g_font[T_TITLE][SC]);
        char stamp[96];
        time_t when;
        { std::lock_guard<std::mutex> lk(g_mtx); when = (time_t)g_snap.scanned_at; }
        strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S", localtime(&when));
        ImGui::TextColored(ImVec4(0.5f, 0.5f, 0.55f, 1),
            "Agent Ping · 单壳 Dear ImGui 版 · 屏 %d（%s）· 活数据扫描于 %s · 六语并排 416×850%s",
            g_view, ViewTag(g_view), stamp,
            getenv("AGENTPING_FIXTURE") ? " · 样例数据（AGENTPING_FIXTURE）" : "");
        ImGui::PopFont();
        ImGui::End();
        // 探针这一趟不跑 HandleInput（那是真窗口主循环里的），所以滚动偏移在这里自己钉。
        // 长页的下半截不落这一手就永远拍不到，而它恰恰是新增版式最常待的地方。
        if (const char* kProbeScroll = getenv("AGENTPING_SCROLL"))
            g_scroll[g_view] = g_scrollTarget[g_view] = (float)std::atof(kProbeScroll);
        // 同上：详情那一屏要指哪一行，真窗口里靠点 ⓘ，探针没有指针，就按 key 钉。
        // 详情屏自己那套「挑第一条」永远绕开反推行（见 view 3/4 的兜底），
        // 所以「疑似」那一档点开后的版式只有这条路能拍到。
        if (const char* kSel = getenv("AGENTPING_SEL")) {
            for (const auto& r : g_pd.rows) {
                if (r.key != kSel) continue;
                g_sel_key = r.key;
                g_sel_copy = r;
                g_sel_kind = (r.state == ap::ST_RESTING) ? 3 : (RowAsksQuestion(r) ? 1 : 2);
                // N6 探针：连详情带「接力简报模式」一起钉住，真窗口里靠点「任务接力」。
                if (getenv("AGENTPING_RELAY")) {
                    g_r31_relay = r.key;
                    g_r31_relay_brief = RelayBriefOf(r, 0);
                }
                break;
            }
        }
        for (int loc = 0; loc < kLocales; loc++) {
            drawPanel(14.0f + loc * kTileGap, kTileY, (float)kPanelW, loc, g_view);
            if (pass == 0) printf("[探针] 屏%d 语%d 内容 %.1fpt / 可视 %.1fpt / 滚动上限 %.1fpt\n",
                                  g_view, loc, g_contentH[g_view],
                                  g_bodyBot[g_view].y - g_bodyTop[g_view].y, g_scrollMax[g_view]);
        }
        if (pass == 0 && getenv("AGENTPING_HITS"))
            for (const auto& hh : g_hits)
                if (hh.act == HIT_HISTORY31)
                    printf("[命中区] 完成记录入口 x %.0f..%.0f y %.0f..%.0f 「%s」｜正文框 %.0f..%.0f\n",
                           hh.x0, hh.x1, hh.y0, hh.y1, hh.label.c_str(),
                           g_bodyTop[g_view].y, g_bodyBot[g_view].y);
        if (pass == 0 && getenv("AGENTPING_HITS")) fflush(stdout);

        ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(win);
    }

    int w, h; glfwGetFramebufferSize(win, &w, &h);
    std::vector<unsigned char> buf((size_t)w * h * 4);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, buf.data());
    { std::ofstream of(out, std::ios::binary);
      const bool opened = of.is_open();
      if (opened) of << "P6\n" << w << "\n" << h << "\n255\n";
      for (int y = h - 1; opened && y >= 0; y--) for (int x = 0; x < w; x++) {
          unsigned char* p = &buf[((size_t)y * w + x) * 4]; of << p[0] << p[1] << p[2]; }
      of.close();
      struct stat st_out;
      if (!opened || ::stat(out, &st_out) != 0 || st_out.st_size <= 0) {
          fprintf(stderr, "[输出] 没写成：%s——本轮不算出图\n", out);
          g_quit.store(true); if (scanner.joinable()) scanner.join(); FT_Done_FreeType(ft);
          return 1;
      } }
    printf("[输出] %s (%dx%d)\n", out, w, h);
    g_quit.store(true);
    if (scanner.joinable()) scanner.join();
    FT_Done_FreeType(ft);
    return 0;
}

// 固定文案参与预烘；会话标题不参与（见 main 里那段注释）。
static void AddChromeText(ImFontGlyphRangesBuilder& rb) {
    for (const auto& s : kStr) for (int loc = 0; loc < kLocales; loc++) rb.AddText(s.t[loc]);
    rb.AddText("·—…$0123456789.,:/ABCDEFGHIJKLMNOPQRSTUVWXYZ ");
}
