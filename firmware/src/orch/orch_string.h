/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ORCH_STRING_H
#define ORCH_STRING_H
/* memset/memcpy/memcmp. A freestanding firmware build (ORCH_FREESTANDING)
 * supplies its own definitions ahead of ORCH in its translation unit. */
#ifdef ORCH_FREESTANDING
#ifndef NULL
#define NULL ((void *)0)
#endif
#else
#include <string.h>
#endif
#endif
