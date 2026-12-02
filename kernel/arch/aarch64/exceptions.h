/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef AARCH64_EXCEPTIONS_H
#define AARCH64_EXCEPTIONS_H

#include <stdint.h>

/* Register frame vectors.S pushes before calling exception_handler(). The
   offsets are mirrored by hand in that file (EXC_FRAME_BYTES and the stp
   offsets in exc_common), so change both together. */
typedef struct
{
    uint64_t x[31];
    uint64_t sp;      /* SP at the time of the exception */
    uint64_t elr;     /* address the exception returns to */
    uint64_t spsr;
    uint64_t esr;
    uint64_t far;
    uint64_t index;   /* which of the 16 vectors fired */
} exc_frame_t;

#define EXC_FRAME_BYTES 304   /* sizeof(exc_frame_t) rounded up to 16 */

/* Returns 0 if the exception was handled and the interrupted code should
   resume (at frame->elr, which the handler may have advanced), nonzero to
   halt. */
int exception_handler(exc_frame_t *frame);

#endif