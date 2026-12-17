/* Tells a wrong WPA3 password from the other ways a join can fail.
 *
 * An AP that does not accept the password answers the last step of the WPA3
 * authentication (SAE confirm) with the status "challenge failed", and may
 * also disconnect the station. The status code of the SDK depends on which of
 * the two comes first, and is the same as for a disconnect by the AP for any
 * other reason, see wifi_conn_password_rejected().
 *
 * The SDK gives the authentication frames to sme_external_auth_mgmt_rx() of
 * wpa_supplicant. The linker puts the function below in its place (--wrap in
 * CMakeLists.txt). If the SDK stops calling it, a wrong WPA3 password is
 * sometimes reported as another failure. */

#include <stddef.h>
#include <stdint.h>

#include "wifi_conn.h"

/* The authentication frame: three 16 bit little endian fields after the MAC
 * header. */
#define AUTH_ALGORITHM_OFFSET 24u
#define AUTH_TRANSACTION_OFFSET 26u
#define AUTH_STATUS_OFFSET 28u
#define AUTH_FIXED_LEN 30u

#define AUTH_ALGORITHM_SAE 3u
#define AUTH_TRANSACTION_CONFIRM 2u
#define AUTH_STATUS_CHALLENGE_FAILED 15u

struct wpa_supplicant;

void __real_sme_external_auth_mgmt_rx(struct wpa_supplicant *wpa_s, const uint8_t *frame, size_t len);

static uint16_t read_u16(const uint8_t *data)
{
    return (uint16_t)(data[0] | (data[1] << 8));
}

void __wrap_sme_external_auth_mgmt_rx(struct wpa_supplicant *wpa_s, const uint8_t *frame, size_t len)
{
    if (len >= AUTH_FIXED_LEN && read_u16(&frame[AUTH_ALGORITHM_OFFSET]) == AUTH_ALGORITHM_SAE &&
        read_u16(&frame[AUTH_TRANSACTION_OFFSET]) == AUTH_TRANSACTION_CONFIRM &&
        read_u16(&frame[AUTH_STATUS_OFFSET]) == AUTH_STATUS_CHALLENGE_FAILED) {
        wifi_conn_password_rejected();
    }
    __real_sme_external_auth_mgmt_rx(wpa_s, frame, len);
}
