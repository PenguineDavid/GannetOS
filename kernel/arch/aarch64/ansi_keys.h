/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef ANSI_KEYS_H
#define ANSI_KEYS_H

#include <stdint.h>
#include "../../drivers/keyboard/keyboard.h"

/* Turns the byte stream from a serial terminal into the same two events the
   PS/2 keyboard driver gives the shell: a plain character, or one of the
   SHELL_KEY_* codes. A terminal sends arrow keys, Home, End and Delete as
   escape sequences (ESC [ A, ESC O A, ESC [ 3 ~ ...), which must never leak
   into the command line as stray characters, and an unrecognised sequence
   must be swallowed whole rather than half-printed. Pure logic, no hardware:
   hosttest/test_aarch64_ansi_keys.c includes this header. */

#define ANSI_NONE 0   /* byte consumed, nothing to report yet */
#define ANSI_CHAR 1   /* *out is a plain byte */
#define ANSI_KEY  2   /* *out is a SHELL_KEY_* code */

typedef struct
{
    uint8_t state;    /* 0 normal, 1 after ESC, 2 inside ESC [, 3 after ESC O */
    uint16_t param;   /* first numeric parameter of a CSI sequence */
    uint8_t in_extra; /* set once a ';' ended the first parameter */
} ansi_state_t;

static inline int ansi_final_key(uint8_t c)
{
    switch (c)
    {
    case 'A': return SHELL_KEY_UP;
    case 'B': return SHELL_KEY_DOWN;
    case 'C': return SHELL_KEY_RIGHT;
    case 'D': return SHELL_KEY_LEFT;
    case 'H': return SHELL_KEY_HOME;
    case 'F': return SHELL_KEY_END;
    default:  return 0;
    }
}

static inline int ansi_feed(ansi_state_t *s, uint8_t c, int *out)
{
    switch (s->state)
    {
    case 0:
        if (c == 0x1B)
        {
            s->state = 1;
            return ANSI_NONE;
        }
        *out = c;
        return ANSI_CHAR;

    case 1:
        if (c == '[')
        {
            s->state = 2;
            s->param = 0;
            s->in_extra = 0;
            return ANSI_NONE;
        }
        if (c == 'O')
        {
            s->state = 3;
            return ANSI_NONE;
        }
        if (c == 0x1B)
        {
            return ANSI_NONE;           /* ESC ESC: stay armed */
        }
        s->state = 0;                    /* a lone ESC: drop it, keep the byte */
        *out = c;
        return ANSI_CHAR;

    case 2:
        if (c >= '0' && c <= '9')
        {
            if (!s->in_extra && s->param < 1000)
            {
                s->param = (uint16_t)(s->param * 10 + (c - '0'));
            }
            return ANSI_NONE;
        }
        if (c == ';')
        {
            s->in_extra = 1;
            return ANSI_NONE;
        }
        if (c >= 0x40 && c <= 0x7E)      /* final byte ends the sequence */
        {
            s->state = 0;
            int key = 0;
            if (c == '~')
            {
                switch (s->param)
                {
                case 1: case 7: key = SHELL_KEY_HOME; break;
                case 3:         key = SHELL_KEY_DEL;  break;
                case 4: case 8: key = SHELL_KEY_END;  break;
                default: break;
                }
            }
            else
            {
                key = ansi_final_key(c);
            }
            if (key)
            {
                *out = key;
                return ANSI_KEY;
            }
            return ANSI_NONE;
        }
        s->state = 0;                    /* malformed: abandon the sequence */
        return ANSI_NONE;

    default:                             /* 3: ESC O x */
        s->state = 0;
        {
            int key = ansi_final_key(c);
            if (key)
            {
                *out = key;
                return ANSI_KEY;
            }
        }
        return ANSI_NONE;
    }
}

#endif