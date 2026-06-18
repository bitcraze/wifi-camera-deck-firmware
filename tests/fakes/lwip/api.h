#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

typedef uint8_t  u8_t;
typedef uint16_t u16_t;
typedef int8_t   err_t;

#define ERR_OK         0
#define ERR_TIMEOUT    -3
#define ERR_WOULDBLOCK -7
#define ERR_ARG        -16

#define NETCONN_FLAG_NON_BLOCKING 0x02

typedef struct {
    uint32_t addr;
} ip_addr_t;

#define ip_addr_cmp(addr1, addr2) ((addr1)->addr == (addr2)->addr)

struct netbuf {
    ip_addr_t addr;
    u16_t     port;
    bool      deleted;
};

struct netconn {
    u8_t          flags;
    struct netbuf *queue[16];
    size_t        queue_len;
    size_t        queue_pos;
    size_t        recv_count;
    err_t         empty_err;
};

#define netconn_set_flags(conn, set_flags) \
    do { (conn)->flags = (u8_t)((conn)->flags | (set_flags)); } while (0)
#define netconn_clear_flags(conn, clr_flags) \
    do { (conn)->flags = (u8_t)((conn)->flags & (u8_t)(~(clr_flags) & 0xff)); } while (0)
#define netconn_set_nonblocking(conn, val) \
    do { \
        if (val) { \
            netconn_set_flags((conn), NETCONN_FLAG_NON_BLOCKING); \
        } else { \
            netconn_clear_flags((conn), NETCONN_FLAG_NON_BLOCKING); \
        } \
    } while (0)
#define netconn_is_nonblocking(conn) (((conn)->flags & NETCONN_FLAG_NON_BLOCKING) != 0)

err_t netconn_recv(struct netconn *conn, struct netbuf **new_buf);
ip_addr_t *netbuf_fromaddr(struct netbuf *buf);
u16_t netbuf_fromport(struct netbuf *buf);
void netbuf_delete(struct netbuf *buf);
