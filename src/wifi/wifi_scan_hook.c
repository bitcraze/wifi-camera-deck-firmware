/* The channel width of the APs found by a scan. The scan items of the SDK do
 * not have it, so it is read from the beacons and probe responses, on their
 * way through the SDK.
 *
 * For each of these frames, the prebuilt libqcc74x_fhost.a calls
 * rxu_mgt_ind_get_rssi() on the frame and then, in the same task and before
 * the frame is freed, wifi_mgmr_scan_beacon_save() with the scan item: once,
 * or once per BSSID for an AP that announces several in one beacon. The
 * linker puts the functions below in place of both (--wrap in
 * CMakeLists.txt). A frame that is not from the AP of the scan item is left
 * out, so if the SDK stops calling them in this way, the channels are not
 * known, and reported as 0. */

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "export/export_macsw.h"
#include "wifi_mgmr_ext.h"
#include "wifi_mgmr.h"

#include "wifi_channel.h"
#include "wifi_scan.h"

/* The MAC header and the fixed fields (timestamp, beacon interval,
 * capabilities) before the information elements. The same for a beacon and a
 * probe response. */
#define FRAME_IES_OFFSET (24u + 12u)
/* Address 3 of the MAC header, the BSSID of the AP that sent the frame. */
#define FRAME_BSSID_OFFSET 16u
/* The BSSIDs that an AP announces in one beacon differ in the last byte. */
#define BSSID_COMMON_LEN 5u

int8_t __real_rxu_mgt_ind_get_rssi(void *ind);
int __real_wifi_mgmr_scan_beacon_save(wifi_mgmr_scan_item_t *item);

/* The frame being handled. Only used in the SDK task that handles it. */
static void *s_frame;

int8_t __wrap_rxu_mgt_ind_get_rssi(void *ind)
{
    s_frame = ind;
    return __real_rxu_mgt_ind_get_rssi(ind);
}

int __wrap_wifi_mgmr_scan_beacon_save(wifi_mgmr_scan_item_t *item)
{
    if (s_frame != NULL) {
        const uint8_t *frame = (const uint8_t *)rxu_mgt_ind_get_payload(s_frame);
        const size_t len = rxu_mgt_ind_get_length(s_frame);
        if (len > FRAME_IES_OFFSET &&
            memcmp(&frame[FRAME_BSSID_OFFSET], item->bssid, BSSID_COMMON_LEN) == 0) {
            const wifi_channel_t channel =
                wifi_channel_of_ies(item->channel, &frame[FRAME_IES_OFFSET], len - FRAME_IES_OFFSET);
            wifi_scan_store_channel(item->bssid, item->rssi, channel);
        }
    }
    return __real_wifi_mgmr_scan_beacon_save(item);
}
