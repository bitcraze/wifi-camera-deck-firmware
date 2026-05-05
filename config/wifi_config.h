#pragma once

/*
 * Development WiFi defaults.
 *
 * For local testing, create ignored config/wifi_credentials.h with:
 *
 *   #pragma once
 *   #define OWL_WIFI_SSID "your-ssid"
 *   #define OWL_WIFI_PASSWORD "your-password"
 */
#if __has_include("wifi_credentials.h")
#include "wifi_credentials.h"
#endif

#ifndef OWL_WIFI_SSID
#define OWL_WIFI_SSID "owl-dev"
#endif

#ifndef OWL_WIFI_PASSWORD
#define OWL_WIFI_PASSWORD "owl-dev-password"
#endif
