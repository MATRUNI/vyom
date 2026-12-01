#import "internal.h"
#include <stdio.h>

static NSStatusItem *g_status_item = nil;

@interface VyomTrayTarget : NSObject
@end

@implementation VyomTrayTarget

- (void)onMenuItemClick:(NSMenuItem *)sender {
    NSString *itemId = sender.representedObject;
    if (itemId) {
        char payload[128];
        snprintf(payload, sizeof(payload), "{\"id\":\"%s\"}", [itemId UTF8String]);
        platform_app_emit("tray:menu_click", payload);
    }
}

@end

static VyomTrayTarget *g_tray_target = nil;

void platform_notification_send(const char *title, const char *body, const char *icon)
{
    (void)icon;
    NSString *t = [NSString stringWithUTF8String:(title && *title) ? title : "Vyom"];
    NSString *b = [NSString stringWithUTF8String:body ? body : ""];

    dispatch_async(dispatch_get_main_queue(), ^{
        NSTask *task = [[NSTask alloc] init];
        task.launchPath = @"/usr/bin/osascript";
        NSString *escT = [t stringByReplacingOccurrencesOfString:@"\"" withString:@"\\\""];
        NSString *escB = [b stringByReplacingOccurrencesOfString:@"\"" withString:@"\\\""];
        NSString *script = [NSString stringWithFormat:@"display notification \"%@\" with title \"%@\"", escB, escT];
        task.arguments = @[@"-e", script];
        [task launch];
    });
}

void platform_tray_create(const char *tooltip, const char *icon)
{
    (void)icon;
    NSString *tip = [NSString stringWithUTF8String:(tooltip && *tooltip) ? tooltip : "Vyom"];
    dispatch_async(dispatch_get_main_queue(), ^{
        if (!g_tray_target) g_tray_target = [[VyomTrayTarget alloc] init];
        if (!g_status_item) {
            g_status_item = [[NSStatusBar systemStatusBar] statusItemWithLength:NSVariableStatusItemLength];
            g_status_item.button.title = @"V";
        }
        g_status_item.button.toolTip = tip;
    });
}

void platform_tray_set_tooltip(const char *tooltip)
{
    if (!tooltip) return;
    NSString *tip = [NSString stringWithUTF8String:tooltip];
    dispatch_async(dispatch_get_main_queue(), ^{
        if (g_status_item) g_status_item.button.toolTip = tip;
    });
}

static NSMenuItem* make_ns_menu_item(NSDictionary *entry, id target)
{
    if ([entry[@"separator"] boolValue])
        return [NSMenuItem separatorItem];

    NSMenuItem *mi = [[NSMenuItem alloc] initWithTitle:entry[@"label"]
                                                action:@selector(onMenuItemClick:)
                                         keyEquivalent:@""];
    mi.target = target;
    mi.representedObject = entry[@"id"];
    mi.enabled = ![entry[@"disabled"] boolValue];

    NSArray *children = entry[@"children"];
    if (children.count > 0) {
        NSMenu *sub = [[NSMenu alloc] init];
        sub.autoenablesItems = NO;
        for (NSDictionary *child in children) {
            [sub addItem:make_ns_menu_item(child, target)];
        }
        mi.submenu = sub;
    }
    return mi;
}

void platform_tray_set_menu(const tray_menu_item_t *items, int count)
{
    NSMutableArray *copied = [NSMutableArray arrayWithCapacity:(NSUInteger)count];
    for (int i = 0; i < count; i++) {
        NSMutableArray *kids = [NSMutableArray arrayWithCapacity:(NSUInteger)items[i].child_count];
        for (int j = 0; j < items[i].child_count; j++) {
            const tray_subitem_t *c = &items[i].children[j];
            [kids addObject:@{
                @"id": [NSString stringWithUTF8String:c->id],
                @"label": [NSString stringWithUTF8String:c->label],
                @"separator": @(c->separator),
                @"disabled": @(c->disabled)
            }];
        }
        [copied addObject:@{
            @"id": [NSString stringWithUTF8String:items[i].id],
            @"label": [NSString stringWithUTF8String:items[i].label],
            @"separator": @(items[i].separator),
            @"disabled": @(items[i].disabled),
            @"children": kids
        }];
    }

    dispatch_async(dispatch_get_main_queue(), ^{
        if (!g_status_item) return;
        if (!g_tray_target) g_tray_target = [[VyomTrayTarget alloc] init];

        NSMenu *menu = [[NSMenu alloc] init];
        menu.autoenablesItems = NO;
        for (NSDictionary *entry in copied) {
            [menu addItem:make_ns_menu_item(entry, g_tray_target)];
        }
        g_status_item.menu = menu;
    });
}

void platform_tray_destroy(void)
{
    dispatch_async(dispatch_get_main_queue(), ^{
        if (g_status_item) {
            [[NSStatusBar systemStatusBar] removeStatusItem:g_status_item];
            g_status_item = nil;
        }
    });
}

