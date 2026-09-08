/* TCP
 * Transmission Control Protocol (simplified)
 */

#include <net/tcp.h>
#include <net/ip.h>
#include <net/net.h>
#include <mm/heap.h>
#include <drivers/serial.h>
#include <string.h>

#define MAX_TCP_CONNECTIONS 16

static tcp_conn_t connections[MAX_TCP_CONNECTIONS];
static uint8_t tcp_recv_buffers[MAX_TCP_CONNECTIONS][TCP_RECV_BUF_SIZE];

void tcp_init(void)
{
    memset(connections, 0, sizeof(connections));
    serial_puts("[TCP] Initialized\n");
}

static tcp_conn_t *tcp_alloc_conn(void)
{
    for (int i = 0; i < MAX_TCP_CONNECTIONS; i++) {
        if (!connections[i].in_use) {
            memset(&connections[i], 0, sizeof(tcp_conn_t));
            connections[i].in_use = 1;
            return &connections[i];
        }
    }
    return NULL;
}

static tcp_conn_t *tcp_find_conn(uint32_t remote_ip, uint16_t remote_port, uint16_t local_port)
{
    for (int i = 0; i < MAX_TCP_CONNECTIONS; i++) {
        if (connections[i].in_use &&
            connections[i].remote_ip == remote_ip &&
            connections[i].remote_port == remote_port &&
            connections[i].local_port == local_port) {
            return &connections[i];
        }
    }
    return NULL;
}

static uint16_t tcp_checksum(uint32_t src_ip, uint32_t dest_ip, const void *data, uint16_t len)
{
    uint32_t sum = 0;
    const uint16_t *ptr = (const uint16_t *)data;

    sum += (src_ip >> 16) & 0xFFFF;
    sum += src_ip & 0xFFFF;
    sum += (dest_ip >> 16) & 0xFFFF;
    sum += dest_ip & 0xFFFF;
    sum += htons(IP_PROTO_TCP);
    sum += htons(len);

    while (len > 1) {
        sum += *ptr++;
        len -= 2;
    }
    if (len == 1) {
        sum += *(const uint8_t *)ptr;
    }

    while (sum >> 16) {
        sum = (sum & 0xFFFF) + (sum >> 16);
    }

    return (uint16_t)~sum;
}

static uint8_t tcp_tx_buf[1500];

static void tcp_send_packet(tcp_conn_t *conn, uint8_t flags, const void *data, uint16_t len)
{
    netif_t *netif = net_get_default();
    if (!netif) return;

    uint8_t *packet = tcp_tx_buf;
    tcp_header_t *hdr = (tcp_header_t *)packet;

    hdr->src_port = htons(conn->local_port);
    hdr->dest_port = htons(conn->remote_port);
    hdr->seq_num = htonl(conn->seq);
    hdr->ack_num = htonl(conn->ack);
    hdr->data_offset = (5 << 4);
    hdr->flags = flags;
    hdr->window = htons(8192);
    hdr->checksum = 0;
    hdr->urgent_ptr = 0;

    if (len > 0 && data) {
        memcpy(packet + sizeof(tcp_header_t), data, len);
    }

    hdr->checksum = tcp_checksum(htonl(netif->ip), htonl(conn->remote_ip), packet, sizeof(tcp_header_t) + len);

    ip_send(conn->remote_ip, IP_PROTO_TCP, packet, sizeof(tcp_header_t) + len);
}

tcp_conn_t *tcp_connect(uint32_t dest_ip, uint16_t dest_port)
{
    tcp_conn_t *conn = tcp_alloc_conn();
    if (!conn) return NULL;

    netif_t *netif = net_get_default();
    if (!netif) return NULL;

    conn->local_ip = netif->ip;
    conn->remote_ip = dest_ip;
    conn->local_port = 49152 + (dest_port % 16384);
    conn->remote_port = dest_port;
    conn->seq = 1000;  /* Should be random */
    conn->ack = 0;
    conn->state = TCP_SYN_SENT;
    conn->remote_closed = 0;
    int idx = (int)(conn - connections);
    conn->recv_buf = tcp_recv_buffers[idx];
    memset(conn->recv_buf, 0, TCP_RECV_BUF_SIZE);
    conn->recv_len = 0;
    conn->recv_wpos = 0;
    conn->recv_rpos = 0;

    tcp_send_packet(conn, TCP_SYN, NULL, 0);
    conn->seq++;

    serial_puts("[TCP] Connecting...\n");
    return conn;
}

tcp_conn_t *tcp_listen(uint16_t port)
{
    tcp_conn_t *conn = tcp_alloc_conn();
    if (!conn) return NULL;

    netif_t *netif = net_get_default();
    conn->local_ip = netif ? netif->ip : 0;
    conn->local_port = port;
    conn->state = TCP_LISTEN;

    serial_puts("[TCP] Listening on port\n");
    return conn;
}

tcp_conn_t *tcp_accept(tcp_conn_t *listener)
{
    (void)listener;
    /* Simplified - would need to check for incoming SYN */
    return NULL;
}

int tcp_send(tcp_conn_t *conn, const void *data, uint16_t len)
{
    if (!conn || conn->state != TCP_ESTABLISHED) return -1;

    tcp_send_packet(conn, TCP_ACK | TCP_PSH, data, len);
    conn->seq += len;

    return len;
}

int tcp_recv(tcp_conn_t *conn, void *buffer, uint16_t max_len)
{
    if (!conn || !conn->recv_buf) return -1;
    if (conn->recv_len == 0) {
        if (conn->remote_closed) return -1; /* EOF */
        return 0;
    }

    uint32_t len = conn->recv_len < max_len ? conn->recv_len : max_len;
    for (uint32_t i = 0; i < len; i++) {
        ((uint8_t *)buffer)[i] = conn->recv_buf[(conn->recv_rpos + i) % TCP_RECV_BUF_SIZE];
    }
    conn->recv_rpos = (conn->recv_rpos + len) % TCP_RECV_BUF_SIZE;
    conn->recv_len -= len;

    return (int)len;
}

void tcp_close(tcp_conn_t *conn)
{
    if (!conn) return;

    if (conn->state == TCP_ESTABLISHED || conn->state == TCP_CLOSE_WAIT) {
        tcp_send_packet(conn, TCP_FIN | TCP_ACK, NULL, 0);
        conn->seq++;
        conn->state = (conn->state == TCP_CLOSE_WAIT) ? TCP_LAST_ACK : TCP_FIN_WAIT_1;
    }

    conn->recv_buf = NULL; /* static buffer, don't free */
    conn->in_use = 0;
    serial_puts("[TCP] Connection closed\n");
}

void tcp_receive(uint32_t src_ip, const void *packet, uint16_t len)
{
    if (len < sizeof(tcp_header_t)) return;

    const tcp_header_t *hdr = (const tcp_header_t *)packet;
    uint16_t src_port = ntohs(hdr->src_port);
    uint16_t dest_port = ntohs(hdr->dest_port);
    uint32_t seq = ntohl(hdr->seq_num);
    (void)ntohl(hdr->ack_num);
    uint8_t flags = hdr->flags;

    serial_puts("[TCP] RX: flags=0x");
    char hx[3];
    hx[0] = "0123456789ABCDEF"[(flags >> 4) & 0xF];
    hx[1] = "0123456789ABCDEF"[flags & 0xF];
    hx[2] = '\0';
    serial_puts(hx);
    serial_puts(" src_port=");
    char pb[6]; int pi = 0; uint16_t pv = src_port;
    if (pv == 0) pb[pi++] = '0';
    else { char pt[6]; int pti = 0; while (pv) { pt[pti++] = '0' + pv % 10; pv /= 10; } while (pti) pb[pi++] = pt[--pti]; }
    pb[pi] = '\0'; serial_puts(pb);
    serial_puts(" dst_port=");
    pi = 0; pv = dest_port;
    if (pv == 0) pb[pi++] = '0';
    else { char pt[6]; int pti = 0; while (pv) { pt[pti++] = '0' + pv % 10; pv /= 10; } while (pti) pb[pi++] = pt[--pti]; }
    pb[pi] = '\0'; serial_puts(pb);
    serial_puts("\n");

    tcp_conn_t *conn = tcp_find_conn(src_ip, src_port, dest_port);

    if (!conn) {
        for (int i = 0; i < MAX_TCP_CONNECTIONS; i++) {
            if (connections[i].in_use &&
                connections[i].state == TCP_LISTEN &&
                connections[i].local_port == dest_port) {
                conn = &connections[i];
                break;
            }
        }
    }

    if (!conn) {
        serial_puts("[TCP] RX: no matching connection\n");
        return;
    }

    switch (conn->state) {
        case TCP_LISTEN:
            if (flags & TCP_SYN) {
                conn->remote_ip = src_ip;
                conn->remote_port = src_port;
                conn->ack = seq + 1;
                conn->seq = 2000;
                conn->state = TCP_SYN_RECEIVED;
                tcp_send_packet(conn, TCP_SYN | TCP_ACK, NULL, 0);
                conn->seq++;
            }
            break;

        case TCP_SYN_SENT:
            if ((flags & TCP_SYN) && (flags & TCP_ACK)) {
                conn->ack = seq + 1;
                conn->state = TCP_ESTABLISHED;
                tcp_send_packet(conn, TCP_ACK, NULL, 0);
                serial_puts("[TCP] Connected\n");
            }
            break;

        case TCP_SYN_RECEIVED:
            if (flags & TCP_ACK) {
                conn->state = TCP_ESTABLISHED;
                serial_puts("[TCP] Connection established\n");
            }
            break;

        case TCP_ESTABLISHED: {
            uint16_t data_offset = ((hdr->data_offset >> 4) & 0xF) * 4;
            if (data_offset > len) break; /* malformed */
            uint16_t data_len = len - data_offset;
            const uint8_t *payload = (const uint8_t *)packet + data_offset;

            /* Store received data in ring buffer */
            if (data_len > 0 && conn->recv_buf) {
                uint16_t space = TCP_RECV_BUF_SIZE - conn->recv_len;
                uint16_t to_store = data_len < space ? data_len : space;
                for (uint16_t i = 0; i < to_store; i++) {
                    conn->recv_buf[conn->recv_wpos] = payload[i];
                    conn->recv_wpos = (conn->recv_wpos + 1) % TCP_RECV_BUF_SIZE;
                }
                conn->recv_len += to_store;
                conn->ack = seq + data_len;
                tcp_send_packet(conn, TCP_ACK, NULL, 0);

                serial_puts("[TCP] Stored ");
                char sb[12]; int si = 0; uint16_t sv = to_store;
                if (sv == 0) sb[si++] = '0';
                else { char st[6]; int sti = 0; while (sv) { st[sti++] = '0' + sv % 10; sv /= 10; } while (sti) sb[si++] = st[--sti]; }
                sb[si] = '\0'; serial_puts(sb);
                serial_puts(" bytes (buf=");
                si = 0; sv = conn->recv_len;
                if (sv == 0) sb[si++] = '0';
                else { char st[6]; int sti = 0; while (sv) { st[sti++] = '0' + sv % 10; sv /= 10; } while (sti) sb[si++] = st[--sti]; }
                sb[si] = '\0'; serial_puts(sb);
                serial_puts(")\n");
            }

            if (flags & TCP_FIN) {
                conn->ack = seq + data_len + 1;
                tcp_send_packet(conn, TCP_ACK, NULL, 0);
                conn->state = TCP_CLOSE_WAIT;
                conn->remote_closed = 1;
                serial_puts("[TCP] FIN received, remote closed\n");
            }
            break;
        }

        default:
            break;
    }
}
