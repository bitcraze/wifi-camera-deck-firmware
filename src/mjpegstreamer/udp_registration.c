#include "udp_registration.h"

void udp_registration_enable_polling(struct netconn *conn)
{
    netconn_set_nonblocking(conn, true);
}

bool udp_client_endpoint_equal(const udp_client_endpoint_t *left,
                               const udp_client_endpoint_t *right)
{
    return left->port == right->port &&
           ip_addr_cmp(&left->addr, &right->addr);
}

udp_registration_result_t udp_registration_receive(struct netconn *conn,
                                                   udp_client_endpoint_t *client,
                                                   err_t *err_out)
{
    struct netbuf *inbuf = NULL;
    err_t          err   = netconn_recv(conn, &inbuf);

    if (err_out != NULL) {
        *err_out = err;
    }

    if (err == ERR_OK && inbuf != NULL) {
        client->addr = *netbuf_fromaddr(inbuf);
        client->port = netbuf_fromport(inbuf);
        netbuf_delete(inbuf);
        return UDP_REGISTRATION_RECEIVED;
    }

    if (err == ERR_WOULDBLOCK || err == ERR_TIMEOUT) {
        return UDP_REGISTRATION_NONE;
    }

    if (inbuf != NULL) {
        netbuf_delete(inbuf);
    }

    return UDP_REGISTRATION_ERROR;
}

udp_registration_result_t udp_registration_poll_latest(struct netconn *conn,
                                                       udp_client_endpoint_t *client,
                                                       err_t *err_out)
{
    bool                  received_any = false;
    udp_client_endpoint_t latest_client = *client;

    for (uint32_t i = 0; i < UDP_REGISTRATION_MAX_POLL_PACKETS; i++) {
        udp_registration_result_t result = udp_registration_receive(conn, &latest_client, err_out);
        if (result == UDP_REGISTRATION_RECEIVED) {
            received_any = true;
            continue;
        }

        if (result == UDP_REGISTRATION_NONE && received_any) {
            *client = latest_client;
            return UDP_REGISTRATION_RECEIVED;
        }

        return result;
    }

    if (received_any) {
        *client = latest_client;
        return UDP_REGISTRATION_RECEIVED;
    }

    return UDP_REGISTRATION_NONE;
}
