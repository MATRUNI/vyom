#import "internal.h"
#include "fs.h"
#import <CoreServices/CoreServices.h>
#include <string.h>

char* platform_path_get_special(const char *name)
{
    char *result = NULL;
    NSString *key = [NSString stringWithUTF8String:name];

    if ([key caseInsensitiveCompare:@"home"] == NSOrderedSame || [key caseInsensitiveCompare:@"user"] == NSOrderedSame)
    {
        result = strdup([NSHomeDirectory() UTF8String]);
    }
    else if ([key caseInsensitiveCompare:@"temp"] == NSOrderedSame || [key caseInsensitiveCompare:@"tmp"] == NSOrderedSame)
    {
        NSString *tmp = NSTemporaryDirectory();
        if ([tmp hasSuffix:@"/"]) tmp = [tmp substringToIndex:[tmp length] - 1];
        result = strdup([tmp UTF8String]);
    }
    else
    {
        NSSearchPathDirectory dir;
        BOOL found = NO;

        if ([key caseInsensitiveCompare:@"appdata"] == NSOrderedSame || [key caseInsensitiveCompare:@"localappdata"] == NSOrderedSame)
        {
            dir = NSApplicationSupportDirectory;
            found = YES;
        }
        else if ([key caseInsensitiveCompare:@"desktop"] == NSOrderedSame)
        {
            dir = NSDesktopDirectory;
            found = YES;
        }
        else if ([key caseInsensitiveCompare:@"documents"] == NSOrderedSame)
        {
            dir = NSDocumentDirectory;
            found = YES;
        }
        else if ([key caseInsensitiveCompare:@"downloads"] == NSOrderedSame)
        {
            dir = NSDownloadsDirectory;
            found = YES;
        }
        else if ([key caseInsensitiveCompare:@"pictures"] == NSOrderedSame)
        {
            dir = NSPicturesDirectory;
            found = YES;
        }
        else if ([key caseInsensitiveCompare:@"videos"] == NSOrderedSame)
        {
            dir = NSMoviesDirectory;
            found = YES;
        }
        else if ([key caseInsensitiveCompare:@"music"] == NSOrderedSame)
        {
            dir = NSMusicDirectory;
            found = YES;
        }

        if (found)
        {
            NSArray *paths = NSSearchPathForDirectoriesInDomains(dir, NSUserDomainMask, YES);
            if ([paths count] > 0) result = strdup([[paths firstObject] UTF8String]);
        }
    }

    return result;
}

char* platform_fs_get_drives(void)
{
    static char result[4096];
    dispatch_sync(dispatch_get_main_queue(), ^{
        NSFileManager *fm = [NSFileManager defaultManager];
        NSArray<NSURLResourceKey> *keys = @[
            NSURLVolumeTotalCapacityKey,
            NSURLVolumeAvailableCapacityForImportantUsageKey,
            NSURLVolumeIsRemovableKey
        ];
        NSArray<NSURL *> *urls = [fm mountedVolumeURLsIncludingResourceValuesForKeys:keys
                                                                             options:NSVolumeEnumerationSkipHiddenVolumes];

        NSMutableString *json = [NSMutableString stringWithString:@"["];
        BOOL first = YES;

        for (NSURL *url in urls)
        {
            NSNumber *total = nil;
            NSNumber *free = nil;
            NSNumber *isRemovable = nil;

            [url getResourceValue:&total forKey:NSURLVolumeTotalCapacityKey error:nil];
            [url getResourceValue:&free forKey:NSURLVolumeAvailableCapacityForImportantUsageKey error:nil];
            [url getResourceValue:&isRemovable forKey:NSURLVolumeIsRemovableKey error:nil];

            if (!first) [json appendString:@","];
            first = NO;

            NSString *path = [url path];
            NSString *type = [isRemovable boolValue] ? @"removable" : @"fixed";
            unsigned long long totalBytes = total ? [total unsignedLongLongValue] : 0;
            unsigned long long freeBytes = free ? [free unsignedLongLongValue] : 0;

            [json appendFormat:@"{\"mount\":\"%@\",\"type\":\"%@\",\"total\":%llu,\"free\":%llu}",
                               path, type, totalBytes, freeBytes];
        }

        [json appendString:@"]"];
        const char *utf8 = [json UTF8String];
        strncpy(result, utf8, sizeof(result) - 1);
        result[sizeof(result) - 1] = '\0';
    });
    return result;
}

#define MAX_MAC_WATCHES 8

typedef struct {
    int watch_id;
    FSEventStreamRef stream;
    bool recursive;
    char root_dir[512];
} mac_watcher_t;

static mac_watcher_t g_watchers[MAX_MAC_WATCHES] = {0};

static void fs_events_callback(ConstFSEventStreamRef streamRef, void *clientCallBackInfo, size_t numEvents, void *eventPaths, const FSEventStreamEventFlags eventFlags[], const FSEventStreamEventId eventIds[])
{
    (void)streamRef; (void)eventIds;
    mac_watcher_t *w = (mac_watcher_t *)clientCallBackInfo;
    if (!w || w->watch_id == 0) return;

    NSArray<NSString *> *paths = (__bridge NSArray<NSString *> *)eventPaths;
    for (size_t i = 0; i < numEvents; i++)
    {
        const char *p = [paths[i] UTF8String];
        if (!p) continue;

        if (!w->recursive)
        {
            const char *slash = strrchr(p, '/');
            size_t dir_len = slash ? (size_t)(slash - p) : 0;
            if (dir_len != strlen(w->root_dir) || strncmp(p, w->root_dir, dir_len) != 0) continue;
        }

        FSEventStreamEventFlags f = eventFlags[i];
        const char *ev_str = NULL;
        if (f & kFSEventStreamEventFlagItemRenamed)       ev_str = "rename";
        else if (f & kFSEventStreamEventFlagItemRemoved)  ev_str = "delete";
        else if (f & kFSEventStreamEventFlagItemCreated)  ev_str = "create";
        else if (f & kFSEventStreamEventFlagItemModified) ev_str = "modify";

        if (ev_str)
            fs_on_watch_event(w->watch_id, p, ev_str);
    }
}

int platform_fs_watch(const char *path, bool recursive)
{
    int slot = -1;
    for (int i = 0; i < MAX_MAC_WATCHES; i++)
    {
        if (g_watchers[i].watch_id == 0) { slot = i; break; }
    }
    if (slot == -1 || !path) return -1;

    mac_watcher_t *w = &g_watchers[slot];
    w->watch_id = slot + 1;
    w->recursive = recursive;
    snprintf(w->root_dir, sizeof(w->root_dir), "%s", path);
    size_t rlen = strlen(w->root_dir);
    while (rlen > 1 && w->root_dir[rlen - 1] == '/')
        w->root_dir[--rlen] = '\0';

    NSString *nsPath = [NSString stringWithUTF8String:w->root_dir];
    CFArrayRef pathsToWatch = (__bridge CFArrayRef)@[nsPath];

    FSEventStreamContext ctx = { 0, w, NULL, NULL, NULL };
    FSEventStreamRef stream = FSEventStreamCreate(
        NULL, fs_events_callback, &ctx, pathsToWatch,
        kFSEventStreamEventIdSinceNow, 0.05,
        kFSEventStreamCreateFlagFileEvents | kFSEventStreamCreateFlagUseCFTypes);

    if (!stream) { w->watch_id = 0; return -1; }

    FSEventStreamSetDispatchQueue(stream, dispatch_get_main_queue());
    if (!FSEventStreamStart(stream))
    {
        FSEventStreamInvalidate(stream);
        FSEventStreamRelease(stream);
        w->watch_id = 0;
        return -1;
    }

    w->stream = stream;
    return w->watch_id;
}

bool platform_fs_unwatch(int watch_id)
{
    if (watch_id <= 0) return false;
    for (int i = 0; i < MAX_MAC_WATCHES; i++)
    {
        if (g_watchers[i].watch_id == watch_id)
        {
            mac_watcher_t *w = &g_watchers[i];
            FSEventStreamStop(w->stream);
            FSEventStreamInvalidate(w->stream);
            FSEventStreamRelease(w->stream);
            w->stream = NULL;
            w->watch_id = 0;
            return true;
        }
    }
    return false;
}

void platform_fs_watch_cleanup_all(void)
{
    for (int i = 0; i < MAX_MAC_WATCHES; i++)
    {
        if (g_watchers[i].watch_id != 0)
            platform_fs_unwatch(g_watchers[i].watch_id);
    }
}