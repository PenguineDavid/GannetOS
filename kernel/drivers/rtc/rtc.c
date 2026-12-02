/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "kernel/drivers/rtc/rtc.h"
#include "asm/io.h"
#include <stdint.h>

#define CMOS_INDEX 0x70
#define CMOS_DATA 0x71

static uint8_t cmos_read(uint8_t reg)
{
    outb(CMOS_INDEX, reg);
    return inb(CMOS_DATA);
}

static int rtc_update_in_progress(void)
{
    return cmos_read(0x0A) & 0x80;
}

static uint8_t bcd_to_bin(uint8_t v)
{
    return (uint8_t)((v & 0x0F) + ((v >> 4) * 10));
}

static int decode_cmos_value(uint8_t value, int binary_mode,
                             unsigned int *decoded)
{
    if (!binary_mode)
    {
        if ((value & 0x0F) > 9 || ((value >> 4) & 0x0F) > 9)
        {
            return 0;
        }
        value = bcd_to_bin(value);
    }
    *decoded = value;
    return 1;
}

static void rtc_read_raw(uint8_t *hour, uint8_t *min, uint8_t *sec)
{
    uint8_t s, m, h, last_s, last_m, last_h;

    /* The RTC can be mid-update when read, which would return a garbled
       in-flux value. Standard technique: wait for any in-progress update
       to finish, read all three fields, then read them again -- if they
       don't match, an update happened in between and we retry. */
    do
    {
        while (rtc_update_in_progress())
        {
        }
        s = cmos_read(0x00);
        m = cmos_read(0x02);
        h = cmos_read(0x04);

        while (rtc_update_in_progress())
        {
        }
        last_s = cmos_read(0x00);
        last_m = cmos_read(0x02);
        last_h = cmos_read(0x04);
    } while (s != last_s || m != last_m || h != last_h);

    uint8_t status_b = cmos_read(0x0B);
    if (!(status_b & 0x04)) /* bit clear = values are in BCD, not binary */
    {
        s = bcd_to_bin(s);
        m = bcd_to_bin(m);
        h = (uint8_t)(bcd_to_bin(h & 0x7F) | (h & 0x80));
    }
    if (!(status_b & 0x02))
    {
        uint8_t is_pm = h & 0x80;
        h = (uint8_t)((h & 0x7F) % 12);
        if (is_pm)
        {
            h = (uint8_t)(h + 12);
        }
    }

    *hour = h;
    *min = m;
    *sec = s;
}

int rtc_get_datetime(struct rtc_datetime *datetime)
{
    if (!datetime)
    {
        return 0;
    }

    uint8_t second, minute, hour, day, month, year, century;
    uint8_t last_second, last_minute, last_hour, last_day, last_month;
    uint8_t last_year, last_century;
    do
    {
        while (rtc_update_in_progress())
        {
        }
        second = cmos_read(0x00);
        minute = cmos_read(0x02);
        hour = cmos_read(0x04);
        day = cmos_read(0x07);
        month = cmos_read(0x08);
        year = cmos_read(0x09);
        century = cmos_read(0x32);

        while (rtc_update_in_progress())
        {
        }
        last_second = cmos_read(0x00);
        last_minute = cmos_read(0x02);
        last_hour = cmos_read(0x04);
        last_day = cmos_read(0x07);
        last_month = cmos_read(0x08);
        last_year = cmos_read(0x09);
        last_century = cmos_read(0x32);
    } while (second != last_second || minute != last_minute ||
             hour != last_hour || day != last_day || month != last_month ||
             year != last_year || century != last_century);

    uint8_t status_b = cmos_read(0x0B);
    int binary_mode = (status_b & 0x04) != 0;
    unsigned int decoded_second, decoded_minute, decoded_hour;
    unsigned int decoded_day, decoded_month, decoded_year, decoded_century;
    if (!decode_cmos_value(second, binary_mode, &decoded_second) ||
        !decode_cmos_value(minute, binary_mode, &decoded_minute) ||
        !decode_cmos_value((uint8_t)(hour & 0x7F), binary_mode, &decoded_hour) ||
        !decode_cmos_value(day, binary_mode, &decoded_day) ||
        !decode_cmos_value(month, binary_mode, &decoded_month) ||
        !decode_cmos_value(year, binary_mode, &decoded_year) ||
        !decode_cmos_value(century, binary_mode, &decoded_century))
    {
        return 0;
    }

    if (!(status_b & 0x02))
    {
        decoded_hour %= 12;
        if (hour & 0x80)
        {
            decoded_hour += 12;
        }
    }
    if (decoded_century < 19 || decoded_century > 99 ||
        decoded_year > 99 ||
        decoded_month < 1 || decoded_month > 12 ||
        decoded_hour > 23 || decoded_minute > 59 || decoded_second > 59)
    {
        return 0;
    }

    static const uint8_t days_in_month[] = {
        31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31
    };
    unsigned int full_year = decoded_century * 100 + decoded_year;
    unsigned int month_days = days_in_month[decoded_month - 1];
    if (decoded_month == 2 &&
        (full_year % 400 == 0 ||
         (full_year % 4 == 0 && full_year % 100 != 0)))
    {
        month_days++;
    }
    if (decoded_day < 1 || decoded_day > month_days)
    {
        return 0;
    }

    struct rtc_datetime parsed = {
        full_year, decoded_month, decoded_day,
        decoded_hour, decoded_minute, decoded_second
    };
    *datetime = parsed;
    return 1;
}

void rtc_format_time(char *buf)
{
    uint8_t h, m, s;
    rtc_read_raw(&h, &m, &s);
    buf[0] = (char)('0' + h / 10);
    buf[1] = (char)('0' + h % 10);
    buf[2] = ':';
    buf[3] = (char)('0' + m / 10);
    buf[4] = (char)('0' + m % 10);
    buf[5] = ':';
    buf[6] = (char)('0' + s / 10);
    buf[7] = (char)('0' + s % 10);
    buf[8] = '\0';
}