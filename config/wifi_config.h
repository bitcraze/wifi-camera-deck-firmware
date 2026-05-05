#pragma once

/*
 * Development WiFi defaults.
 *
 * For local testing, create ignored config/wifi_credentials.h with:
 *
 *   #pragma once
 *   #define CAMERA_DECK_WIFI_SSID "your-ssid"
 *   #define CAMERA_DECK_WIFI_PASSWORD "your-password"
 */
#if __has_include("wifi_credentials.h")
#include "wifi_credentials.h"
#endif

#ifndef CAMERA_DECK_WIFI_SSID
#define CAMERA_DECK_WIFI_SSID "camera-deck-dev"
#endif

#ifndef CAMERA_DECK_WIFI_PASSWORD
#define CAMERA_DECK_WIFI_PASSWORD "camera-deck-dev-password"
#endif
