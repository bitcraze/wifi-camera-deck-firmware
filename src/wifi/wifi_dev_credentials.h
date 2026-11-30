#pragma once

/*
 * TEMPORARY: development WiFi credentials built into the firmware.
 *
 * Remove when no longer needed: delete wifi_dev_credentials.c/.h and the
 * lines marked "TEMPORARY: dev credentials" in wifi.c.
 */

/**
 * @brief Join the network from the ignored config/wifi_credentials.h, if it
 * exists. Does nothing when the file is missing. Call from the WiFi event
 * task after wifi_conn_set_ready().
 */
void wifi_dev_credentials_connect(void);
