#include "gnss_rmc.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static const char gps_frame[] =
    "$GPRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W*6A\r\n";

static GnssRmcResult feed_text(GnssRmcReader *reader, const char *text, GnssRmcFix *fix)
{
    GnssRmcResult result = GNSS_RMC_PENDING;
    for (; *text != '\0'; ++text) {
        result = gnss_rmc_feed(reader, (unsigned char)*text, fix);
    }
    return result;
}

static GnssRmcResult feed_payload(GnssRmcReader *reader, const char *payload, GnssRmcFix *fix)
{
    unsigned int checksum = 0;
    for (const char *cursor = payload; *cursor != '\0'; ++cursor) {
        checksum ^= (unsigned char)*cursor;
    }
    char frame[128];
    int length = snprintf(frame, sizeof(frame), "$%s*%02x\n", payload, checksum);
    assert(length > 0 && (size_t)length < sizeof(frame));
    return feed_text(reader, frame, fix);
}

static void test_known_fix_and_fragmentation(void)
{
    for (size_t split = 0; split < strlen(gps_frame); ++split) {
        GnssRmcReader reader = {0};
        GnssRmcFix fix = {0};
        for (size_t index = 0; index < split; ++index) {
            assert(gnss_rmc_feed(&reader, (unsigned char)gps_frame[index], &fix) == GNSS_RMC_PENDING);
        }
        assert(feed_text(&reader, gps_frame + split, &fix) == GNSS_RMC_FIX);
        assert(strcmp(fix.utc, "123519") == 0);
        assert(fabs(fix.latitude - 48.1173) < 1e-7);
        assert(fabs(fix.longitude - 11.5166666667) < 1e-7);
    }
}

static void test_talkers_and_hemispheres(void)
{
    const char *payloads[] = {
        "GNRMC,235959.50,A,3456.789,S,12345.678,W,,,011226,,,A,V",
        "GBRMC,235959.50,A,3456.789,S,12345.678,W,,,011226,,,A",
        "BDRMC,235959.50,A,3456.789,S,12345.678,W,,,011226,,",
    };
    GnssRmcReader reader = {0};
    GnssRmcFix fix = {0};
    for (size_t index = 0; index < sizeof(payloads) / sizeof(payloads[0]); ++index) {
        assert(feed_payload(&reader, payloads[index], &fix) == GNSS_RMC_FIX);
        assert(strcmp(fix.utc, "235959.50") == 0);
        assert(fabs(fix.latitude + 34.9464833333) < 1e-7);
        assert(fabs(fix.longitude + 123.7613) < 1e-7);
    }
    assert(feed_payload(&reader, "GPRMC,000000,A,9000,N,18000,W,,,011226,,", &fix) == GNSS_RMC_FIX);
    assert(fix.latitude == 90.0 && fix.longitude == -180.0);
}

static void test_no_fix_and_ignored_frames(void)
{
    GnssRmcReader reader = {0};
    GnssRmcFix fix = {0};
    assert(feed_payload(&reader, "GNRMC,,V,,,,,,,011226,,,N", &fix) == GNSS_RMC_NO_FIX);
    assert(feed_payload(&reader, "GNRMC,000000,A,0000,N,00000,E,,,011226,,,N", &fix) == GNSS_RMC_NO_FIX);
    assert(feed_payload(&reader, "GNGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,", &fix)
        == GNSS_RMC_IGNORED);
    assert(fix.utc[0] == '\0' && fix.latitude == 0.0 && fix.longitude == 0.0);
}

static void test_malformed_frames(void)
{
    const char *payloads[] = {
        "GPRMC,123519,A,4807.038,N,01131.000,E",
        "GPRMC,246000,A,4807.038,N,01131.000,E,,,011226,,",
        "GPRMC,123519.,A,4807.038,N,01131.000,E,,,011226,,",
        "GPRMC,123519,X,4807.038,N,01131.000,E,,,011226,,",
        "GPRMC,123519,A,4860,N,01131.000,E,,,011226,,",
        "GPRMC,123519,A,9000.001,N,01131.000,E,,,011226,,",
        "GPRMC,123519,A,4807.038,N,18100.000,E,,,011226,,",
        "GPRMC,123519,A,4807.038,E,01131.000,E,,,011226,,",
        "GPRMC,123519,A,4807.NaN,N,01131.000,E,,,011226,,",
    };
    GnssRmcReader reader = {0};
    GnssRmcFix fix = {0};
    assert(feed_text(&reader, gps_frame, &fix) == GNSS_RMC_FIX);
    for (size_t index = 0; index < sizeof(payloads) / sizeof(payloads[0]); ++index) {
        assert(feed_payload(&reader, payloads[index], &fix) == GNSS_RMC_INVALID);
    }
    assert(feed_text(&reader, "$GPRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W*60\n", &fix)
        == GNSS_RMC_INVALID);
    assert(feed_text(&reader, "$GPRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W\n", &fix)
        == GNSS_RMC_INVALID);
    assert(strcmp(fix.utc, "123519") == 0);
    assert(fabs(fix.latitude - 48.1173) < 1e-7);
}

static void test_stream_resynchronization(void)
{
    GnssRmcReader reader = {0};
    GnssRmcFix fix = {0};
    assert(feed_text(&reader, "noise\r\n$GPRMC,1235", &fix) == GNSS_RMC_PENDING);
    assert(feed_text(&reader, gps_frame, &fix) == GNSS_RMC_FIX);
    assert(feed_text(&reader, "$GNRMC,", &fix) == GNSS_RMC_PENDING);
    assert(gnss_rmc_feed(&reader, '\0', &fix) == GNSS_RMC_INVALID);
    assert(feed_text(&reader, "$", &fix) == GNSS_RMC_PENDING);
    for (size_t index = 1; index < sizeof(reader.sentence) - 1; ++index) {
        assert(gnss_rmc_feed(&reader, 'x', &fix) == GNSS_RMC_PENDING);
    }
    assert(gnss_rmc_feed(&reader, 'x', &fix) == GNSS_RMC_INVALID);
    assert(feed_text(&reader, gps_frame, &fix) == GNSS_RMC_FIX);
}

int main(void)
{
    test_known_fix_and_fragmentation();
    test_talkers_and_hemispheres();
    test_no_fix_and_ignored_frames();
    test_malformed_frames();
    test_stream_resynchronization();
    puts("PASS: 5 GNSS RMC test groups");
    return 0;
}
