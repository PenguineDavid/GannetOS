/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef HID_KEYS_H
#define HID_KEYS_H

#include <stdint.h>
#include "../../drivers/keyboard/keyboard.h"

/* Turns USB HID boot-protocol keyboard reports into the same two events the
   shell understands: a character or a SHELL_KEY_* code. A boot report is 8
   bytes: a modifier bitmap, a reserved byte, then up to six keys currently
   held, as HID usage IDs. Keys are reported while held, not when pressed, so
   a press is a usage that is in this report and was not in the last. US
   layout. Pure logic: hosttest/test_aarch64_hid_keys.c includes this. */

#define HID_MOD_LCTRL  0x01
#define HID_MOD_LSHIFT 0x02
#define HID_MOD_RCTRL  0x10
#define HID_MOD_RSHIFT 0x20

#define HID_EV_CHAR 1
#define HID_EV_KEY  2

typedef struct
{
    uint8_t kind;   /* HID_EV_CHAR or HID_EV_KEY */
    int value;      /* the character, or a SHELL_KEY_* code */
    uint8_t usage;  /* the HID usage that produced it, for key repeat */
} hid_event_t;

typedef struct
{
    uint8_t prev[8];
    uint8_t caps;   /* Caps Lock toggled on */
} hid_state_t;

#define HID_MAX_EVENTS 6

/* Characters for usages 0x04..0x38, unshifted then shifted. */
static const char hid_plain[] =
    "abcdefghijklmnopqrstuvwxyz1234567890\n\x1b\b\t -=[]\\#;'`,./";
static const char hid_shifted[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ!@#$%^&*()\n\x1b\b\t _+{}|~:\"~<>?";

static inline int hid_usage_special(uint8_t usage)
{
    switch (usage)
    {
    case 0x4A: return SHELL_KEY_HOME;
    case 0x4C: return SHELL_KEY_DEL;
    case 0x4D: return SHELL_KEY_END;
    case 0x4F: return SHELL_KEY_RIGHT;
    case 0x50: return SHELL_KEY_LEFT;
    case 0x51: return SHELL_KEY_DOWN;
    case 0x52: return SHELL_KEY_UP;
    default:   return 0;
    }
}

/* Decodes one usage with the given modifiers. Returns 0 if it produces no
   event (Caps Lock itself, function keys, modifiers, anything unmapped). */
static inline int hid_decode(hid_state_t *st, uint8_t mods, uint8_t usage, hid_event_t *ev)
{
    int special = hid_usage_special(usage);
    if (special)
    {
        ev->kind = HID_EV_KEY;
        ev->value = special;
        ev->usage = usage;
        return 1;
    }
    if (usage == 0x39)
    {
        st->caps ^= 1u;
        return 0;
    }
    if (usage < 0x04 || usage > 0x38)
    {
        return 0;
    }
    int shift = (mods & (HID_MOD_LSHIFT | HID_MOD_RSHIFT)) != 0;
    int ctrl = (mods & (HID_MOD_LCTRL | HID_MOD_RCTRL)) != 0;
    int idx = usage - 0x04;
    char c;
    if (usage <= 0x1D)
    {
        /* Letters: Caps Lock flips shift. */
        c = (shift ^ st->caps) ? hid_shifted[idx] : hid_plain[idx];
        if (ctrl)
        {
            c = (char)(hid_plain[idx] & 0x1F);
        }
    }
    else
    {
        c = shift ? hid_shifted[idx] : hid_plain[idx];
    }
    ev->kind = HID_EV_CHAR;
    ev->value = (unsigned char)c;
    ev->usage = usage;
    return 1;
}

/* Feeds one 8-byte report; writes the new key presses to out[] (at most
   HID_MAX_EVENTS) and returns how many. A report whose key bytes are all 1
   means "too many keys held" and is ignored entirely, so the previous state
   survives it. */
static inline int hid_report(hid_state_t *st, const uint8_t rep[8], hid_event_t *out)
{
    int rollover = 1;
    for (int i = 2; i < 8; i++)
    {
        if (rep[i] != 0x01)
        {
            rollover = 0;
        }
    }
    if (rollover)
    {
        return 0;
    }

    int n = 0;
    for (int i = 2; i < 8; i++)
    {
        uint8_t usage = rep[i];
        if (usage < 0x04)
        {
            continue;               /* empty slot or error code */
        }
        int was_down = 0;
        for (int j = 2; j < 8; j++)
        {
            if (st->prev[j] == usage)
            {
                was_down = 1;
            }
        }
        if (!was_down && n < HID_MAX_EVENTS)
        {
            if (hid_decode(st, rep[0], usage, &out[n]))
            {
                n++;
            }
        }
    }
    for (int i = 0; i < 8; i++)
    {
        st->prev[i] = rep[i];
    }
    return n;
}

#endif