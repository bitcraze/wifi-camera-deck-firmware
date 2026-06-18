#include "udp_registration.h"

#include <assert.h>

static void enqueue_registration(struct netconn *conn, struct netbuf *buf, uint32_t addr, u16_t port)
{
    buf->addr.addr = addr;
    buf->port      = port;
    buf->deleted   = false;
    conn->queue[conn->queue_len++] = buf;
}

err_t netconn_recv(struct netconn *conn, struct netbuf **new_buf)
{
    conn->recv_count++;
    if (conn->queue_pos < conn->queue_len) {
        *new_buf = conn->queue[conn->queue_pos++];
        return ERR_OK;
    }

    *new_buf = NULL;
    return conn->empty_err;
}

ip_addr_t *netbuf_fromaddr(struct netbuf *buf)
{
    return &buf->addr;
}

u16_t netbuf_fromport(struct netbuf *buf)
{
    return buf->port;
}

void netbuf_delete(struct netbuf *buf)
{
    buf->deleted = true;
}

static void test_polling_sets_netconn_nonblocking(void)
{
    struct netconn conn = {0};

    udp_registration_enable_polling(&conn);

    assert(netconn_is_nonblocking(&conn));
}

static void test_polling_drains_queued_registrations_and_keeps_latest_client(void)
{
    struct netconn conn = {
        .empty_err = ERR_WOULDBLOCK,
    };
    struct netbuf old_registration;
    struct netbuf new_registration;
    udp_client_endpoint_t client = {0};

    enqueue_registration(&conn, &old_registration, 0x0a000001, 49152);
    enqueue_registration(&conn, &new_registration, 0x0a000002, 49153);

    udp_registration_result_t result = udp_registration_poll_latest(&conn, &client, NULL);

    assert(result == UDP_REGISTRATION_RECEIVED);
    assert(client.addr.addr == 0x0a000002);
    assert(client.port == 49153);
    assert(old_registration.deleted);
    assert(new_registration.deleted);
    assert(conn.recv_count == 3);
}

static void test_polling_without_packet_keeps_existing_client(void)
{
    struct netconn conn = {
        .empty_err = ERR_WOULDBLOCK,
    };
    udp_client_endpoint_t client = {
        .addr = {.addr = 0x0a000001},
        .port = 49152,
    };

    udp_registration_result_t result = udp_registration_poll_latest(&conn, &client, NULL);

    assert(result == UDP_REGISTRATION_NONE);
    assert(client.addr.addr == 0x0a000001);
    assert(client.port == 49152);
    assert(conn.recv_count == 1);
}

static void test_polling_timeout_without_packet_keeps_existing_client(void)
{
    struct netconn conn = {
        .empty_err = ERR_TIMEOUT,
    };
    udp_client_endpoint_t client = {
        .addr = {.addr = 0x0a000001},
        .port = 49152,
    };

    udp_registration_result_t result = udp_registration_poll_latest(&conn, &client, NULL);

    assert(result == UDP_REGISTRATION_NONE);
    assert(client.addr.addr == 0x0a000001);
    assert(client.port == 49152);
    assert(conn.recv_count == 1);
}

static void test_polling_error_after_registration_does_not_mutate_client(void)
{
    struct netconn conn = {
        .empty_err = ERR_ARG,
    };
    struct netbuf registration;
    udp_client_endpoint_t client = {
        .addr = {.addr = 0x0a000001},
        .port = 49152,
    };

    enqueue_registration(&conn, &registration, 0x0a000002, 49153);

    udp_registration_result_t result = udp_registration_poll_latest(&conn, &client, NULL);

    assert(result == UDP_REGISTRATION_ERROR);
    assert(client.addr.addr == 0x0a000001);
    assert(client.port == 49152);
    assert(registration.deleted);
    assert(conn.recv_count == 2);
}

static void test_polling_is_bounded_and_keeps_latest_registration_within_budget(void)
{
    struct netconn conn = {
        .empty_err = ERR_WOULDBLOCK,
    };
    struct netbuf registrations[UDP_REGISTRATION_MAX_POLL_PACKETS + 2];
    udp_client_endpoint_t client = {0};

    for (u16_t i = 0; i < UDP_REGISTRATION_MAX_POLL_PACKETS + 2; i++) {
        enqueue_registration(&conn, &registrations[i], 0x0a000001 + i, 49152 + i);
    }

    udp_registration_result_t result = udp_registration_poll_latest(&conn, &client, NULL);

    assert(result == UDP_REGISTRATION_RECEIVED);
    assert(client.addr.addr == 0x0a000001 + UDP_REGISTRATION_MAX_POLL_PACKETS - 1);
    assert(client.port == 49152 + UDP_REGISTRATION_MAX_POLL_PACKETS - 1);
    assert(conn.recv_count == UDP_REGISTRATION_MAX_POLL_PACKETS);
}

int main(void)
{
    test_polling_sets_netconn_nonblocking();
    test_polling_drains_queued_registrations_and_keeps_latest_client();
    test_polling_without_packet_keeps_existing_client();
    test_polling_timeout_without_packet_keeps_existing_client();
    test_polling_error_after_registration_does_not_mutate_client();
    test_polling_is_bounded_and_keeps_latest_registration_within_budget();
    return 0;
}
