#include "gnss_rmc.h"

#include <string.h>

static int digit(char character)
{
    return character >= '0' && character <= '9' ? character - '0' : -1;
}

static int hex_digit(char character)
{
    int value = digit(character);
    if (value >= 0) {
        return value;
    }
    if (character >= 'A' && character <= 'F') {
        return character - 'A' + 10;
    }
    return character >= 'a' && character <= 'f' ? character - 'a' + 10 : -1;
}

static int decimal_pair(const char *text)
{
    int tens = digit(text[0]);
    int ones = digit(text[1]);
    return tens >= 0 && ones >= 0 ? 10 * tens + ones : -1;
}

static int valid_utc(const char *text, size_t capacity)
{
    size_t length = strlen(text);
    if (length < 6 || length >= capacity) {
        return 0;
    }
    int hours = decimal_pair(text);
    int minutes = decimal_pair(text + 2);
    int seconds = decimal_pair(text + 4);
    if (hours < 0 || hours > 23 || minutes < 0 || minutes > 59 || seconds < 0 || seconds > 60) {
        return 0;
    }
    if (length == 6) {
        return 1;
    }
    if (text[6] != '.' || length == 7) {
        return 0;
    }
    for (size_t index = 7; index < length; ++index) {
        if (digit(text[index]) < 0) {
            return 0;
        }
    }
    return 1;
}

static int coordinate(const char *text, const char *hemisphere, size_t degree_digits,
                      int limit, char positive, char negative, double *result)
{
    if (strlen(text) < degree_digits + 2 || strlen(hemisphere) != 1 ||
        (hemisphere[0] != positive && hemisphere[0] != negative)) {
        return 0;
    }
    int degrees = 0;
    for (size_t index = 0; index < degree_digits; ++index) {
        int value = digit(text[index]);
        if (value < 0) {
            return 0;
        }
        degrees = 10 * degrees + value;
    }
    int whole_minutes = decimal_pair(text + degree_digits);
    if (whole_minutes < 0 || whole_minutes >= 60 || degrees > limit) {
        return 0;
    }
    double minutes = whole_minutes;
    const char *fraction = text + degree_digits + 2;
    if (*fraction != '\0') {
        if (*fraction++ != '.' || *fraction == '\0') {
            return 0;
        }
        double place = 0.1;
        for (; *fraction != '\0'; ++fraction) {
            int value = digit(*fraction);
            if (value < 0 || (degrees == limit && value != 0)) {
                return 0;
            }
            minutes += value * place;
            place *= 0.1;
        }
    }
    if (degrees == limit && whole_minutes != 0) {
        return 0;
    }
    double magnitude = degrees + minutes / 60.0;
    *result = hemisphere[0] == negative ? -magnitude : magnitude;
    return 1;
}

static GnssRmcResult parse_sentence(char *sentence, GnssRmcFix *fix)
{
    if (strncmp(sentence, "$GPRMC", 6) != 0 && strncmp(sentence, "$GNRMC", 6) != 0 &&
        strncmp(sentence, "$GBRMC", 6) != 0 && strncmp(sentence, "$BDRMC", 6) != 0) {
        return GNSS_RMC_IGNORED;
    }
    char *checksum = strchr(sentence, '*');
    if (sentence[6] != ',' || checksum == NULL || strlen(checksum) != 3) {
        return GNSS_RMC_INVALID;
    }
    int high = hex_digit(checksum[1]);
    int low = hex_digit(checksum[2]);
    unsigned int expected = 0;
    for (const char *cursor = sentence + 1; cursor != checksum; ++cursor) {
        expected ^= (unsigned char)*cursor;
    }
    if (high < 0 || low < 0 || expected != (unsigned int)(16 * high + low)) {
        return GNSS_RMC_INVALID;
    }
    *checksum = '\0';

    char *fields[13] = {sentence + 1};
    size_t count = 1;
    for (char *cursor = sentence + 1; *cursor != '\0'; ++cursor) {
        if (*cursor == ',') {
            *cursor = '\0';
            if (count == sizeof(fields) / sizeof(fields[0])) {
                break;
            }
            fields[count++] = cursor + 1;
        }
    }
    if (count < 10) {
        return GNSS_RMC_INVALID;
    }
    if (strcmp(fields[2], "V") == 0) {
        return GNSS_RMC_NO_FIX;
    }
    if (strcmp(fields[2], "A") != 0) {
        return GNSS_RMC_INVALID;
    }
    if (count == 13 && strcmp(fields[12], "N") == 0) {
        return GNSS_RMC_NO_FIX;
    }

    GnssRmcFix candidate = {0};
    if (!valid_utc(fields[1], sizeof(candidate.utc)) ||
        !coordinate(fields[3], fields[4], 2, 90, 'N', 'S', &candidate.latitude) ||
        !coordinate(fields[5], fields[6], 3, 180, 'E', 'W', &candidate.longitude)) {
        return GNSS_RMC_INVALID;
    }
    memcpy(candidate.utc, fields[1], strlen(fields[1]) + 1);
    *fix = candidate;
    return GNSS_RMC_FIX;
}

GnssRmcResult gnss_rmc_feed(GnssRmcReader *reader, unsigned char byte, GnssRmcFix *fix)
{
    if (byte == '$') {
        reader->sentence[0] = '$';
        reader->length = 1;
    } else if (reader->length != 0) {
        size_t length = reader->length;
        int after_cr = reader->sentence[length - 1] == '\r';
        if (byte == '\n') {
            reader->sentence[length - (after_cr ? 1U : 0U)] = '\0';
            reader->length = 0;
            return parse_sentence(reader->sentence, fix);
        }
        if (length == sizeof(reader->sentence) - 1 || after_cr ||
            (byte != '\r' && (byte < ' ' || byte > '~'))) {
            reader->length = 0;
            return GNSS_RMC_INVALID;
        }
        reader->sentence[reader->length++] = (char)byte;
    }
    return GNSS_RMC_PENDING;
}
