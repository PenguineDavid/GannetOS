/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef ARCH_INFO_H
#define ARCH_INFO_H

/* Human-readable name of this architecture, as shown by the `ver` command. */
#define ARCH_NAME "x86_64"

/* How the architecture is written in prose, as `ver` shows it. */
#define ARCH_TITLE "x86_64"

/* GV, the general version: the OS feature set this architecture has. Every
   architecture carries its own GV, because an architecture can lack features
   the others already have. A feature release such as 0.1.1 (the string fix
   update) is a GV, and an architecture with that GV has that feature set.
   x86_64 has the full current feature set of GV 0.2.0. */
#define ARCH_GV "0.2.0"

/* AV, the architecture version: the semantic version (major.minor.patch) of
   this architecture's implementation. It is separate from the GV. It starts
   at 0.0.1 with the architecture's first release; when the GV's major or
   minor digit goes up and this architecture adopts that feature set, the same
   digit of the AV is incremented. The patch digit is independent and is
   bumped for fixes confined to this architecture.
   x86_64 was first released with the 0.2.0 feature set. */
#define ARCH_VERSION "0.0.1"

#endif