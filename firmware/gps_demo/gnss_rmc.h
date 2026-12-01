#ifndef GNSS_RMC_H
#define GNSS_RMC_H

#include <stddef.h>

typedef enum {
    GNSS_RMC_PENDING,
    GNSS_RMC_IGNORED,
    GNSS_RMC_INVALID,
    GNSS_RMC_NO_FIX,
    GNSS_RMC_FIX,
} GnssRmcResult;

typedef struct {
    char utc[16];
    double latitude;
    double longitude;
} GnssRmcFix;

typedef struct {
    char sentence[128];
    size_t length;
} GnssRmcReader;

GnssRmcResult gnss_rmc_feed(GnssRmcReader *reader, unsigned char byte, GnssRmcFix *fix);

#endif
