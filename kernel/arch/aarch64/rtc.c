/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* aarch64 implementation of kernel/drivers/rtc/rtc.h. A Raspberry Pi has no
   battery-backed clock, so there is no wall-clock time to read until it is
   fetched from the network. Say so instead of inventing a time. */

#include "kernel/drivers/rtc/rtc.h"

void rtc_format_time(char *buf)
{
    const char *none = "--:--:--";
    int i = 0;
    for (; none[i]; i++)
    {
        buf[i] = none[i];
    }
    buf[i] = '\0';
}

int rtc_get_datetime(struct rtc_datetime *datetime)
{
    datetime->year = datetime->month = datetime->day = 0;
    datetime->hour = datetime->minute = datetime->second = 0;
    return 0;
}