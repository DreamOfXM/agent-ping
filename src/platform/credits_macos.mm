#import <Cocoa/Cocoa.h>
#import <ApplicationServices/ApplicationServices.h>

#include "platform/credits.h"
#include <unistd.h>

// 千问办公「积分余额」的 AX 读取（动机见 credits.h 头注释）。
// Electron 的无障碍树默认不建：每次都置 AXManualAccessibility——App 已带树时是幂等空操作，
// 没带时这才建得起来。树里 static text 可能为 0（用户停在无侧栏的页面/树还没长好）：
// 如实返回 false，让卡面走「上次读取」的陈旧口径，不编数。

namespace {

/// 深度优先收 AXStaticText 的 value；上限一扇窗 400 条、最多 3 扇窗，防大树拖死扫描。
///
/// 三道闸必须分开，不能只留文本预算：0.1.12 及以前只有「命中 AXStaticText 才递减」的
/// 文本预算，一旦整棵树里一个静态文本都没有（积分菜单没开、页面还没长好），预算永不
/// 耗尽，递归就一路走到底，把扫描子线程那 512KB 栈撑爆——信号带走整个进程，用户看到
/// 的就是 app 无声退出（崩溃报告 SIGBUS / KERN_PROTECTION_FAILURE at Stack）。
/// 深度闸同时挡住 AX 树里的父子环引用，节点闸挡住异常宽的扇出。
constexpr int kMaxDepth = 48;    // 正常窗口的树远浅于此，超了就是环或病态树
constexpr int kMaxNodes = 4096;  // 单次扫描总节点数上限

void WalkTexts(AXUIElementRef el, NSMutableArray<NSString*>* texts, int* texts_left,
               int* nodes_left, int depth) {
    if (!el || *texts_left <= 0 || *nodes_left <= 0 || depth > kMaxDepth) return;
    (*nodes_left)--;
    CFTypeRef role = nullptr;
    if (AXUIElementCopyAttributeValue(el, kAXRoleAttribute, (CFTypeRef*)&role) == kAXErrorSuccess) {
        NSString* roleNs = (__bridge NSString*)role;
        if ([roleNs isEqualToString:@"AXStaticText"]) {
            CFTypeRef val = nullptr;
            if (AXUIElementCopyAttributeValue(el, kAXValueAttribute, (CFTypeRef*)&val) == kAXErrorSuccess) {
                NSString* s = (__bridge NSString*)val;
                if (s.length) [texts addObject:s];
                if (val) CFRelease(val);
            }
            if (role) CFRelease(role);
            (*texts_left)--;
            return;   // 静态文本没有子节点
        }
        if (role) CFRelease(role);
    }
    CFTypeRef kids = nullptr;
    if (AXUIElementCopyAttributeValue(el, kAXChildrenAttribute, (CFTypeRef*)&kids) == kAXErrorSuccess) {
        NSArray* arr = (__bridge NSArray*)kids;
        for (id k in arr) {
            if (*texts_left <= 0 || *nodes_left <= 0) break;
            WalkTexts((__bridge AXUIElementRef)k, texts, texts_left, nodes_left, depth + 1);
        }
        if (kids) CFRelease(kids);
    }
}

}  // namespace

bool ap_ax_texts(const char* proc_name, const char* bundle_id, char* out, int outlen,
                 int max_texts) {
    @autoreleasepool {
        if (out && outlen > 0) out[0] = 0;
        NSArray<NSRunningApplication*>* apps =
            bundle_id ? [NSRunningApplication runningApplicationsWithBundleIdentifier:@(bundle_id)] : @[];
        NSRunningApplication* app = apps.firstObject;
        if (!app && proc_name) {
            for (NSRunningApplication* ra in [[NSWorkspace sharedWorkspace] runningApplications])
                if ([ra.localizedName isEqualToString:@(proc_name)]) { app = ra; break; }
        }
        if (!app) return false;
        AXUIElementRef ax = AXUIElementCreateApplication(app.processIdentifier);
        if (!ax) return false;
        AXUIElementSetAttributeValue(ax, (__bridge CFStringRef)@"AXManualAccessibility",
                                     kCFBooleanTrue);
        CFTypeRef wins = nullptr;
        bool any = false;
        if (AXUIElementCopyAttributeValue(ax, kAXWindowsAttribute, (CFTypeRef*)&wins) == kAXErrorSuccess) {
            NSMutableArray<NSString*>* texts = [NSMutableArray array];
            int budget = max_texts > 0 && max_texts <= 512 ? max_texts : 512;
            int nodes_left = kMaxNodes;
            int windows = 0;
            for (id w in (__bridge NSArray*)wins) {
                if (windows >= 3 || budget <= 0 || nodes_left <= 0) break;
                WalkTexts((__bridge AXUIElementRef)w, texts, &budget, &nodes_left, 0);
                windows++;
            }
            NSMutableString* joined = [NSMutableString string];
            for (NSString* s in texts) {
                if (joined.length) [joined appendString:@"|"];
                [joined appendString:s];
            }
            if (joined.length > 0 && out && outlen > (int)joined.length + 1) {
                strncpy(out, joined.UTF8String, (size_t)outlen - 1);
                out[outlen - 1] = 0;
                any = true;
            }
            if (wins) CFRelease(wins);
        }
        CFRelease(ax);
        return any;
    }
}

namespace {

NSRunningApplication* FindWorkBuddy() {
    NSRunningApplication* app =
        [NSRunningApplication runningApplicationsWithBundleIdentifier:@"com.tencent.workbuddy.mac"].firstObject;
    if (!app) {
        for (NSRunningApplication* ra in [[NSWorkspace sharedWorkspace] runningApplications])
            if ([ra.localizedName isEqualToString:@"WorkBuddy"]) { app = ra; break; }
    }
    return app;
}

/// 与 ap_ax_texts 同口径收文本：每窗 400 条/3 扇窗、总节点 4096、深度 48。
bool CollectTexts(AXUIElementRef ax, NSMutableArray<NSString*>* texts, int max_texts) {
    CFTypeRef wins = nullptr;
    if (AXUIElementCopyAttributeValue(ax, kAXWindowsAttribute, (CFTypeRef*)&wins) != kAXErrorSuccess ||
        !wins) return false;
    int budget = max_texts > 0 && max_texts <= 512 ? max_texts : 512;
    int nodes_left = kMaxNodes;
    int windows = 0;
    for (id w in (__bridge NSArray*)wins) {
        if (windows >= 3 || budget <= 0 || nodes_left <= 0) break;
        WalkTexts((__bridge AXUIElementRef)w, texts, &budget, &nodes_left, 0);
        windows++;
    }
    CFRelease(wins);
    return texts.count > 0;
}

bool HasPoints(NSArray<NSString*>* texts) {
    for (NSString* s in texts)
        if ([s containsString:@"积分余额"]) return true;
    return false;
}

// 子树特征位：1＝含 AXImage，2＝含 AXGroup。账号按钮的子树里有头像图又有分组；
// 聊天输入框的模型选择器「Select model: …」弹出按钮也带图（AXImage+AXPopUpButton+
// AXStaticText，无 AXGroup，21:31 实测），只认「图 + 组」才能把两者分开。
int SubtreeKinds(AXUIElementRef el, int* nodes_left, int depth) {
    if (!el || *nodes_left <= 0 || depth > kMaxDepth) return 0;
    (*nodes_left)--;
    CFTypeRef kids = nullptr;
    if (AXUIElementCopyAttributeValue(el, kAXChildrenAttribute, (CFTypeRef*)&kids) != kAXErrorSuccess || !kids)
        return 0;
    int flags = 0;
    for (id k in (__bridge NSArray*)kids) {
        if (*nodes_left <= 0) break;
        AXUIElementRef kid = (__bridge AXUIElementRef)k;
        CFTypeRef role = nullptr;
        if (AXUIElementCopyAttributeValue(kid, kAXRoleAttribute, (CFTypeRef*)&role) == kAXErrorSuccess) {
            NSString* r = (__bridge NSString*)role;
            if ([r isEqualToString:@"AXImage"]) flags |= 1;
            else if ([r isEqualToString:@"AXGroup"]) flags |= 2;
            if (role) CFRelease(role);
        }
        if (flags != 3) flags |= SubtreeKinds(kid, nodes_left, depth + 1);
        if (flags == 3) break;
    }
    CFRelease(kids);
    return flags;
}

/// 找账号头像按钮：实测 WorkBuddy 5.13.2 里它的子树＝AXGroup×2+AXImage+AXPopUpButton+
/// AXStaticText；模型选择器也带图但没有 AXGroup。收集最多 2 个命中：>1 个视为有歧义
/// 不按（宁缺勿错）。
void FindAccountPopups(AXUIElementRef el, AXUIElementRef out[2], int* count, int* nodes_left,
                       int* popups_left, int depth) {
    if (!el || *count >= 2 || *nodes_left <= 0 || depth > kMaxDepth) return;
    (*nodes_left)--;
    CFTypeRef kids = nullptr;
    if (AXUIElementCopyAttributeValue(el, kAXChildrenAttribute, (CFTypeRef*)&kids) != kAXErrorSuccess || !kids)
        return;
    for (id k in (__bridge NSArray*)kids) {
        if (*count >= 2 || *nodes_left <= 0) break;
        AXUIElementRef kid = (__bridge AXUIElementRef)k;
        CFTypeRef role = nullptr;
        bool is_popup = false;
        if (AXUIElementCopyAttributeValue(kid, kAXRoleAttribute, (CFTypeRef*)&role) == kAXErrorSuccess) {
            is_popup = [(__bridge NSString*)role isEqualToString:@"AXPopUpButton"];
            if (role) CFRelease(role);
        }
        if (is_popup) {
            if (*popups_left <= 0) break;
            (*popups_left)--;
            int kind_budget = 128;
            if ((SubtreeKinds(kid, &kind_budget, 0) & 3) == 3) {
                out[(*count)++] = (AXUIElementRef)CFRetain(kid);
                continue;
            }
        }
        FindAccountPopups(kid, out, count, nodes_left, popups_left, depth + 1);
    }
    CFRelease(kids);
}

AXUIElementRef CopyAccountPopup(AXUIElementRef ax) {
    int nodes_left = kMaxNodes;
    AXUIElementRef hits[2] = {nullptr, nullptr};
    int count = 0;
    CFTypeRef wins = nullptr;
    if (AXUIElementCopyAttributeValue(ax, kAXWindowsAttribute, (CFTypeRef*)&wins) == kAXErrorSuccess && wins) {
        int windows = 0;
        for (id w in (__bridge NSArray*)wins) {
            if (windows >= 3 || nodes_left <= 0 || count > 0) break;
            int popups_left = 64;
            FindAccountPopups((__bridge AXUIElementRef)w, hits, &count, &nodes_left, &popups_left, 0);
            windows++;
        }
        CFRelease(wins);
    }
    if (count > 1) {
        for (int i = 0; i < count; i++)
            if (hits[i]) CFRelease(hits[i]);
        return nullptr;
    }
    return hits[0];
}

/// 实时前台 pid（NSWorkspace.frontmostApplication 在扫描线程上是旧缓存，见
/// google_desktop_macos.mm 的同名注释）。取不到返回 0。
pid_t FrontPid() {
    pid_t pid = 0;
    AXUIElementRef sys = AXUIElementCreateSystemWide();
    if (!sys) return 0;
    CFTypeRef fapp = nullptr;
    if (AXUIElementCopyAttributeValue(sys, kAXFocusedApplicationAttribute, &fapp) == kAXErrorSuccess && fapp) {
        if (AXUIElementGetPid((AXUIElementRef)fapp, &pid) != kAXErrorSuccess) pid = 0;
        CFRelease(fapp);
    }
    CFRelease(sys);
    return pid;
}

// 「用户此刻在操作」的判据：只认按键、按下鼠标键、滚轮。
// 不能用 kCGAnyInputEventType——它把纯鼠标移动也算进来，而鼠标会自己抖：
// 2026-12-19 实测这个值长期停在 0.00x 秒，按菜单的空闲守卫于是永远过不了，
// 积分余额一小时都刷不新。
double SecondsSinceHumanInput() {
    const CGEventSourceStateID st = kCGEventSourceStateCombinedSessionState;
    const CGEventType kinds[] = { kCGEventKeyDown, kCGEventLeftMouseDown, kCGEventRightMouseDown,
                                  kCGEventOtherMouseDown, kCGEventScrollWheel };
    double least = 1e18;
    for (CGEventType k : kinds) {
        const double s = CGEventSourceSecondsSinceLastEventType(st, k);
        if (s < least) least = s;
    }
    return least;
}

}  // namespace

bool ap_ax_workbuddy_points(bool allow_open, bool* opened, char* out, int outlen,
                            int max_texts) {
    @autoreleasepool {
        if (opened) *opened = false;
        if (out && outlen > 0) out[0] = 0;
        if (!AXIsProcessTrusted()) return false;
        NSRunningApplication* app = FindWorkBuddy();
        if (!app) return false;
        const pid_t pid = app.processIdentifier;
        AXUIElementRef ax = AXUIElementCreateApplication(pid);
        if (!ax) return false;
        AXUIElementSetAttributeValue(ax, (__bridge CFStringRef)@"AXManualAccessibility", kCFBooleanTrue);

        NSMutableArray<NSString*>* draft = [NSMutableArray array];
        CollectTexts(ax, draft, max_texts);
        bool has_points = HasPoints(draft);
        bool touched = false;
        NSArray<NSString*>* chosen = draft;

        if (!has_points && allow_open) {
            pid_t front_pid = FrontPid();
            NSRunningApplication* front =
                front_pid > 0 ? [NSRunningApplication runningApplicationWithProcessIdentifier:front_pid] : nil;
            if (!front) {
                // AX 的 focused application 偶尔给 0（21:30 实测一次）；退回 NSWorkspace。
                front = NSWorkspace.sharedWorkspace.frontmostApplication;
                front_pid = front ? front.processIdentifier : 0;
            }
            const bool wb_front = front_pid == pid ||
                (front && [[front bundleIdentifier] isEqualToString:@"com.tencent.workbuddy.mac"]);
            // 守卫：5 秒内没敲过键、没按过鼠标、没滚过轮才动手（别在用户操作中间抢键盘）；
            // 鼠标自己抖不算操作。WorkBuddy 在前台也不碰——那时菜单是用户在用。
            if (front && !wb_front && SecondsSinceHumanInput() >= 5.0) {
                AXUIElementRef button = CopyAccountPopup(ax);
                if (button) {
                    const bool pressed = AXUIElementPerformAction(button, CFSTR("AXPress")) == kAXErrorSuccess;
                    CFRelease(button);
                    if (pressed) {
                        touched = true;
                        // 等菜单长出来（实测 <0.5s；最多 10×150ms）。
                        for (int t = 0; t < 10 && !has_points; t++) {
                            usleep(150000);
                            [draft removeAllObjects];
                            CollectTexts(ax, draft, max_texts);
                            has_points = HasPoints(draft);
                        }
                        // 菜单开着的这份快照就是要给调用方的读数（关掉后文本就没了）。
                        chosen = [NSArray arrayWithArray:draft];
                        // 关掉自己开的菜单：再按一次，扫文本确认「积分余额」消失；最多 3 次。
                        bool closed = false;
                        for (int k = 0; k < 3 && !closed; k++) {
                            AXUIElementRef again = CopyAccountPopup(ax);
                            if (!again) break;
                            AXUIElementPerformAction(again, CFSTR("AXPress"));
                            CFRelease(again);
                            for (int t = 0; t < 4; t++) {
                                usleep(120000);
                                NSMutableArray<NSString*>* check = [NSMutableArray array];
                                CollectTexts(ax, check, max_texts);
                                if (!HasPoints(check)) { closed = true; break; }
                            }
                        }
                        // 还前台：AXPress 可能把 WorkBuddy 顶成前台；只有此刻前台仍是
                        // WorkBuddy、原来那家还活着时才还（用户自己切走了就别再抢回来）。
                        const pid_t now_pid = FrontPid();
                        if (now_pid == pid && !front.terminated) {
                            NSURL* url = front.bundleURL;
                            if (url) {
                                NSWorkspaceOpenConfiguration* cfg = [NSWorkspaceOpenConfiguration configuration];
                                cfg.activates = YES;
                                cfg.createsNewApplicationInstance = NO;
                                cfg.addsToRecentItems = NO;
                                cfg.promptsUserIfNeeded = NO;
                                [[NSWorkspace sharedWorkspace] openApplicationAtURL:url configuration:cfg
                                                                   completionHandler:^(NSRunningApplication* a, NSError* e) {
                                                                       (void)a; (void)e;
                                                                   }];
                                usleep(300000);
                            }
                        }
                    }
                }
            }
        }

        NSMutableString* joined = [NSMutableString string];
        auto append_all = [&](NSArray<NSString*>* list) {
            [joined setString:@""];
            for (NSString* s in list) {
                if (joined.length) [joined appendString:@"|"];
                [joined appendString:s];
            }
        };
        append_all(chosen);
        bool any = false;
        if (joined.length > 0 && out && outlen > 1) {
            if (joined.length > (NSUInteger)(outlen - 1)) {
                // 整窗文字超过调用方缓冲时，只留调用方要挑的那几格（积分余额/套餐 及其
                // 后一格），别让截断把菜单读数切掉。
                NSMutableArray<NSString*>* keep = [NSMutableArray array];
                for (NSUInteger i = 0; i < chosen.count; i++) {
                    NSString* s = chosen[i];
                    if ([s containsString:@"积分余额"] || [s isEqualToString:@"套餐"]) {
                        [keep addObject:s];
                        if (i + 1 < chosen.count) [keep addObject:chosen[i + 1]];
                    }
                }
                append_all(keep);
            }
            const char* utf8 = joined.UTF8String;
            if (utf8) {
                strncpy(out, utf8, (size_t)outlen - 1);
                out[outlen - 1] = 0;
                any = true;
            }
        }
        if (opened) *opened = touched;
        CFRelease(ax);
        return any;
    }
}
