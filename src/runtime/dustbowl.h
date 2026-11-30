/* dustbowl.h - what the host's files share: host.c (the process, the frames,
 * scripted input) and remaster.c (the presenter's window, the pad). */
#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>

#include "native32.h"

/* A shim's arguments: the guest's stack, past the return address. */
#define ARG(n) MEM32(g_esp + 4 + 4 * (n))

/* host.c */
extern volatile LONG g_frames;   /* frames presented */
HWND dustbowl_window(void);      /* the game's window (Allegro's, class AllegroWindow), or NULL */
void dustbowl_frame(const uint8_t* px, int w, int h, int bpp);   /* the window's picture, each frame */

/* remaster.c: the presenter's window, the pad (--classic: none of it) */
extern int g_remaster;
extern int g_pad_on;
extern native32_shim_t g_remaster_shims[];
extern int g_remaster_nshims;
void remaster_start(void);   /* after native32_init */
