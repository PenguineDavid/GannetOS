/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifndef USER_SYS_H
#define USER_SYS_H

/* System call numbers: what an app puts in x8 before `svc #0`. Plain macros,
   no types, because user_stubs.S includes this file too. The app_api_t table
   handed to every app points each function at a stub that loads its number
   here and traps, so apps never see these. */
#define SYS_PUTS            0
#define SYS_PUTCHAR         1
#define SYS_PUTS_COL        2
#define SYS_FS_OPEN         3
#define SYS_FS_READ         4
#define SYS_FS_WRITE        5
#define SYS_FS_CLOSE        6
#define SYS_FS_STAT         7
#define SYS_FS_INODE_COUNT  8
#define SYS_FS_GET_PARENT   9
#define SYS_FS_DELETE       10
#define SYS_FS_MKDIR        11
#define SYS_FS_RMDIR        12
#define SYS_FS_RRMDR        13
#define SYS_FS_ISDIR        14
#define SYS_GETCHAR         15
#define SYS_READ_LINE       16
#define SYS_GET_TIME        17
#define SYS_HAS_STDIN       18
#define SYS_READ_STDIN      19
#define SYS_SPAWN_TASK      20
#define SYS_TASK_YIELD      21
#define SYS_EXIT_TASK       22
#define SYS_DNS_RESOLVE     23
#define SYS_ICMP_PING       24
#define SYS_HTTP_GET        25
#define SYS_TCP_CONNECT     26
#define SYS_TCP_SEND        27
#define SYS_TCP_RECV        28
#define SYS_TCP_CLOSE       29
#define SYS_TCP_STATE       30
#define SYS_SSH_PROBE       31
#define SYS_COUNT           32

/* Each stub is padded to this size. After the SYS_COUNT system call stubs
   comes one more, the task start stub: it calls the function in x3 and then
   exits the task with that function's return value. */
#define USER_STUB_SIZE      16

#endif