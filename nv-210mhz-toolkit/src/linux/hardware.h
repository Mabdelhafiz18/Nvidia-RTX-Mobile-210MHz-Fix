#ifndef HARDWARE_H
#define HARDWARE_H

#include <stdint.h>

#define TARGET_VENDOR_NVIDIA 0x10DEu
#define SUBSYS_VENDOR_DELL   0x1028u
#define AMPERE_DEV_MIN       0x2410u
#define AMPERE_DEV_MAX       0x25FFu
static inline int is_ampere_mobile_did(uint16_t did) {
    return (did >= AMPERE_DEV_MIN && did <= AMPERE_DEV_MAX);
}

static inline int is_turing_mobile_did(uint16_t did) {
    /* Verified Turing Mobile families: TU104/TU106 (RTX 2060/2070/2080/Super) + TU116 (GTX 1660 Ti Mobile) */
    return ((did >= 0x1E90u && did <= 0x1EF7u) ||
            (did >= 0x1F10u && did <= 0x1F55u) ||
            did == 0x2191u || did == 0x21D1u);
}

#endif
