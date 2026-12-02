/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

/* Checks the HID boot-keyboard decoder in kernel/arch/aarch64/hid_keys.h,
   #included directly. The tables are 53 entries of hand-indexed characters
   where one slip puts the wrong symbol on a key, and the press detection
   must not retrigger a held key or lose a key when another is released. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../kernel/arch/aarch64/hid_keys.h"

static int failures = 0;

static void check(const char *name, int condition)
{
    printf("%s: %s\n", condition ? "PASS" : "FAIL", name);
    if (!condition)
    {
        failures++;
    }
}

static int press(hid_state_t *st, uint8_t mods, uint8_t k0, uint8_t k1, hid_event_t *ev)
{
    uint8_t rep[8] = {mods, 0, k0, k1, 0, 0, 0, 0};
    return hid_report(st, rep, ev);
}

static char ch(uint8_t mods, uint8_t usage)
{
    hid_state_t st;
    memset(&st, 0, sizeof(st));
    hid_event_t ev[HID_MAX_EVENTS];
    return press(&st, mods, usage, 0, ev) == 1 && ev[0].kind == HID_EV_CHAR ? (char)ev[0].value : '?';
}

int main(void)
{
    hid_state_t st;
    hid_event_t ev[HID_MAX_EVENTS];
    memset(&st, 0, sizeof(st));

    check("usage 0x04 is a", ch(0, 0x04) == 'a');
    check("usage 0x1D is z", ch(0, 0x1D) == 'z');
    check("shift makes a letter upper case", ch(HID_MOD_LSHIFT, 0x04) == 'A' && ch(HID_MOD_RSHIFT, 0x1D) == 'Z');
    check("digits 1 and 9 and 0 (usages 0x1E, 0x26, 0x27)",
          ch(0, 0x1E) == '1' && ch(0, 0x26) == '9' && ch(0, 0x27) == '0');
    check("shifted digit row", ch(HID_MOD_LSHIFT, 0x1E) == '!' && ch(HID_MOD_LSHIFT, 0x1F) == '@' &&
          ch(HID_MOD_LSHIFT, 0x20) == '#' && ch(HID_MOD_LSHIFT, 0x21) == '$' &&
          ch(HID_MOD_LSHIFT, 0x22) == '%' && ch(HID_MOD_LSHIFT, 0x23) == '^' &&
          ch(HID_MOD_LSHIFT, 0x24) == '&' && ch(HID_MOD_LSHIFT, 0x25) == '*' &&
          ch(HID_MOD_LSHIFT, 0x26) == '(' && ch(HID_MOD_LSHIFT, 0x27) == ')');
    check("Enter, Backspace, Space, Tab", ch(0, 0x28) == '\n' && ch(0, 0x2A) == '\b' &&
          ch(0, 0x2C) == ' ' && ch(0, 0x2B) == '\t');
    check("punctuation unshifted: - = [ ] \\ ; ' ` , . /",
          ch(0, 0x2D) == '-' && ch(0, 0x2E) == '=' && ch(0, 0x2F) == '[' && ch(0, 0x30) == ']' &&
          ch(0, 0x31) == '\\' && ch(0, 0x33) == ';' && ch(0, 0x34) == '\'' && ch(0, 0x35) == '`' &&
          ch(0, 0x36) == ',' && ch(0, 0x37) == '.' && ch(0, 0x38) == '/');
    check("punctuation shifted: _ + { } | : \" ~ < > ?",
          ch(HID_MOD_LSHIFT, 0x2D) == '_' && ch(HID_MOD_LSHIFT, 0x2E) == '+' &&
          ch(HID_MOD_LSHIFT, 0x2F) == '{' && ch(HID_MOD_LSHIFT, 0x30) == '}' &&
          ch(HID_MOD_LSHIFT, 0x31) == '|' && ch(HID_MOD_LSHIFT, 0x33) == ':' &&
          ch(HID_MOD_LSHIFT, 0x34) == '"' && ch(HID_MOD_LSHIFT, 0x35) == '~' &&
          ch(HID_MOD_LSHIFT, 0x36) == '<' && ch(HID_MOD_LSHIFT, 0x37) == '>' &&
          ch(HID_MOD_LSHIFT, 0x38) == '?');
    check("the non-US hash key (usage 0x32): # and ~", ch(0, 0x32) == '#' && ch(HID_MOD_LSHIFT, 0x32) == '~');
    check("Ctrl+C is the control character 3", ch(HID_MOD_LCTRL, 0x06) == 3);

    /* arrows and editing keys */
    memset(&st, 0, sizeof(st));
    check("Up arrow", press(&st, 0, 0x52, 0, ev) == 1 && ev[0].kind == HID_EV_KEY && ev[0].value == SHELL_KEY_UP);
    memset(&st, 0, sizeof(st));
    check("Left arrow", press(&st, 0, 0x50, 0, ev) == 1 && ev[0].value == SHELL_KEY_LEFT);
    memset(&st, 0, sizeof(st));
    check("Home, End, Delete", press(&st, 0, 0x4A, 0x4D, ev) == 2 &&
          ev[0].value == SHELL_KEY_HOME && ev[1].value == SHELL_KEY_END);
    memset(&st, 0, sizeof(st));
    check("Delete", press(&st, 0, 0x4C, 0, ev) == 1 && ev[0].value == SHELL_KEY_DEL);

    /* press detection */
    memset(&st, 0, sizeof(st));
    check("first report with 'a' held gives one event", press(&st, 0, 0x04, 0, ev) == 1);
    check("the identical report (key still held) gives none", press(&st, 0, 0x04, 0, ev) == 0);
    check("adding 'b' while 'a' is held gives only 'b'",
          press(&st, 0, 0x04, 0x05, ev) == 1 && ev[0].value == 'b');
    check("releasing 'a' while 'b' stays held gives nothing", press(&st, 0, 0x05, 0, ev) == 0);
    check("releasing everything gives nothing", press(&st, 0, 0, 0, ev) == 0);
    check("pressing 'a' again after release is a new press", press(&st, 0, 0x04, 0, ev) == 1);
    check("the same key moving to another slot is not a new press",
          press(&st, 0, 0, 0x04, ev) == 0);

    /* rollover error */
    memset(&st, 0, sizeof(st));
    press(&st, 0, 0x04, 0, ev);
    uint8_t phantom[8] = {0, 0, 1, 1, 1, 1, 1, 1};
    check("an all-0x01 report is ignored", hid_report(&st, phantom, ev) == 0);
    check("and does not forget what was held (no re-trigger afterwards)",
          press(&st, 0, 0x04, 0, ev) == 0);

    /* caps lock */
    memset(&st, 0, sizeof(st));
    press(&st, 0, 0x39, 0, ev);
    press(&st, 0, 0, 0, ev);
    check("Caps Lock makes letters upper case",
          press(&st, 0, 0x04, 0, ev) == 1 && ev[0].value == 'A');
    press(&st, 0, 0, 0, ev);
    check("Caps Lock plus Shift gives lower case",
          press(&st, HID_MOD_LSHIFT, 0x04, 0, ev) == 1 && ev[0].value == 'a');
    press(&st, 0, 0, 0, ev);
    check("Caps Lock does not affect digits",
          press(&st, 0, 0x1E, 0, ev) == 1 && ev[0].value == '1');
    press(&st, 0, 0, 0, ev);
    press(&st, 0, 0x39, 0, ev);
    press(&st, 0, 0, 0, ev);
    check("a second Caps Lock turns it off", press(&st, 0, 0x04, 0, ev) == 1 && ev[0].value == 'a');

    /* modifiers and unmapped keys make no events */
    memset(&st, 0, sizeof(st));
    check("a modifier alone makes no event", press(&st, HID_MOD_LSHIFT, 0, 0, ev) == 0);
    check("F1 (usage 0x3A) makes no event", press(&st, 0, 0x3A, 0, ev) == 0);
    check("two keys pressed in the same report both arrive in order",
          (press(&st, 0, 0, 0, ev), press(&st, 0, 0x04, 0x05, ev)) == 2 &&
          ev[0].value == 'a' && ev[1].value == 'b');

    return failures;
}