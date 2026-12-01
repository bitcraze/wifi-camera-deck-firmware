/*
 * TEMPORARY: development WiFi credentials built into the firmware.
 * See wifi_dev_credentials.h for how to remove it.
 *
 * To use, create the ignored file config/wifi_credentials.h with:
 *
 *   #pragma once
 *   #define CAMERA_DECK_WIFI_SSID "your-ssid"
 *   #define CAMERA_DECK_WIFI_PASSWORD "your-password"
 *
 * and run `just clean build`.
 */
#include "wifi_dev_credentials.h"

#if __has_include("wifi_credentials.h")
#include "wifi_credentials.h"
#endif

#if defined(CAMERA_DECK_WIFI_SSID) && defined(CAMERA_DECK_WIFI_PASSWORD)
#include "consoleservice.h"
#include "wifi_conn.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

void wifi_dev_credentials_connect(void)
{
    static const char ssid[]     = CAMERA_DECK_WIFI_SSID;
    static const char password[] = CAMERA_DECK_WIFI_PASSWORD;
    int32_t           err;

    CONSOLE_INFO(WIFI, "Using the built-in development network");
    err = wifi_conn_set_ssid((const uint8_t *)ssid, strlen(ssid));
    if (err == 0) {
        err = wifi_conn_set_password(password, strlen(password));
    }
    if (err == 0) {
        err = wifi_conn_connect();
    }
    if (err != 0) {
        CONSOLE_ERROR(WIFI, "Joining the built-in development network failed (%ld)", (long)err);
    }
}
#else
void wifi_dev_credentials_connect(void)
{
}
#endif
