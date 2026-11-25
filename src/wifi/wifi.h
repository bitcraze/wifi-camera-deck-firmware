#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define WIFI_NETWORK_NAME_MAX_LEN 32

struct netif;

void wifi_init(void);
void wifi_start(void);
bool wifi_get_connected(void);
bool wifi_get_network_ready(void);
int32_t wifi_set_auto_reconnect(bool enable);
int32_t wifi_get_auto_reconnect(bool *enable);
/* Stores the network and starts joining it. */
int32_t wifi_set_network(const char *name, const char *password);
/* The network the deck is set to join, which it isn't necessarily on. */
int32_t wifi_get_network_name(char *name, size_t size);
/* Starts a scan for APs. -EBUSY if a scan is running, -EAGAIN if the WiFi
 * could not start it now, for example during the scan of a join. The scan
 * state is notified on the path wifi.scan_state. */
int32_t wifi_start_scan(void);
/* A wifi_scan_state_t value from wifi_scan.h. */
int32_t wifi_get_scan_state(uint8_t *state);
/* The number of APs found by the last scan, 0 unless the scan is done. */
int32_t wifi_get_scan_count(uint8_t *count);
/* One AP of the last scan, encoded as described in wifi_scan.h.
 * -EAGAIN if no scan is done, -ERANGE if index is not below the count. */
int32_t wifi_get_scan_result(size_t index, uint8_t *buf, size_t size, size_t *len);
/* The station interface, NULL until the WiFi firmware has created it */
struct netif *wifi_get_netif(void);

/* SDK callout, called by the WiFi firmware on network events.*/
void wifi_event_handler(uint32_t code);
