#ifndef _BROWSER_HTTP_H
#define _BROWSER_HTTP_H

#include <stdint.h>

#define BROWSER_HTTP_MAX_URL   512
#define BROWSER_HTTP_MAX_BODY  (32 * 1024)

typedef struct {
    int status_code;
    char content_type[128];
    char location[BROWSER_HTTP_MAX_URL];
    uint32_t content_length;
    int chunked;
    char *body;
    uint32_t body_len;
} browser_http_response_t;

int browser_http_get(const char *url, browser_http_response_t *resp);

void browser_http_free(browser_http_response_t *resp);

void browser_net_ensure(void);

#endif
