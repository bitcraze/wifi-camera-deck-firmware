#pragma once

#include <stdbool.h>
#include <lwip/api.h>

typedef struct {
    ip_addr_t addr;
    u16_t     port;
} udp_client_endpoint_t;

typedef enum {
    UDP_REGISTRATION_RECEIVED,
    UDP_REGISTRATION_NONE,
    UDP_REGISTRATION_ERROR,
} udp_registration_result_t;

#define UDP_REGISTRATION_MAX_POLL_PACKETS 8U

void udp_registration_enable_polling(struct netconn *conn);
bool udp_client_endpoint_equal(const udp_client_endpoint_t *left,
                               const udp_client_endpoint_t *right);
udp_registration_result_t udp_registration_receive(struct netconn *conn,
                                                   udp_client_endpoint_t *client,
                                                   err_t *err_out);
udp_registration_result_t udp_registration_poll_latest(struct netconn *conn,
                                                       udp_client_endpoint_t *client,
                                                       err_t *err_out);
