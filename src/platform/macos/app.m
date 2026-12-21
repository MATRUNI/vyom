#import "internal.h"
#include <sys/stat.h>
#import <CommonCrypto/CommonDigest.h>
#include "bridge.h"
#include "memi.h"

NSWindow *g_active_window = nil;
WKWebView *g_active_webview = nil;

// -----------------------------------------------------------------------------
// 1. CUSTOM URI SCHEME HANDLER (app://localhost/ -> ./dist/)
// -----------------------------------------------------------------------------
@interface VyomSchemeHandler : NSObject <WKURLSchemeHandler>
@property (nonatomic, copy) NSString *rootDir;
@end

@implementation VyomSchemeHandler

- (instancetype)initWithRootDir:(NSString *)dir {
    self = [super init];
    if (self) {
        _rootDir = [dir copy];
    }
    return self;
}

- (void)webView:(WKWebView *)webView startURLSchemeTask:(id<WKURLSchemeTask>)urlSchemeTask {
    (void)webView;
    NSURL *url = urlSchemeTask.request.URL;
    NSString *path = url.path;

    if (!path || [path isEqualToString:@"/"] || [path length] == 0) {
        path = @"/index.html";
    }

    NSString *fullPath = [self.rootDir stringByAppendingPathComponent:path];
    NSData *data = [NSData dataWithContentsOfFile:fullPath];

    // Fallback to index.html for SPA routing
    if (!data) {
        fullPath = [self.rootDir stringByAppendingPathComponent:@"index.html"];
        data = [NSData dataWithContentsOfFile:fullPath];
    }

    if (!data) {
        NSError *err = [NSError errorWithDomain:NSURLErrorDomain code:NSURLErrorResourceUnavailable userInfo:nil];
        [urlSchemeTask didFailWithError:err];
        return;
    }

    const char *mime = get_memi_type([fullPath UTF8String]);
    NSString *mimeStr = [NSString stringWithUTF8String:mime];

    NSHTTPURLResponse *response = [[NSHTTPURLResponse alloc] initWithURL:url
                                                              statusCode:200
                                                             HTTPVersion:@"HTTP/1.1"
                                                            headerFields:@{
                                                                @"Content-Type": mimeStr,
                                                                @"Access-Control-Allow-Origin": @"*",
                                                                @"Content-Length": [NSString stringWithFormat:@"%lu", (unsigned long)[data length]]
                                                            }];

    [urlSchemeTask didReceiveResponse:response];
    [urlSchemeTask didReceiveData:data];
    [urlSchemeTask didFinish];
}

- (void)webView:(WKWebView *)webView stopURLSchemeTask:(id<WKURLSchemeTask>)urlSchemeTask {
    (void)webView;
    (void)urlSchemeTask;
}

@end

// -----------------------------------------------------------------------------
// 2. WINDOW DELEGATE & APPLICATION LIFECYCLE
// -----------------------------------------------------------------------------
@interface VyomAppDelegate : NSObject <NSApplicationDelegate, NSWindowDelegate, WKNavigationDelegate, WKUIDelegate>
@property (nonatomic, assign) const app_config_t *config;
@end

@implementation VyomAppDelegate

- (void)applicationDidFinishLaunching:(NSNotification *)notification {
    (void)notification;
    [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
    NSImage *appIcon = [[NSImage alloc] initWithContentsOfFile:@"assets/icon.png"];
    if (appIcon) [NSApp setApplicationIconImage:appIcon];

    NSMenu *menubar = [[NSMenu alloc] init];
    NSMenuItem *appMenuItem = [[NSMenuItem alloc] init];
    [menubar addItem:appMenuItem];
    [NSApp setMainMenu:menubar];

    NSMenu *appMenu = [[NSMenu alloc] init];
    NSString *appName = [[NSProcessInfo processInfo] processName];
    NSString *quitTitle = [NSString stringWithFormat:@"Quit %@", appName];
    NSMenuItem *quitMenuItem = [[NSMenuItem alloc] initWithTitle:quitTitle
                                                          action:@selector(terminate:)
                                                   keyEquivalent:@"q"];
    [appMenu addItem:quitMenuItem];
    [appMenuItem setSubmenu:appMenu];

    NSWindowStyleMask styleMask = NSWindowStyleMaskTitled |
                                  NSWindowStyleMaskClosable |
                                  NSWindowStyleMaskMiniaturizable;

    if (self.config->window->resizable) {
        styleMask |= NSWindowStyleMaskResizable;
    }
    if (!self.config->window->decorations) {
        styleMask |= NSWindowStyleMaskFullSizeContentView;
    }

    CGFloat w = self.config->window->width > 0 ? self.config->window->width : 1000;
    CGFloat h = self.config->window->height > 0 ? self.config->window->height : 700;
    NSRect frame = NSMakeRect(0, 0, w, h);

    NSWindow *window = [[NSWindow alloc] initWithContentRect:frame
                                                   styleMask:styleMask
                                                     backing:NSBackingStoreBuffered
                                                       defer:NO];

    g_active_window = window;
    window.delegate = self;
    const char *title_src = (self.config->window->title)
                            ? self.config->window->title
                            : (self.config->app_name ? self.config->app_name : "Vyom");
    window.title = [NSString stringWithUTF8String:title_src];

    if (!self.config->window->decorations) {
        window.titlebarAppearsTransparent = YES;
        window.titleVisibility = NSWindowTitleHidden;
    }

    if (self.config->window->min_width > 0 && self.config->window->min_height > 0) {
        window.minSize = NSMakeSize(self.config->window->min_width, self.config->window->min_height);
    }

    if (self.config->window->max_width > 0 && self.config->window->max_height > 0) {
        window.maxSize = NSMakeSize(self.config->window->max_width, self.config->window->max_height);
    }

    if(self.config->window->center_window)
        [window center];

    WKWebViewConfiguration *webConfig = [[WKWebViewConfiguration alloc] init];
    if (@available(macOS 14.0, *)) {
        const char *appId = (self.config->app_id && *self.config->app_id) ? self.config->app_id : "com.vyom.app";
        unsigned char hash[CC_SHA256_DIGEST_LENGTH];
        CC_SHA256(appId, (CC_LONG)strlen(appId), hash);
        hash[6] = (hash[6] & 0x0F) | 0x40; // UUID v4/deterministic version bits
        hash[8] = (hash[8] & 0x3F) | 0x80; // RFC 4122 variant
        NSUUID *storeId = [[NSUUID alloc] initWithUUIDBytes:hash];
        webConfig.websiteDataStore = [WKWebsiteDataStore dataStoreForIdentifier:storeId];
    }
    NSString *distRoot = [NSString stringWithUTF8String:(self.config->dist_dir && *self.config->dist_dir) ? self.config->dist_dir : "./dist"];
    VyomSchemeHandler *schemeHandler = [[VyomSchemeHandler alloc] initWithRootDir:distRoot];
    [webConfig setURLSchemeHandler:schemeHandler forURLScheme:@"app"];

    macos_ipc_init(webConfig.userContentController);

    NSString *bridgeSource = [NSString stringWithUTF8String:bridge_js];
    WKUserScript *script = [[WKUserScript alloc] initWithSource:bridgeSource
                                                  injectionTime:WKUserScriptInjectionTimeAtDocumentStart
                                               forMainFrameOnly:NO];
    [webConfig.userContentController addUserScript:script];
    webConfig.defaultWebpagePreferences.allowsContentJavaScript = self.config->webview->javascript_enabled;
    webConfig.preferences.javaScriptCanOpenWindowsAutomatically = self.config->webview->javascript_can_open_windows;

    if (self.config->webview->startup_script) {
        NSString *src = [NSString stringWithUTF8String:self.config->webview->startup_script];
        WKUserScript *userScript = [[WKUserScript alloc] initWithSource:src
                                                        injectionTime:WKUserScriptInjectionTimeAtDocumentStart
                                                    forMainFrameOnly:NO];
        [webConfig.userContentController addUserScript:userScript];
    }

    if (self.config->webview->custom_css) {
        NSString *css = [NSString stringWithUTF8String:self.config->webview->custom_css];
        NSString *cssJs = [NSString stringWithFormat:
            @"window.addEventListener('DOMContentLoaded', () => {"
            "  const s = document.createElement('style');"
            "  s.textContent = `%@`;"
            "  (document.head || document.documentElement).appendChild(s);"
            "});", css];
        WKUserScript *cssScript = [[WKUserScript alloc] initWithSource:cssJs
                                                        injectionTime:WKUserScriptInjectionTimeAtDocumentStart
                                                    forMainFrameOnly:NO];
        [webConfig.userContentController addUserScript:cssScript];
    }
    if (self.config->webview->developer_extras) {
        [webConfig.preferences setValue:@YES forKey:@"developerExtrasEnabled"];
    }

    WKWebView *webView = [[WKWebView alloc] initWithFrame:window.contentView.bounds configuration:webConfig];
    g_active_webview = webView;
    webView.navigationDelegate = self;
    webView.UIDelegate = self;
    if (self.config->webview->user_agent) {
        webView.customUserAgent = [NSString stringWithUTF8String:self.config->webview->user_agent];
    }
    webView.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    [window.contentView addSubview:webView];

    NSURL *url = [NSURL URLWithString:[NSString stringWithUTF8String:self.config->webview->url ? self.config->webview->url : "app://localhost/"]];
    [webView loadRequest:[NSURLRequest requestWithURL:url]];

    [window makeKeyAndOrderFront:nil];
    if (self.config->window->fullscreen) {
        [window toggleFullScreen:nil];
    } else if (self.config->window->maximized) {
        [window zoom:nil];
    }
    [NSApp activateIgnoringOtherApps:YES];
}

- (BOOL)isExternalURL:(NSURL *)url {
    if (!url) return NO;
    NSString *s = url.absoluteString;
    if (!s) return NO;
    if ([s hasPrefix:@"app://"]) return NO;
    if ([s hasPrefix:@"http://localhost"] || [s hasPrefix:@"http://127.0.0.1"]) return NO;
    return [s hasPrefix:@"https://"] || [s hasPrefix:@"http://"] || [s hasPrefix:@"mailto:"];
}

- (void)webView:(WKWebView *)webView decidePolicyForNavigationAction:(WKNavigationAction *)navigationAction decisionHandler:(void (^)(WKNavigationActionPolicy))decisionHandler {
    (void)webView;
    NSURL *url = navigationAction.request.URL;
    if ([self isExternalURL:url]) {
        [[NSWorkspace sharedWorkspace] openURL:url];
        decisionHandler(WKNavigationActionPolicyCancel);
        return;
    }
    decisionHandler(WKNavigationActionPolicyAllow);
}

- (WKWebView *)webView:(WKWebView *)webView createWebViewWithConfiguration:(WKWebViewConfiguration *)configuration forNavigationAction:(WKNavigationAction *)navigationAction windowFeatures:(WKWindowFeatures *)windowFeatures {
    (void)webView; (void)configuration; (void)windowFeatures;
    NSURL *url = navigationAction.request.URL;
    if ([self isExternalURL:url]) {
        [[NSWorkspace sharedWorkspace] openURL:url];
    }
    return nil;
}

- (void)application:(NSApplication *)application openURLs:(NSArray<NSURL *> *)urls {
    (void)application;
    for (NSURL *url in urls) {
        if (!url.absoluteString) continue;
        NSString *esc = [url.absoluteString stringByReplacingOccurrencesOfString:@"\\" withString:@"\\\\"];
        esc = [esc stringByReplacingOccurrencesOfString:@"\"" withString:@"\\\""];
        NSString *json = [NSString stringWithFormat:@"{\"url\":\"%@\"}", esc];
        app_emit("app:deep-link", [json UTF8String]);
    }
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)sender {
    (void)sender;
    return YES;
}

@end

// -----------------------------------------------------------------------------
// 3. PLATFORM RUNNER & EVENT EMITTER
// -----------------------------------------------------------------------------
bool platform_shell_open_external(const char *url)
{
    if (!url || !*url) return false;
    @autoreleasepool {
        NSString *nsUrl = [NSString stringWithUTF8String:url];
        NSURL *parsed = nsUrl ? [NSURL URLWithString:nsUrl] : nil;
        if (!parsed) return false;
        return [[NSWorkspace sharedWorkspace] openURL:parsed] == YES;
    }
}

int platform_app_run(const app_config_t *config, int argc, char *argv[])
{
    (void)argc; (void)argv;
    @autoreleasepool {
        NSApplication *app = [NSApplication sharedApplication];
        VyomAppDelegate *delegate = [[VyomAppDelegate alloc] init];
        delegate.config = config;
        app.delegate = delegate;
        [app run];
    }
    return 0;
}

void platform_app_emit(const char *event, const char *json_data)
{
    if (!g_active_webview || !event) return;
    const char *payload = (json_data && *json_data) ? json_data : "null";
    NSString *js = [NSString stringWithFormat:@"window.vyom._emit(\"%s\", %s);", event, payload];
    dispatch_async(dispatch_get_main_queue(), ^{
        [g_active_webview evaluateJavaScript:js completionHandler:nil];
    });
}
