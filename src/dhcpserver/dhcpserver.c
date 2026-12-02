#include "dhcpserver.h"

#include <errno.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"
#include <lwip/ip_addr.h>
#include <lwip/pbuf.h>
#include <lwip/tcpip.h>
#include <lwip/udp.h>

#include "consoleservice.h"

/* The longest request read: the 576 bytes every DHCP client may send, less
 * the IP and UDP headers. Options past it are not read. */
#define DHCPSERVER_REQUEST_MAX_LEN 548u

_Static_assert(sizeof(TickType_t) == 4, "now_s() takes 32-bit ticks");

/* Used in the lwIP thread, or with the lwIP core lock held. */
static struct udp_pcb *s_pcb;
static struct netif *s_netif;
static dhcpmessage_server_t s_server;
static uint8_t s_request[DHCPSERVER_REQUEST_MAX_LEN];
static uint8_t s_reply[DHCPMESSAGE_REPLY_LEN];

/* Seconds since boot, without the wrap of the tick count after 49 days. */
static uint32_t now_s(void)
{
    TimeOut_t time;

    vTaskSetTimeOutState(&time);
    const uint64_t ticks = ((uint64_t)(uint32_t)time.xOverflowCount << 32) | time.xTimeOnEntering;
    return (uint32_t)(ticks / configTICK_RATE_HZ);
}

static void on_receive(void *arg, struct udp_pcb *pcb, struct pbuf *p, const ip_addr_t *addr, u16_t port)
{
    dhcpmessage_reply_t reply;
    ip_addr_t to;

    (void)arg;
    (void)addr;
    (void)port;
    const u16_t len = pbuf_copy_partial(p, s_request, sizeof(s_request), 0);
    pbuf_free(p);
    dhcpmessage_handle(&s_server, s_request, len, now_s(), s_reply, sizeof(s_reply), &reply);
    if (reply.len == 0 || s_netif == NULL) {
        return;
    }

    struct pbuf *out = pbuf_alloc(PBUF_TRANSPORT, (u16_t)reply.len, PBUF_RAM);
    if (out == NULL) {
        return;
    }
    (void)pbuf_take(out, s_reply, (u16_t)reply.len);
    IP_ADDR4(&to, reply.to[0], reply.to[1], reply.to[2], reply.to[3]);
    const err_t err = udp_sendto_if(pcb, out, &to, DHCPMESSAGE_CLIENT_PORT, s_netif);
    pbuf_free(out);

    if (err != ERR_OK) {
        CONSOLE_WARN(NET, "DHCP reply not sent (%d)", err);
    } else if (reply.new_lease) {
        CONSOLE_INFO(NET, "Gave %u.%u.%u.%u to %02x:%02x:%02x:%02x:%02x:%02x", reply.address[0],
                     reply.address[1], reply.address[2], reply.address[3], reply.mac[0], reply.mac[1],
                     reply.mac[2], reply.mac[3], reply.mac[4], reply.mac[5]);
    }
}

/* Called with the lwIP core lock held. */
static void stop_locked(void)
{
    if (s_pcb != NULL) {
        udp_remove(s_pcb);
        s_pcb = NULL;
    }
    s_netif = NULL;
}

int32_t dhcpserver_start(struct netif *netif, const dhcpmessage_config_t *config)
{
    int32_t err = 0;

    if (netif == NULL || config == NULL) {
        return -EINVAL;
    }
    LOCK_TCPIP_CORE();
    stop_locked();
    dhcpmessage_init(&s_server, config);
    s_pcb = udp_new_ip_type(IPADDR_TYPE_V4);
    if (s_pcb == NULL) {
        err = -ENOMEM;
    } else if (udp_bind(s_pcb, IP_ADDR_ANY, DHCPMESSAGE_SERVER_PORT) != ERR_OK) {
        udp_remove(s_pcb);
        s_pcb = NULL;
        err = -EADDRINUSE;
    } else {
        /* Only the clients of this link */
        udp_bind_netif(s_pcb, netif);
        udp_recv(s_pcb, on_receive, NULL);
        s_netif = netif;
    }
    UNLOCK_TCPIP_CORE();
    return err;
}

void dhcpserver_stop(void)
{
    LOCK_TCPIP_CORE();
    stop_locked();
    UNLOCK_TCPIP_CORE();
}
