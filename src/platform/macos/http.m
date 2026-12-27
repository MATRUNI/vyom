#import <Foundation/Foundation.h>
#include "http.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void mac_add_header(const char *key, const char *val, void *ctx)
{
    NSMutableURLRequest *req = (__bridge NSMutableURLRequest *)ctx;
    NSString *k = [NSString stringWithUTF8String:key];
    NSString *v = [NSString stringWithUTF8String:val];
    if (k && v) [req setValue:v forHTTPHeaderField:k];
}

bool platform_http_request(
    const char *method,
    const char *url,
    const char *headers_json,
    const char *body,
    int         timeout_ms,
    vyom_http_response_t *out)
{
    if (!out) return false;
    memset(out, 0, sizeof(*out));

    @autoreleasepool {
        NSString *urlStr = [NSString stringWithUTF8String:url];
        NSURL *nsUrl = urlStr ? [NSURL URLWithString:urlStr] : nil;
        if (!nsUrl) { out->error = strdup("Invalid URL"); return false; }

        NSMutableURLRequest *req = [NSMutableURLRequest requestWithURL:nsUrl
            cachePolicy:NSURLRequestReloadIgnoringLocalCacheData
            timeoutInterval:(NSTimeInterval)timeout_ms / 1000.0];
        req.HTTPMethod = [NSString stringWithUTF8String:(method && *method) ? method : "GET"];
        vyom_http_iter_headers(headers_json, mac_add_header, (__bridge void *)req);
        if (body && *body) {
            req.HTTPBody = [NSData dataWithBytes:body length:strlen(body)];
        }

        NSDate *t0 = [NSDate date];
        dispatch_semaphore_t sem = dispatch_semaphore_create(0);
        __block NSData *respData = nil;
        __block NSURLResponse *respObj = nil;
        __block NSError *respErr = nil;

        NSURLSessionDataTask *task = [[NSURLSession sharedSession] dataTaskWithRequest:req
            completionHandler:^(NSData *data, NSURLResponse *response, NSError *error) {
                respData = data;
                respObj = response;
                respErr = error;
                dispatch_semaphore_signal(sem);
            }];
        [task resume];
        dispatch_semaphore_wait(sem, dispatch_time(DISPATCH_TIME_NOW, (int64_t)(timeout_ms + 2000) * NSEC_PER_MSEC));

        out->duration_ms = (uint64_t)(-[[t0 timeIntervalSinceNow]] * 1000.0);
        if ([respObj isKindOfClass:[NSHTTPURLResponse class]]) {
            NSHTTPURLResponse *httpResp = (NSHTTPURLResponse *)respObj;
            out->status = (int)httpResp.statusCode;
            NSData *hdrJson = [NSJSONSerialization dataWithJSONObject:(httpResp.allHeaderFields ?: @{}) options:0 error:nil];
            if (hdrJson) {
                out->headers_json = malloc(hdrJson.length + 1);
                if (out->headers_json) {
                    memcpy(out->headers_json, hdrJson.bytes, hdrJson.length);
                    out->headers_json[hdrJson.length] = '\0';
                }
            }
        }
        if (respData) {
            out->body = malloc(respData.length + 1);
            if (out->body) {
                memcpy(out->body, respData.bytes, respData.length);
                out->body[respData.length] = '\0';
                out->body_len = respData.length;
            }
        }
        if (respErr) {
            out->error = strdup([[respErr localizedDescription] UTF8String] ?: "HTTP error");
        }
        return out->error == NULL;
    }
}
