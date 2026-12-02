/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef RTC_H
#define RTC_H

struct rtc_datetime
{
    unsigned int year;
    unsigned int month;
    unsigned int day;
    unsigned int hour;
    unsigned int minute;
    unsigned int second;
};

/* Formats the current CMOS RTC time as "HH:MM:SS\0" (24-hour) into buf,
   which must be at least 9 bytes. Reads the RTC directly on demand --
   no timer interrupt or tick counter involved, the chip already keeps
   wall-clock time on its own. */
void rtc_format_time(char *buf);

/* Reads a stable Gregorian calendar date and time from CMOS, including
   the century register at 0x32. Returns 1 only when all fields are
   present and valid; returns 0 rather than guessing a century when the
   CMOS does not provide a usable century value. */
int rtc_get_datetime(struct rtc_datetime *datetime);

#endif