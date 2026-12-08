/* Network/Socket Syscalls
 * socket, bind, listen, accept, connect, send, recv, etc.
 */

#include <kernel/kernel.h>
#include <syscall/syscall_internal.h>
#include <net/socket.h>
#include <net/tcp.h>
#include <net/net.h>
#include <net/arp.h>
#include <browser/http.h>
#include <drivers/pit.h>
#include <string.h>

#define MAX_HTTP_STREAMS 4

typedef struct {
    int used;
    tcp_conn_t *conn;
} http_stream_t;

static http_stream_t http_streams[MAX_HTTP_STREAMS];

static int http_stream_alloc(void)
{
    for (int i = 0; i < MAX_HTTP_STREAMS; i++) {
        if (!http_streams[i].used) {
            http_streams[i].used = 1;
            http_streams[i].conn = NULL;
            return i;
        }
    }
    return -1;
}

int32_t sys_http_stream_open(uint32_t ip, uint32_t port, uint32_t path,
                             uint32_t arg3, uint32_t arg4)
{
    (void)arg3; (void)arg4;
    if (!validate_user_string(path, 128)) return -14;
    if (port == 0 || port > 65535) return -22;

    int slot = http_stream_alloc();
    if (slot < 0) return -12;

    browser_net_ensure();

    netif_t *nif = net_get_default();
    if (!nif || !nif->send) {
        http_streams[slot].used = 0;
        return -1;
    }

    uint8_t mac[6];
    if (arp_lookup(ip, mac) != 0) {
        arp_request(ip);
        for (int i = 0; i < 500; i++) {
            net_poll();
            if (arp_lookup(ip, mac) == 0) break;
            pit_sleep_ms(1);
        }
    }

    tcp_conn_t *conn = tcp_connect(ip, (uint16_t)port);
    if (!conn) {
        http_streams[slot].used = 0;
        return -1;
    }

    for (int i = 0; i < 1500; i++) {
        net_poll();
        if (conn->state == TCP_ESTABLISHED) break;
        if (conn->state == TCP_CLOSED) {
            tcp_close(conn);
            http_streams[slot].used = 0;
            return -1;
        }
        pit_sleep_ms(1);
    }
    if (conn->state != TCP_ESTABLISHED) {
        tcp_close(conn);
        http_streams[slot].used = 0;
        return -2;
    }

    char req[256];
    int n = 0;
    const char *a = "GET ";
    while (*a && n < (int)sizeof(req) - 1) req[n++] = *a++;
    const char *p = (const char *)path;
    while (*p && n < (int)sizeof(req) - 80) req[n++] = *p++;
    const char *b = " HTTP/1.0\r\nHost: zurich\r\nConnection: close\r\n\r\n";
    while (*b && n < (int)sizeof(req) - 1) req[n++] = *b++;
    req[n] = '\0';

    if (tcp_send(conn, req, (uint16_t)n) < 0) {
        tcp_close(conn);
        http_streams[slot].used = 0;
        return -1;
    }

    char hdr[512];
    int hlen = 0;
    int header_done = 0;
    for (int i = 0; i < 10000; i++) {
        net_poll();
        char c;
        int r = tcp_recv(conn, &c, 1);
        if (r == 1) {
            if (hlen < (int)sizeof(hdr) - 1) hdr[hlen++] = c;
            if (hlen >= 4 &&
                hdr[hlen - 4] == '\r' && hdr[hlen - 3] == '\n' &&
                hdr[hlen - 2] == '\r' && hdr[hlen - 1] == '\n') {
                header_done = 1;
                break;
            }
        } else if (conn->remote_closed) {
            break;
        }
        pit_sleep_ms(1);
    }
    hdr[hlen] = '\0';

    if (!header_done) {
        tcp_close(conn);
        http_streams[slot].used = 0;
        return -3;
    }

    int status_ok = 0;
    for (int i = 0; i + 2 < hlen; i++) {
        if (hdr[i] == ' ' && hdr[i + 1] == '2' && hdr[i + 2] == '0')
            status_ok = 1;
        if (hdr[i] == '\r' || hdr[i] == '\n') break;
    }
    if (!status_ok) {
        tcp_close(conn);
        http_streams[slot].used = 0;
        return -4;
    }

    http_streams[slot].conn = conn;
    return slot;
}

int32_t sys_http_stream_read(uint32_t handle, uint32_t buf, uint32_t len,
                             uint32_t arg3, uint32_t arg4)
{
    (void)arg3; (void)arg4;
    if (handle >= MAX_HTTP_STREAMS || !http_streams[handle].used)
        return -9;
    if (len == 0) return 0;
    if (len > 16384) len = 16384;
    if (!validate_user_ptr(buf, len)) return -14;

    tcp_conn_t *conn = http_streams[handle].conn;
    if (!conn) return -9;

    for (int i = 0; i < 20; i++) {
        net_poll();
        int n = tcp_recv(conn, (void *)buf, (uint16_t)len);
        if (n > 0) return n;
        if (conn->remote_closed) return 0;
        pit_sleep_ms(1);
    }
    return -2;
}

int32_t sys_http_stream_close(uint32_t handle, uint32_t arg1, uint32_t arg2,
                              uint32_t arg3, uint32_t arg4)
{
    (void)arg1; (void)arg2; (void)arg3; (void)arg4;
    if (handle >= MAX_HTTP_STREAMS || !http_streams[handle].used)
        return -9;
    if (http_streams[handle].conn)
        tcp_close(http_streams[handle].conn);
    http_streams[handle].conn = NULL;
    http_streams[handle].used = 0;
    return 0;
}

int32_t sys_socket(uint32_t domain, uint32_t type, uint32_t protocol, uint32_t arg3, uint32_t arg4)
{
    (void)arg3; (void)arg4;
    extern int socket_create(int domain, int type, int protocol);
    return socket_create((int)domain, (int)type, (int)protocol);
}

int32_t sys_bind(uint32_t sockfd, uint32_t addr, uint32_t addrlen, uint32_t arg3, uint32_t arg4)
{
    (void)arg3; (void)arg4;
    extern int socket_bind(int sockfd, const struct sockaddr *addr, uint32_t addrlen);
    return socket_bind((int)sockfd, (const struct sockaddr *)addr, addrlen);
}

int32_t sys_listen(uint32_t sockfd, uint32_t backlog, uint32_t arg2, uint32_t arg3, uint32_t arg4)
{
    (void)arg2; (void)arg3; (void)arg4;
    extern int socket_listen(int sockfd, int backlog);
    return socket_listen((int)sockfd, (int)backlog);
}

int32_t sys_accept(uint32_t sockfd, uint32_t addr, uint32_t addrlen, uint32_t arg3, uint32_t arg4)
{
    (void)arg3; (void)arg4;
    extern int socket_accept(int sockfd, struct sockaddr *addr, uint32_t *addrlen);
    return socket_accept((int)sockfd, (struct sockaddr *)addr, (uint32_t *)addrlen);
}

int32_t sys_connect(uint32_t sockfd, uint32_t addr, uint32_t addrlen, uint32_t arg3, uint32_t arg4)
{
    (void)arg3; (void)arg4;
    extern int socket_connect(int sockfd, const struct sockaddr *addr, uint32_t addrlen);
    return socket_connect((int)sockfd, (const struct sockaddr *)addr, addrlen);
}

int32_t sys_send(uint32_t sockfd, uint32_t buf, uint32_t len, uint32_t flags, uint32_t arg4)
{
    (void)arg4;
    extern int socket_send(int sockfd, const void *buf, uint32_t len, int flags);
    return socket_send((int)sockfd, (const void *)buf, len, (int)flags);
}

int32_t sys_recv(uint32_t sockfd, uint32_t buf, uint32_t len, uint32_t flags, uint32_t arg4)
{
    (void)arg4;
    extern int socket_recv(int sockfd, void *buf, uint32_t len, int flags);
    return socket_recv((int)sockfd, (void *)buf, len, (int)flags);
}

int32_t sys_closesock(uint32_t sockfd, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4)
{
    (void)arg1; (void)arg2; (void)arg3; (void)arg4;
    extern int socket_close(int sockfd);
    return socket_close((int)sockfd);
}

int32_t sys_shutdown(uint32_t sockfd, uint32_t how, uint32_t arg2, uint32_t arg3, uint32_t arg4)
{
    (void)arg2; (void)arg3; (void)arg4;
    extern int socket_shutdown(int sockfd, int how);
    return socket_shutdown((int)sockfd, (int)how);
}

int32_t sys_getsockname(uint32_t sockfd, uint32_t addr, uint32_t addrlen, uint32_t arg3, uint32_t arg4)
{
    (void)arg3; (void)arg4;
    extern int socket_getsockname(int sockfd, struct sockaddr *addr, uint32_t *addrlen);
    return socket_getsockname((int)sockfd, (struct sockaddr *)addr, (uint32_t *)addrlen);
}

int32_t sys_getpeername(uint32_t sockfd, uint32_t addr, uint32_t addrlen, uint32_t arg3, uint32_t arg4)
{
    (void)arg3; (void)arg4;
    extern int socket_getpeername(int sockfd, struct sockaddr *addr, uint32_t *addrlen);
    return socket_getpeername((int)sockfd, (struct sockaddr *)addr, (uint32_t *)addrlen);
}

int32_t sys_setsockopt(uint32_t sockfd, uint32_t level, uint32_t optname, uint32_t optval, uint32_t optlen)
{
    extern int socket_setsockopt(int sockfd, int level, int optname, const void *optval, uint32_t optlen);
    return socket_setsockopt((int)sockfd, (int)level, (int)optname, (const void *)optval, optlen);
}

int32_t sys_getsockopt(uint32_t sockfd, uint32_t level, uint32_t optname, uint32_t optval, uint32_t optlen)
{
    extern int socket_getsockopt(int sockfd, int level, int optname, void *optval, uint32_t *optlen);
    return socket_getsockopt((int)sockfd, (int)level, (int)optname, (void *)optval, (uint32_t *)optlen);
}

int32_t sys_select(uint32_t nfds, uint32_t readfds, uint32_t writefds, uint32_t exceptfds, uint32_t timeout)
{
    extern int socket_select(int nfds, uint32_t *readfds, uint32_t *writefds, uint32_t *exceptfds, uint32_t timeout_ms);
    return socket_select((int)nfds, (uint32_t *)readfds, (uint32_t *)writefds, (uint32_t *)exceptfds, timeout);
}

int32_t sys_http_get(uint32_t url, uint32_t out, uint32_t max_len,
                     uint32_t arg3, uint32_t arg4)
{
    (void)arg3; (void)arg4;
    if (!validate_user_string(url, 512)) return -14;
    if (max_len == 0 || max_len > 65536) return -22;
    if (!validate_user_ptr(out, max_len)) return -14;

    browser_http_response_t resp;
    if (browser_http_get((const char *)url, &resp) != 0)
        return -1;

    uint32_t n = resp.body_len;
    if (n > max_len - 1) n = max_len - 1;
    if (resp.body && n > 0)
        memcpy((void *)out, resp.body, n);
    ((char *)out)[n] = '\0';

    browser_http_free(&resp);
    return (int32_t)n;
}
