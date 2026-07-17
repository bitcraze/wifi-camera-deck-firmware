#include "uartlink.h"

typedef char uartlink_endpoint_has_pointer_alignment[
    (_Alignof(uartlink_link_endpoint_t) >= _Alignof(void *)) ? 1 : -1];

int main(void)
{
    uartlink_link_endpoint_t endpoint;
    const uartlink_target_config_t config = {
        .min_link_version = UARTLINK_LINK_VERSION_1,
        .max_link_version = UARTLINK_LINK_VERSION_1,
        .link_mtu = 64u,
    };
    (void)uartlink_target_init(&endpoint, &config);
    return 0;
}
