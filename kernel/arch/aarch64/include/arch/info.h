/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef ARCH_INFO_H
#define ARCH_INFO_H

/* Human-readable name of this architecture, as shown by the `ver` command. */
#define ARCH_NAME "aarch64"

/* How the architecture is written in prose, as `ver` shows it. */
#define ARCH_TITLE "Aarch64"

/* GV, the general version: the OS feature set this architecture has. Every
   architecture carries its own GV, because an architecture can lack features
   the others already have. A feature release such as 0.1.1 (the string fix
   update) is a GV, and an architecture with that GV has that feature set.
   aarch64 only has the 0.0.1 feature set so far: no networking (there is no
   network driver, so name lookups fail), no interrupts and no window
   manager. */
#define ARCH_GV "0.0.1"

/* AV, the architecture version: the semantic version (major.minor.patch) of
   this architecture's implementation. It is separate from the GV. It starts
   at 0.0.1 with the architecture's first release; when the GV's major or
   minor digit goes up and this architecture adopts that feature set, the same
   digit of the AV is incremented. The patch digit is independent and is
   bumped for fixes confined to this architecture.
   aarch64 is a new architecture, so it starts at 0.0.1. */
#define ARCH_VERSION "0.0.1"

#endif