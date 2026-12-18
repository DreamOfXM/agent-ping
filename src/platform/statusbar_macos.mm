// macOS 状态项。core 只认 statusbar.h 的 C 接口，Cocoa 头不外泄。
#include "statusbar.h"

#include <cstdio>

#import <AppKit/AppKit.h>
#import <Foundation/Foundation.h>
#import <ApplicationServices/ApplicationServices.h>   // CGWindowListCopyWindowInfo

@interface SBController : NSObject {
    NSStatusItem* _item;
    NSMenu* _menu;
    sb_click_fn _onClick;
    void* _ud;
}
- (instancetype)initWithIcon:(NSString*)path
                     tooltip:(NSString*)tip
                    showHide:(NSString*)showHideLabel
                        quit:(NSString*)quitLabel
                       click:(sb_click_fn)click
                        user:(void*)ud;
- (void)setLabel:(NSString*)text;
- (void)setTooltip:(NSString*)text;
- (void)ensureVisible;
- (int)capture:(NSString*)path;
- (void)readback:(const char*)why;
@end

@implementation SBController

- (instancetype)initWithIcon:(NSString*)path
                     tooltip:(NSString*)tip
                    showHide:(NSString*)showHideLabel
                        quit:(NSString*)quitLabel
                       click:(sb_click_fn)click
                        user:(void*)ud {
    self = [super init];
    if (!self) return nil;
    _onClick = click;
    _ud = ud;

    NSImage* img = path ? [[NSImage alloc] initWithContentsOfFile:path] : nil;
    if (img) {
        img.size = NSMakeSize(18, 18);   // 36px rep 配 18pt：Retina 不糊
        [img setTemplate:YES];           // 状态项要单色轮廓；`template` 在 C++ 里是关键字
    } else {
        img = [NSImage imageWithSystemSymbolName:@"sparkles" accessibilityDescription:@"Agent Ping"];
    }

    _item = [NSStatusBar.systemStatusBar statusItemWithLength:NSVariableStatusItemLength];
    _item.button.image = img;
    _item.button.imagePosition = NSImageLeft;
    _item.button.target = self;
    _item.button.action = @selector(clicked:);
    [_item.button sendActionOn:(NSEventMaskLeftMouseUp | NSEventMaskRightMouseUp)];
    if (tip.length) _item.button.toolTip = tip;
    // 初始标题就摆成 setLabel:@"") 的那个形状，否则第一帧会报一条「数字变了」——
    // 那条其实是「从空串变成空串」，读日志的人会当成丢了数。
    _item.button.title = @"  ";

    // 不给 _item.menu：一给，左键也被系统吃掉去弹菜单，click 回调就再也不触发。
    _menu = [[NSMenu alloc] init];
    if (showHideLabel.length) {
        NSMenuItem* toggle = [[NSMenuItem alloc] initWithTitle:showHideLabel
                                                        action:@selector(showHide:)
                                                 keyEquivalent:@""];
        toggle.target = self;
        [_menu addItem:toggle];
    }
    if (quitLabel.length) {
        NSMenuItem* quit = [[NSMenuItem alloc] initWithTitle:quitLabel
                                                      action:@selector(quitApp:)
                                               keyEquivalent:@""];
        quit.target = self;
        [_menu addItem:quit];
    }
    return self;
}

- (void)setLabel:(NSString*)text {
    NSString* old = _item.button.title;
    NSString* want = text.length ? [@" " stringByAppendingString:text] : @"  ";
    if ([old isEqual:want]) return;
    _item.button.title = want;
    [self readback:"数字变了"];
}

- (void)setTooltip:(NSString*)text {
    NSString* old = _item.button.toolTip ?: @"";
    if ([old isEqual:text]) return;
    _item.button.toolTip = text.length ? text : nil;
    [self readback:"悬停说明变了"];
}

/// 把「系统那一侧现在到底挂着什么」读回来打一行。为什么必须读而不是直接打我们传进去的串：
/// 状态项在菜单栏里，命令行截屏在这台机器上只会得到纯黑（没有屏幕录制授权），肉眼看不到，
/// 于是「数字改了」和「我以为改了」在日志里长一样。这里取的是 NSStatusBarButton 自己的
/// title/toolTip——setter 没生效就是空，报不出来。
- (void)readback:(const char*)why {
    NSString* t = _item.button.title ?: @"";
    NSString* tip = _item.button.toolTip ?: @"";
    // 菜单那两项也从 NSMenu 自己身上读：六语接上之后，「把文案传进去」和「系统真挂上了」
    // 是两件事——只打传入串的话，标题没生效照样能报出一句本地化。
    NSString* m1 = _menu && _menu.numberOfItems > 0 ? [_menu itemAtIndex:0].title : @"";
    NSString* m2 = _menu && _menu.numberOfItems > 1 ? [_menu itemAtIndex:1].title : @"";
    NSWindow* window = _item.button.window;
    NSRect frame = window ? [window convertRectToScreen:[_item.button convertRect:_item.button.bounds toView:nil]] : NSZeroRect;
    fprintf(stderr, "[状态项] %s：标题＝「%s」｜悬停＝「%s」｜菜单＝「%s」「%s」｜visible=%d window=%d frame=%.0f,%.0f %.0fx%.0f\n", why,
            t.UTF8String, tip.UTF8String, m1.UTF8String, m2.UTF8String,
            _item.isVisible, window.isVisible, frame.origin.x, frame.origin.y,
            frame.size.width, frame.size.height);
    fflush(stderr);
}

/// 把按钮自己画进 PNG：cacheDisplay 走的是系统那一套排版（模板图染色 + 标题字距），
/// 不是我们照着重画的示意图。背景是透明菜单条材质，拍出来带 alpha，读图时要垫一层深色。
- (int)capture:(NSString*)path {
    NSRect b = _item.button.bounds;
    if (b.size.width <= 0 || b.size.height <= 0) return 1;
    NSBitmapImageRep* rep = [_item.button bitmapImageRepForCachingDisplayInRect:b];
    [_item.button cacheDisplayInRect:b toBitmapImageRep:rep];
    NSData* png = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    if (!png) return 2;
    if (![png writeToFile:path atomically:YES]) return 3;
    fprintf(stderr, "[状态项] 实拍 %s %ldx%ld 像素（按钮自绘，含系统模板图染色）\n",
            path.UTF8String, (long)rep.pixelsWide, (long)rep.pixelsHigh);
    fflush(stderr);
    return 0;
}

- (void)clicked:(id)sender {
    NSEvent* e = NSApp.currentEvent;
    BOOL right = (e.type == NSEventTypeRightMouseUp) ||
                 (e.type == NSEventTypeLeftMouseUp && (e.modifierFlags & NSEventModifierFlagControl));
    if (right) {
        NSPoint p = NSMakePoint(-10, _item.button.bounds.size.height);
        [_menu popUpMenuPositioningItem:nil atLocation:p inView:_item.button];
        return;
    }
    if (_onClick) _onClick(_ud);
}

- (void)ensureVisible {
    if (!_item.isVisible) {
        _item.visible = YES;
        [self readback:"恢复隐藏状态项"];
        return;
    }
    // 另一种「看不见」，也是 12-18 用户实拍那次的形状：item 自己说 visible=YES，按钮窗口却
    // 停在所有屏幕之外。可见位不撒谎，就直接量窗口在不在某块屏上；不在就把 item 摘下来
    // 再挂回去，逼系统重摆一次——不然只有重启才回来。
    NSWindow* window = _item.button.window;
    if (!window) return;
    const NSRect f = [window convertRectToScreen:
                        NSMakeRect(0, 0, window.frame.size.width, window.frame.size.height)];
    // 还没摆过位置的那一瞬，窗口是个零高度的空壳（实测 27x0）。这不是「出屏」，这时候摘挂
    // 只会把正常流程打断；等它拿到真实尺寸再判。
    if (f.size.width < 1.0 || f.size.height < 1.0) return;
    // 两个轴都要落在屏内：只看横向的话，y 掉进屏幕上方那条缝（实测 834,1080 挂在 1920x1080
    // 之上）会被判成正常，而那正是用户看到「图标没了」时窗口真正待的地方。
    for (NSScreen* s in [NSScreen screens])
        if (NSIntersectionRect(s.frame, f).size.width > 1.0 &&
            NSIntersectionRect(s.frame, f).size.height > 1.0) return;
    // 但「不在屏上」有一种是系统故意的：菜单栏收起时（自动隐藏，或主屏正在放全屏 App），
    // 状态项本来就被停在顶边之外，等指针靠过去才滑下来。这时候摘挂不是修复，是跟系统抢方向盘，
    // 每 5 秒一次能把菜单栏抖出闪。判据用主屏那条菜单栏留白：frame 顶比 visibleFrame 顶高出
    // 一截，说明菜单栏此刻是占位的，图标却不在任何屏上——那才是真丢了。
    NSScreen* main = NSScreen.screens.firstObject;
    if (!main || main.frame.size.height - main.visibleFrame.size.height < 8.0) return;
    static CFAbsoluteTime reseat_at = 0;
    const CFAbsoluteTime now = CFAbsoluteTimeGetCurrent();
    if (now - reseat_at < 5.0) return;
    reseat_at = now;
    // 出屏的那一帧必须在摘挂之前打：挂回去之后窗口先落回默认位（0,-12），读回来的是那个
    // 过渡值，看着就像「重摆没生效」。真正要核对的是触发时的落点和当时的屏幕表。
    NSMutableString* scr = [NSMutableString string];
    for (NSScreen* s in [NSScreen screens])
        [scr appendFormat:@"%.0f,%.0f+%.0fx%.0f ", s.frame.origin.x, s.frame.origin.y,
                          s.frame.size.width, s.frame.size.height];
    fprintf(stderr, "[状态项] 出屏：窗口在 %.0f,%.0f %.0fx%.0f｜屏幕 %ld 块：[%s]｜下一轮重摆\n",
            f.origin.x, f.origin.y, f.size.width, f.size.height,
            (long)[[NSScreen screens] count], scr.UTF8String);
    fflush(stderr);
    _item.visible = NO;
    _item.visible = YES;
    [self readback:"重摆后（过渡帧，落点看下一行巡检）"];
}

- (void)showHide:(id)sender { if (_onClick) _onClick(_ud); }
- (void)quitApp:(id)sender { exit(0); }

@end

static SBController* g_ctl = nil;

int sb_show(const char* icon_path, const char* tooltip, const char* show_hide_label,
            const char* quit_label, sb_click_fn on_click, void* ud) {
    @autoreleasepool {
        // 挂上状态项＝这个 App 的入口在菜单栏，不在 Dock。GLFW 建窗口时把进程注册成了
        // Regular（实测 lsappinfo type="Foreground" 且启动后抢在前台），而 Info.plist 里的
        // LSUIElement 只在走 LaunchServices（open / 双击）时才生效——从命令行直接 exec 二进制
        // 会被忽略。所以这里当场翻成 Accessory：无 Dock 图标、不抢前台，Swift 侧同一档。
        if (NSApp) [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
        NSString* path = icon_path ? [NSString stringWithUTF8String:icon_path] : nil;
        NSString* tip = tooltip ? [NSString stringWithUTF8String:tooltip] : @"";
        NSString* sh = show_hide_label ? [NSString stringWithUTF8String:show_hide_label] : @"";
        NSString* quit = quit_label ? [NSString stringWithUTF8String:quit_label] : @"";
        g_ctl = [[SBController alloc] initWithIcon:path tooltip:tip showHide:sh quit:quit
                                             click:on_click user:ud];
        if (!g_ctl) return 1;
        [g_ctl setLabel:@""];
        [g_ctl readback:"挂上状态项"];
        fprintf(stderr, "[状态项] 策略＝%d（0 常驻 Dock／1 只在菜单栏）\n",
                NSApp ? (int)NSApp.activationPolicy : -1);
        fflush(stderr);
        return 0;
    }
}

void sb_set_label(const char* utf8) {
    if (!g_ctl) return;
    @autoreleasepool {
        // 每 3 秒一轮都会走到这里：只有真变了才读回来打日志，不然重扫会把日志刷满。
        [g_ctl setLabel:utf8 ? [NSString stringWithUTF8String:utf8] : @""];
    }
}

void sb_set_tooltip(const char* utf8) {
    if (!g_ctl) return;
    @autoreleasepool {
        [g_ctl setTooltip:utf8 ? [NSString stringWithUTF8String:utf8] : @""];
    }
}

void sb_pump(void) {
    if (!g_ctl) return;
    static CFAbsoluteTime checked_at = 0;
    const CFAbsoluteTime now = CFAbsoluteTimeGetCurrent();
    if (now - checked_at < 1.0) return;
    checked_at = now;
    @autoreleasepool {
        [g_ctl ensureVisible];
        // AGENTPING_SB_TRACE=1：每 5 秒把系统那一侧的可见位与窗口落点读回来一次。「图标
        // 看不见」这种事只在跑够久之后才现形，只在文案变化时打印就永远看不到它。
        static CFAbsoluteTime traced_at = 0;
        if (getenv("AGENTPING_SB_TRACE") && now - traced_at >= 5.0) {
            traced_at = now;
            [g_ctl readback:"巡检"];
        }
    }
}

int sb_capture(const char* png_path) {
    if (!g_ctl || !png_path) return 1;
    @autoreleasepool { return [g_ctl capture:[NSString stringWithUTF8String:png_path]]; }
}

int sb_float_window(int shadow) {
    @autoreleasepool {
        int n = 0;
        for (NSWindow* w in [NSApp windows]) {
            // 实测面板那块是 GLFWWindow、styleMask=0x4（GLFW 的"无边框"是留着位再藏标题栏，
            // 不是 NSWindowStyleMaskBorderless=0），所以按类名认，不按 styleMask。
            if (![NSStringFromClass([w class]) hasPrefix:@"GLFW"]) continue;
            [w setHasShadow:shadow ? YES : NO];
            [w setOpaque:NO];
            [w setBackgroundColor:[NSColor clearColor]];
            NSRect f = w.frame;
            // isVisible 只说明"被排上过屏"，不代表没被别的窗口盖住。occlusionState 又分不清
            // "被挡住"和"accessory 应用不跟踪"，所以直接查系统的在屏窗口表（这条不需要
            // 「屏幕录制」授权，能拿到 windowNumber/layer/alpha/是否 onscreen）。
            bool onscreen = false; int layer = -1; double wa = 0;
            if (CFArrayRef list = CGWindowListCopyWindowInfo(kCGWindowListOptionAll, kCGNullWindowID)) {
                for (CFIndex i = 0; i < CFArrayGetCount(list); i++) {
                    CFDictionaryRef d = (CFDictionaryRef)CFArrayGetValueAtIndex(list, i);
                    int num = 0;
                    CFNumberRef n = (CFNumberRef)CFDictionaryGetValue(d, kCGWindowNumber);
                    if (n) CFNumberGetValue(n, kCFNumberSInt32Type, &num);
                    if (num != w.windowNumber) continue;
                    CFBooleanRef on = (CFBooleanRef)CFDictionaryGetValue(d, kCGWindowIsOnscreen);
                    onscreen = (on == kCFBooleanTrue);
                    CFNumberRef ln = (CFNumberRef)CFDictionaryGetValue(d, kCGWindowLayer);
                    if (ln) CFNumberGetValue(ln, kCFNumberSInt32Type, &layer);
                    CFNumberRef al = (CFNumberRef)CFDictionaryGetValue(d, kCGWindowAlpha);
                    if (al) CFNumberGetValue(al, kCFNumberDoubleType, &wa);
                    break;
                }
                CFRelease(list);
            }
            printf("[浮层] %s frame=(%.0f,%.0f) %.0fx%.0f opaque=%d shadow=%d visible=%d "
                   "occlusion=0x%lx｜系统窗口表：在屏=%d layer=%d alpha=%.2f\n",
                   [[w className] UTF8String], f.origin.x, f.origin.y, f.size.width, f.size.height,
                   w.isOpaque, w.hasShadow, w.isVisible, (unsigned long)w.occlusionState,
                   onscreen, layer, wa);
            fflush(stdout);
            n++;
        }
        // 一个都没匹配上时必须出声并摊开每个窗口：否则「浮层没生效」和「没找到窗口」在日志里长一样。
        if (n == 0) {
            printf("[浮层] NSApp 里 %ld 个窗口，没有 GLFWWindow —— 面板不是这条路径建的：\n",
                   (long)[[NSApp windows] count]);
            for (NSWindow* w in [NSApp windows]) {
                NSRect f = w.frame;
                printf("        %s styleMask=0x%lx frame=(%.0f,%.0f) %.0fx%.0f visible=%d\n",
                       [[w className] UTF8String], (unsigned long)w.styleMask,
                       f.origin.x, f.origin.y, f.size.width, f.size.height, w.isVisible);
            }
        }
        fflush(stdout);
        return n;
    }
}

// 右缘手柄的「真穿透」裁判。core 报上来的点是 glfw 那套（y 向下、主屏左上为原点），
// AppKit 的屏幕坐标是 y 向上、主屏左下为原点，先翻一次。然后从最前面那块往下问：
// 落在我们窗口上、而它此刻正 ignoresMouseEvents，就往下一层继续问——穿透态下
// 系统本来就会把点击交给底下那家，问到的第一个「会收点击的窗口」才是真落点。
int sb_hit_test(double x, double y) {
    @autoreleasepool {
        NSScreen* primary = NSScreen.screens.firstObject;
        if (!primary) return -1;
        const NSRect pf = primary.frame;
        const NSPoint p = NSMakePoint(x, pf.origin.y + pf.size.height - y);
        NSInteger below = 0;
        for (int step = 0; step < 64; step++) {
            const NSInteger num = [NSWindow windowNumberAtPoint:p belowWindowWithWindowNumber:below];
            if (num <= 0) return 0;   // 底下没有窗口了（桌面）
            NSWindow* mine = nil;
            for (NSWindow* w in [NSApp windows])
                if (w.windowNumber == num) { mine = w; break; }
            if (mine && mine.ignoresMouseEvents) {   // 自己的穿透窗口：跳过它继续往下
                below = num;
                continue;
            }
            return mine ? 1 : 2;
        }
        return -1;
    }
}
