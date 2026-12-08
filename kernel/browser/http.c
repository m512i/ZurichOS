/* ZurichOS Browser - HTTP Client
 * HTTP/1.1 GET with redirects and chunked transfer
 */

#include <browser/http.h>
#include <net/net.h>
#include <net/tcp.h>
#include <net/ip.h>
#include <net/dns.h>
#include <net/arp.h>
#include <net/socket.h>
#include <mm/heap.h>
#include <drivers/serial.h>
#include <string.h>

/* Auto-initialize network if not already configured.
 * QEMU um networking uses:
 *   IP: 10.0.2.15, Mask: 255.255.255.0, GW: 10.0.2.2, DNS: 10.0.2.3 */
static int net_initialized = 0;

static void ensure_network(void)
{
    if (net_initialized) return;

    netif_t *netif = net_get_default();
    if (netif && netif->ip != 0) {
        uint8_t mac[6];
        if (netif->gateway && arp_lookup(netif->gateway, mac) != 0) {
            arp_request(netif->gateway);
            for (int i = 0; i < 500; i++) {
                net_poll();
                if (arp_lookup(netif->gateway, mac) == 0) break;
                for (volatile int d = 0; d < 1000; d++);
            }
        }
        net_initialized = 1;
        return;
    }

    serial_puts("[BROWSER] Auto-initializing network...\n");
    net_init();
    socket_init();

    netif_t *nif = net_get_default();
    if (!nif || !nif->send) {
        net_initialized = 1;
        serial_puts("[BROWSER] No network device\n");
        return;
    }

    uint32_t ip   = (10 << 24) | (0 << 16) | (2 << 8) | 15;
    uint32_t mask = (255 << 24) | (255 << 16) | (255 << 8) | 0;
    uint32_t gw   = (10 << 24) | (0 << 16) | (2 << 8) | 2;
    uint32_t dns  = (10 << 24) | (0 << 16) | (2 << 8) | 3;

    net_set_ip(ip, mask, gw);
    dns_init();
    dns_set_server(dns);

    extern void net_poll(void);
    arp_request(gw);
    for (int i = 0; i < 500; i++) {
        net_poll();
        uint8_t mac[6];
        if (arp_lookup(gw, mac) == 0) break;
        for (volatile int d = 0; d < 1000; d++);
    }

    net_initialized = 1;
    serial_puts("[BROWSER] Network configured (10.0.2.15)\n");
}

void browser_net_ensure(void)
{
    ensure_network();
}

static void itoa_dec(uint32_t val, char *buf)
{
    if (val == 0) { buf[0] = '0'; buf[1] = '\0'; return; }
    char tmp[12];
    int i = 0;
    while (val > 0) { tmp[i++] = '0' + (val % 10); val /= 10; }
    for (int j = 0; j < i; j++) buf[j] = tmp[i - 1 - j];
    buf[i] = '\0';
}

static int parse_url(const char *url, char *host, int host_max,
                     uint16_t *port, char *path, int path_max)
{
    if (strncmp(url, "http://", 7) != 0) return -1;
    const char *p = url + 7;

    int hi = 0;
    while (*p && *p != '/' && *p != ':' && hi < host_max - 1) {
        host[hi++] = *p++;
    }
    host[hi] = '\0';

    *port = 80;
    if (*p == ':') {
        p++;
        uint16_t pt = 0;
        while (*p >= '0' && *p <= '9') {
            pt = pt * 10 + (*p - '0');
            p++;
        }
        if (pt > 0) *port = pt;
    }

    if (*p == '/') {
        int pi = 0;
        while (*p && pi < path_max - 1) {
            path[pi++] = *p++;
        }
        path[pi] = '\0';
    } else {
        path[0] = '/';
        path[1] = '\0';
    }

    return 0;
}

static uint32_t parse_ip_addr(const char *str)
{
    uint32_t ip = 0;
    uint8_t octet = 0;
    int shift = 24;
    while (*str) {
        if (*str == '.') {
            ip |= ((uint32_t)octet << shift);
            shift -= 8;
            octet = 0;
        } else if (*str >= '0' && *str <= '9') {
            octet = octet * 10 + (*str - '0');
        } else {
            break;
        }
        str++;
    }
    ip |= ((uint32_t)octet << shift);
    return ip;
}

static int is_ip_address(const char *str)
{
    int dots = 0;
    while (*str) {
        if (*str == '.') dots++;
        else if (*str < '0' || *str > '9') return 0;
        str++;
    }
    return dots == 3;
}

static uint32_t resolve_host(const char *host)
{
    if (is_ip_address(host)) {
        return parse_ip_addr(host);
    }

    extern int dns_resolve(const char *hostname, uint32_t *ip);
    uint32_t ip = 0;
    if (dns_resolve(host, &ip) != 0 || ip == 0) {
        serial_puts("[HTTP] DNS resolution failed for: ");
        serial_puts(host);
        serial_puts("\n");
        return 0;
    }
    return ip;
}

static int tcp_wait_connect(tcp_conn_t *conn, int timeout_loops)
{
    extern void net_poll(void);
    for (int i = 0; i < timeout_loops; i++) {
        net_poll();
        if (conn->state == TCP_ESTABLISHED) return 0;
        if (conn->state == TCP_CLOSED) return -1;
        for (volatile int d = 0; d < 1000; d++);
    }
    return -1;
}

/* Read all available data from TCP into a buffer.
 * Pure polling approach — E1000 uses DMA, no interrupts needed.
 * Two-level timeout: inner spins reset on data, outer caps total wait. */
static int tcp_read_all(tcp_conn_t *conn, char *buf, int max_len, int timeout_loops)
{
    extern void net_poll(void);
    int total = 0;
    int idle = 0;
    int no_data_count = 0;

    while (total < max_len && idle < timeout_loops) {
        net_poll();

        if (conn->recv_len > 0) {
            uint16_t chunk = (max_len - total) < 1400 ? (max_len - total) : 1400;
            int n = tcp_recv(conn, buf + total, chunk);
            if (n > 0) {
                total += n;
                idle = 0;
                no_data_count = 0;
                continue;
            }
        }

        if (conn->remote_closed && conn->recv_len == 0) break;
        if (conn->state != TCP_ESTABLISHED && conn->state != TCP_CLOSE_WAIT) break;

        no_data_count++;
        if (no_data_count > 1000) {
            idle++;
            no_data_count = 0;
        }

        for (volatile int d = 0; d < 100; d++);
    }

    serial_puts("[HTTP] tcp_read_all: ");
    char sb[12];
    itoa_dec(total, sb);
    serial_puts(sb);
    serial_puts(" bytes\n");

    return total;
}

static int find_header_end(const char *data, int len)
{
    for (int i = 0; i < len - 3; i++) {
        if (data[i] == '\r' && data[i+1] == '\n' &&
            data[i+2] == '\r' && data[i+3] == '\n') {
            return i + 4;
        }
    }
    return -1;
}

static const char *find_header(const char *headers, int hdr_len, const char *name)
{
    int name_len = strlen(name);
    for (int i = 0; i < hdr_len - name_len; i++) {
        if (i == 0 || headers[i-1] == '\n') {
            int match = 1;
            for (int j = 0; j < name_len; j++) {
                char a = headers[i+j];
                char b = name[j];
                if (a >= 'A' && a <= 'Z') a += 32;
                if (b >= 'A' && b <= 'Z') b += 32;
                if (a != b) { match = 0; break; }
            }
            if (match) return &headers[i + name_len];
        }
    }
    return NULL;
}

static int parse_status(const char *line)
{
    while (*line && *line != ' ') line++;
    if (*line == ' ') line++;
    int code = 0;
    while (*line >= '0' && *line <= '9') {
        code = code * 10 + (*line - '0');
        line++;
    }
    return code;
}

static void copy_header_value(const char *src, char *dst, int max)
{
    while (*src == ' ' || *src == '\t') src++;
    int i = 0;
    while (*src && *src != '\r' && *src != '\n' && i < max - 1) {
        dst[i++] = *src++;
    }
    dst[i] = '\0';
}

static uint32_t decode_chunked(char *data, uint32_t len)
{
    uint32_t out = 0;
    uint32_t pos = 0;

    while (pos < len) {
        uint32_t chunk_size = 0;
        while (pos < len) {
            char c = data[pos];
            if (c >= '0' && c <= '9') { chunk_size = (chunk_size << 4) | (c - '0'); pos++; }
            else if (c >= 'a' && c <= 'f') { chunk_size = (chunk_size << 4) | (c - 'a' + 10); pos++; }
            else if (c >= 'A' && c <= 'F') { chunk_size = (chunk_size << 4) | (c - 'A' + 10); pos++; }
            else break;
        }

        if (pos < len && data[pos] == '\r') pos++;
        if (pos < len && data[pos] == '\n') pos++;

        if (chunk_size == 0) break;

        uint32_t to_copy = chunk_size;
        if (pos + to_copy > len) to_copy = len - pos;
        if (out != pos) {
            for (uint32_t i = 0; i < to_copy; i++) {
                data[out + i] = data[pos + i];
            }
        }
        out += to_copy;
        pos += to_copy;

        if (pos < len && data[pos] == '\r') pos++;
        if (pos < len && data[pos] == '\n') pos++;
    }

    return out;
}

static char http_host_buf[256];
static char http_path_buf[512];
static char http_req_buf[1024];

static int http_get_once(const char *url, browser_http_response_t *resp)
{
    char *host = http_host_buf;
    char *path = http_path_buf;
    uint16_t port;

    ensure_network();
    memset(resp, 0, sizeof(browser_http_response_t));

    if (parse_url(url, host, 256, &port, path, 512) != 0) {
        serial_puts("[HTTP] Bad URL\n");
        return -1;
    }

    serial_puts("[HTTP] GET ");
    serial_puts(host);
    serial_puts(path);
    serial_puts("\n");

    uint32_t ip = resolve_host(host);
    if (ip == 0) return -1;

    tcp_conn_t *conn = tcp_connect(ip, port);
    if (!conn) {
        serial_puts("[HTTP] TCP connect failed\n");
        return -1;
    }

    if (tcp_wait_connect(conn, 5000000) != 0) {
        serial_puts("[HTTP] TCP connect timeout\n");
        tcp_close(conn);
        return -1;
    }

    char *request = http_req_buf;
    int rlen = 0;

    const char *g = "GET ";
    while (*g) request[rlen++] = *g++;
    const char *pp = path;
    while (*pp && rlen < 900) request[rlen++] = *pp++;
    const char *hv = " HTTP/1.1\r\n";
    while (*hv) request[rlen++] = *hv++;

    const char *hh = "Host: ";
    while (*hh) request[rlen++] = *hh++;
    const char *hp = host;
    while (*hp && rlen < 950) request[rlen++] = *hp++;
    request[rlen++] = '\r'; request[rlen++] = '\n';

    const char *ua = "User-Agent: ZurichOS/0.2\r\nAccept: text/html,*/*\r\nConnection: close\r\n\r\n";
    while (*ua) request[rlen++] = *ua++;

    int buf_size = BROWSER_HTTP_MAX_BODY + 4096;
    serial_puts("[HTTP] Allocating response buffer...\n");
    char *raw = kmalloc(buf_size);
    if (!raw) {
        serial_puts("[HTTP] kmalloc failed for response buffer\n");
        tcp_close(conn);
        return -1;
    }
    serial_puts("[HTTP] Buffer allocated OK\n");

    serial_puts("[HTTP] Sending request...\n");
    int sent = tcp_send(conn, request, rlen);
    if (sent < 0) {
        serial_puts("[HTTP] Send failed\n");
        kfree(raw);
        tcp_close(conn);
        return -1;
    }
    serial_puts("[HTTP] Request sent, waiting for response...\n");

    extern void net_poll(void);
    for (int i = 0; i < 1000; i++) {
        net_poll();
        for (volatile int d = 0; d < 1000; d++);
    }

    int total = tcp_read_all(conn, raw, buf_size - 1, 10000);
    serial_puts("[HTTP] Read complete, closing...\n");
    tcp_close(conn);

    if (total <= 0) {
        serial_puts("[HTTP] No response data\n");
        kfree(raw);
        return -1;
    }
    raw[total] = '\0';

    int hdr_end = find_header_end(raw, total);
    if (hdr_end < 0) {
        serial_puts("[HTTP] No header end found\n");
        kfree(raw);
        return -1;
    }

    resp->status_code = parse_status(raw);

    const char *val;

    val = find_header(raw, hdr_end, "Content-Type:");
    if (val) copy_header_value(val, resp->content_type, 128);

    val = find_header(raw, hdr_end, "Location:");
    if (val) copy_header_value(val, resp->location, BROWSER_HTTP_MAX_URL);

    val = find_header(raw, hdr_end, "Content-Length:");
    if (val) {
        while (*val == ' ') val++;
        uint32_t cl = 0;
        while (*val >= '0' && *val <= '9') { cl = cl * 10 + (*val - '0'); val++; }
        resp->content_length = cl;
    }

    val = find_header(raw, hdr_end, "Transfer-Encoding:");
    if (val) {
        char te[64];
        copy_header_value(val, te, 64);
        if (strncmp(te, "chunked", 7) == 0) resp->chunked = 1;
    }

    uint32_t body_len = total - hdr_end;
    char *body_start = raw + hdr_end;

    if (resp->chunked) {
        body_len = decode_chunked(body_start, body_len);
    }

    if (body_len > BROWSER_HTTP_MAX_BODY) body_len = BROWSER_HTTP_MAX_BODY;

    resp->body = kmalloc(body_len + 1);
    if (resp->body) {
        memcpy(resp->body, body_start, body_len);
        resp->body[body_len] = '\0';
        resp->body_len = body_len;
    }

    kfree(raw);

    char sbuf[16];
    itoa_dec(resp->status_code, sbuf);
    serial_puts("[HTTP] Status: ");
    serial_puts(sbuf);
    serial_puts(", body: ");
    itoa_dec(resp->body_len, sbuf);
    serial_puts(sbuf);
    serial_puts(" bytes\n");

    return 0;
}

int browser_http_get(const char *url, browser_http_response_t *resp)
{
    char current_url[BROWSER_HTTP_MAX_URL];
    strncpy(current_url, url, BROWSER_HTTP_MAX_URL - 1);
    current_url[BROWSER_HTTP_MAX_URL - 1] = '\0';

    for (int redirects = 0; redirects < 5; redirects++) {
        int rc = http_get_once(current_url, resp);
        if (rc != 0) return -1;

        if ((resp->status_code == 301 || resp->status_code == 302 ||
             resp->status_code == 303 || resp->status_code == 307 ||
             resp->status_code == 308) && resp->location[0]) {
            serial_puts("[HTTP] Redirect -> ");
            serial_puts(resp->location);
            serial_puts("\n");

            if (resp->body) { kfree(resp->body); resp->body = NULL; }

            if (strncmp(resp->location, "https://", 8) == 0) {
                serial_puts("[HTTP] HTTPS not supported\n");
                static const char https_err[] =
                    "<html><body><h2>HTTPS Required</h2>"
                    "<p>This site redirected to HTTPS which is not yet supported.</p>"
                    "<p>Try a site that serves plain HTTP, e.g.:</p>"
                    "<ul><li><b>http://neverssl.com</b></li>"
                    "<li><b>http://example.com</b></li>"
                    "<li><b>http://info.cern.ch</b></li></ul>"
                    "</body></html>";
                resp->body = kmalloc(sizeof(https_err));
                if (resp->body) {
                    memcpy(resp->body, https_err, sizeof(https_err));
                    resp->body_len = sizeof(https_err) - 1;
                }
                resp->status_code = 200;
                return 0;
            }

            if (resp->location[0] == '/') {
                char host[256];
                uint16_t port;
                char tmp_path[512];
                if (parse_url(current_url, host, 256, &port, tmp_path, 512) == 0) {
                    char new_url[BROWSER_HTTP_MAX_URL];
                    int ni = 0;
                    const char *s = "http://";
                    while (*s && ni < BROWSER_HTTP_MAX_URL - 1) new_url[ni++] = *s++;
                    s = host;
                    while (*s && ni < BROWSER_HTTP_MAX_URL - 1) new_url[ni++] = *s++;
                    s = resp->location;
                    while (*s && ni < BROWSER_HTTP_MAX_URL - 1) new_url[ni++] = *s++;
                    new_url[ni] = '\0';
                    strncpy(current_url, new_url, BROWSER_HTTP_MAX_URL - 1);
                } else {
                    return -1;
                }
            } else {
                strncpy(current_url, resp->location, BROWSER_HTTP_MAX_URL - 1);
            }
            current_url[BROWSER_HTTP_MAX_URL - 1] = '\0';
            continue;
        }

        return 0;
    }

    serial_puts("[HTTP] Too many redirects\n");
    return -1;
}

void browser_http_free(browser_http_response_t *resp)
{
    if (resp && resp->body) {
        kfree(resp->body);
        resp->body = NULL;
    }
}
