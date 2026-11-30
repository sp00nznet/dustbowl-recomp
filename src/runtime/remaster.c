/*
 * The remaster: Dustbowl's window is pcrecomp's shared presenter (runtime/present,
 * pcrecomp's docs/PRESENT.md); --classic leaves all of it out.
 *
 * The engine's Allegro/DX5 driver draws each frame into an offscreen surface
 * and blits it to the window's primary. native32 hands the host that blit
 * (native32_on_present_take): the frame goes to present_show instead, which
 * takes the game's window over the first time and scales the frame into it
 * with Direct3D 11:
 *
 *   window        resizable, its place remembered, the game's own shape
 *   F11, Alt+Enter  borderless fullscreen on the window's monitor, and back
 *   F12           scaling: sharp (sharp-bilinear), smooth, crt, nearest, integer
 *   F9            color: natural, vivid
 *   F10           the settings menu (a right-click on the bars too)
 *   dustbowl.ini  those settings, beside the program
 *
 * Allegro's windowed mouse is the cursor's place less the client's origin
 * (GetCursorPos, ClientToScreen), so GetCursorPos is answered with the screen
 * point whose client offset is the frame pixel under the real cursor. The
 * engine's own moves and sizes of the window are ignored once the presenter
 * has it, and F9-F12 and Alt+Enter come out of its message loop.
 *
 * The pad (an Xbox controller) is a pointer: either stick moves it, A is the
 * left button (walk, act), B the right (the next cursor mode, as in the
 * game), Y the middle, Start is Esc and Back is Tab (the inventory).
 */
#define COBJMACROS
#include "dustbowl.h"
#include <ddraw.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "present/present.h"
#include "present/present_int.h"   /* present_fit: where the picture is in the window */

int g_remaster = 1;
static present_frame g_frame;   /* the last one shown */

present_hooks present_title = {
    .name = "Dustbowl (recompiled)",
    .section = "display",
    .scale = PRESENT_SHARP,
    .shape_w = 16, .shape_h = 10,
};

/* ---- the frame ----------------------------------------------------------- */

static void pad_frame(void);

/* What the window would show: a blit can carry only a rectangle of the
 * frame, so each blit's rectangle is copied into a mirror of the window and
 * the mirror is what is shown.
 *
 * Shown on the window's own thread, not in the blit. Allegro's window belongs
 * to a thread of its own, and Allegro blits holding its graphics lock; the
 * presenter's first frame takes the window over (styles, place, procedure),
 * which sends that thread messages, and Allegro's procedure answers some of
 * them by taking the same lock: the two threads waited on each other. So the
 * blit posts WM_PRESENT_FRAME and the window thread's PeekMessageA (below)
 * shows the mirror. */
#define WM_PRESENT_FRAME (WM_APP + 0x2B1)
static uint8_t* g_mirror;
static int g_mw, g_mh, g_mbpp;
static CRITICAL_SECTION g_mirror_cs;
static volatile LONG g_frame_due;

static int take(void* surface, int version, const void* src_rect) {
    HWND w = dustbowl_window();
    IDirectDrawSurface7* s7 = NULL;
    if (!w) return 0;
    if (version == 7) {
        s7 = (IDirectDrawSurface7*)surface;
        IDirectDrawSurface7_AddRef(s7);
    } else {
        IUnknown_QueryInterface((IUnknown*)surface, &IID_IDirectDrawSurface7, (void**)&s7);
    }
    if (!s7) return 0;
    DDSURFACEDESC2 d;
    memset(&d, 0, sizeof d);
    d.dwSize = sizeof d;
    int shown = 0;
    if (SUCCEEDED(IDirectDrawSurface7_Lock(s7, NULL, &d, DDLOCK_WAIT | DDLOCK_READONLY, NULL))) {
        int bpp = d.ddpfPixelFormat.dwRGBBitCount;
        if (bpp == 16 || bpp == 32) {
            int mw = (int)d.dwWidth, mh = (int)d.dwHeight, bytes = bpp / 8;
            RECT r = { 0, 0, mw, mh };
            EnterCriticalSection(&g_mirror_cs);
            if (!g_mirror || mw != g_mw || mh != g_mh || bpp != g_mbpp) {   /* new: all of it */
                free(g_mirror);
                g_mirror = (uint8_t*)malloc((size_t)mw * mh * bytes);
                g_mw = mw, g_mh = mh, g_mbpp = bpp;
            } else if (src_rect) {
                IntersectRect(&r, &r, (const RECT*)src_rect);
            }
            for (int y = r.top; g_mirror && y < r.bottom; y++)
                memcpy(g_mirror + ((size_t)y * mw + r.left) * bytes,
                       (const uint8_t*)d.lpSurface + (size_t)y * d.lPitch + (size_t)r.left * bytes,
                       (size_t)(r.right - r.left) * bytes);
            if (g_mirror) {
                present_frame f = { g_mirror, mw, mh, bpp, mw * bytes, NULL, 0, 0 };   /* square pixels */
                g_frame = f;
                dustbowl_frame(g_mirror, mw, mh, bpp);   /* --shot, --record (host.c) */
                shown = g_remaster;
            }
            LeaveCriticalSection(&g_mirror_cs);
        }
        IDirectDrawSurface7_Unlock(s7, NULL);
    }
    IDirectDrawSurface7_Release(s7);
    if (shown && !InterlockedExchange(&g_frame_due, 1)) PostMessageA(w, WM_PRESENT_FRAME, 0, 0);
    return shown;
}

/* On the window's thread: the mirror, copied out under its lock (Allegro may
 * be blitting), then to the presenter with the machine given up. */
static void show_frame(HWND w) {
    static uint8_t* px;
    static size_t cap;
    present_frame f;
    InterlockedExchange(&g_frame_due, 0);
    EnterCriticalSection(&g_mirror_cs);
    f = g_frame;
    size_t n = (size_t)f.pitch * f.h;
    if (f.px && n > cap) { free(px); px = (uint8_t*)malloc(cap = n); }
    if (f.px && px) memcpy(px, f.px, n);
    LeaveCriticalSection(&g_mirror_cs);
    if (!f.px || !px) return;
    f.px = px;
    int held = mach_release();
    present_show(w, &f);
    mach_reacquire(held);
    pad_frame();
}

/* A client point of the game's window in frame pixels, held to the picture. */
static POINT to_frame(HWND w, POINT p) {
    int cw, ch;
    present_rect r;
    if (!g_present_owns_window || w != dustbowl_window() || g_frame.w <= 0) return p;
    present_client(&cw, &ch);
    present_fit(cw, ch, &g_frame, g_present.scale, &r);
    int dw = r.right - r.left, dh = r.bottom - r.top;
    if (dw <= 0 || dh <= 0) return p;
    p.x = (LONG)((long long)(p.x - r.left) * g_frame.w / dw);
    p.y = (LONG)((long long)(p.y - r.top) * g_frame.h / dh);
    p.x = p.x < 0 ? 0 : p.x >= g_frame.w ? g_frame.w - 1 : p.x;
    p.y = p.y < 0 ? 0 : p.y >= g_frame.h ? g_frame.h - 1 : p.y;
    return p;
}

/* ---- the game's window calls, once the presenter has the window ---------- */

#define OWNED(h) (g_present_owns_window && (HWND)(uintptr_t)(h) == dustbowl_window())

/* The real cursor's frame pixel, as a screen point over the client's origin. */
static void shim_GetCursorPos(void) {
    POINT* p = (POINT*)(uintptr_t)ARG(0);
    HWND w = dustbowl_window();
    g_eax = GetCursorPos(p);
    if (g_eax && p && w && g_present_owns_window) {
        POINT c = *p, o = { 0, 0 };
        ScreenToClient(w, &c);
        c = to_frame(w, c);
        ClientToScreen(w, &o);
        p->x = o.x + c.x, p->y = o.y + c.y;
    }
    g_esp += 4 + 4;
}

/* And back: the engine puts the cursor at a frame pixel (mouse.SetPosition). */
static void shim_SetCursorPos(void) {
    HWND w = dustbowl_window();
    int x = (int)ARG(0), y = (int)ARG(1);
    if (w && g_present_owns_window && g_frame.w > 0) {
        POINT o = { 0, 0 };
        int cw, ch;
        present_rect r;
        ClientToScreen(w, &o);
        present_client(&cw, &ch);
        present_fit(cw, ch, &g_frame, g_present.scale, &r);
        x = o.x + r.left + (x - o.x) * (r.right - r.left) / g_frame.w;
        y = o.y + r.top + (y - o.y) * (r.bottom - r.top) / g_frame.h;
    }
    g_eax = SetCursorPos(x, y);
    g_esp += 4 + 2 * 4;
}

/* Allegro's window belongs to its own thread, and moving it sends that thread
 * messages its (lifted) window procedure answers: the real call is made with
 * the machine given up, as native32's bridge does for an import, or the two
 * threads wait on each other. The arguments are read first. */
static void shim_MoveWindow(void) {
    HWND w = (HWND)(uintptr_t)ARG(0);
    int x = ARG(1), y = ARG(2), cx = ARG(3), cy = ARG(4);
    BOOL repaint = ARG(5), r = TRUE;
    if (!OWNED(w)) {
        int held = mach_release();
        r = MoveWindow(w, x, y, cx, cy, repaint);
        mach_reacquire(held);
    }
    g_eax = r;
    g_esp += 4 + 6 * 4;
}

static void shim_SetWindowPos(void) {
    HWND w = (HWND)(uintptr_t)ARG(0), after = (HWND)(uintptr_t)ARG(1);
    int x = ARG(2), y = ARG(3), cx = ARG(4), cy = ARG(5);
    UINT flags = ARG(6);
    BOOL r = TRUE;
    if (!OWNED(w)) {
        int held = mach_release();
        r = SetWindowPos(w, after, x, y, cx, cy, flags);
        mach_reacquire(held);
    }
    g_eax = r;
    g_esp += 4 + 7 * 4;
}

/* The engine reads the mouse buttons and the keyboard through DirectInput,
 * whose devices only deliver while their window is the foreground one, and
 * only once Allegro has acquired them again after it came to the front: a
 * real click on the presenter's window never reached the game. So
 * native32's synthetic DirectInput is on (remaster_start), and fed here from
 * the window's real input messages, which Allegro's window thread reads
 * through this PeekMessageA: the OS input is real, only its reader differs.
 * The cursor's place is GetCursorPos (above). */
/* When the engine sees a click. AGS works out which GUI control is under the
 * mouse each frame and acts on a press only for the control it found then;
 * Allegro's windowed mouse is updated from its window thread, which runs
 * lifted code under native32's one machine lock, so it can be a frame or two
 * behind. A press that comes with a jump of the cursor (netlab's clicks, a
 * fast flick, the pad's A) was judged against the old place and dropped, and
 * a press and release inside one frame of drawing were never seen at all.
 * So a press waits until the cursor has been still for BUTTON_SETTLE_MS, and
 * a click is held down for at least BUTTON_HOLD_MS. */
#define BUTTON_SETTLE_MS 100
#define BUTTON_HOLD_MS 80
static DWORD g_moved_at, g_btn_down_at[3];
static VOID CALLBACK button_timer(PVOID arg, BOOLEAN unused) {
    (void)unused;
    native32_input_button((int)(intptr_t)arg & 3, (int)(intptr_t)arg >> 2);
}
static void button_at(int b, int down, DWORD delay) {
    HANDLE t;
    if (!delay || !CreateTimerQueueTimer(&t, NULL, button_timer, (PVOID)(intptr_t)(b | down << 2),
                                         delay, 0, WT_EXECUTEONLYONCE))
        native32_input_button(b, down);
}
static void button(int b, int down) {
    DWORD now = GetTickCount();
    if (down) {
        DWORD still = now - g_moved_at, wait = still < BUTTON_SETTLE_MS ? BUTTON_SETTLE_MS - still : 0;
        g_btn_down_at[b] = now + wait;
        button_at(b, 1, wait);
    } else {
        DWORD due = g_btn_down_at[b] + BUTTON_HOLD_MS;
        button_at(b, 0, (LONG)(due - now) > 0 ? due - now : 0);
    }
}

static void feed_input(const MSG* m) {
    static int log = -1;
    if (log < 0) log = getenv("DUSTBOWL_LOG_INPUT") != NULL;
    if (log && m->message != WM_MOUSEMOVE && m->message >= WM_KEYFIRST && m->message <= WM_MOUSELAST)
        printf("[input] msg 0x%04X wp 0x%X lp 0x%08lX\n", m->message, (unsigned)m->wParam, (unsigned long)m->lParam);
    switch (m->message) {
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: button(0, 1); break;
    case WM_LBUTTONUP: button(0, 0); break;
    case WM_RBUTTONDOWN: case WM_RBUTTONDBLCLK: button(1, 1); break;
    case WM_RBUTTONUP: button(1, 0); break;
    case WM_MBUTTONDOWN: case WM_MBUTTONDBLCLK: button(2, 1); break;
    case WM_MBUTTONUP: button(2, 0); break;
    case WM_MOUSEWHEEL: native32_input_mouse(0, 0, (short)HIWORD(m->wParam)); break;
    case WM_MOUSEMOVE: g_moved_at = GetTickCount(); break;
    case WM_KEYDOWN: case WM_SYSKEYDOWN: case WM_KEYUP: case WM_SYSKEYUP: {
        int dik = (int)((m->lParam >> 16) & 0x7F) | (m->lParam & (1 << 24) ? 0x80 : 0);
        if (m->message == WM_KEYDOWN || m->message == WM_SYSKEYDOWN) {
            if (!(m->lParam & (1 << 30))) native32_input_key(dik, 1);   /* not the repeats */
        } else {
            native32_input_key(dik, 0);
        }
        break;
    }
    }
}

/* F9-F12, Alt+Enter and the menu's right-click are the presenter's alone,
 * and WM_PRESENT_FRAME is the host's (take). Allegro's window thread reads
 * its messages here. */
static void shim_PeekMessageA(void) {
    MSG* m = (MSG*)(uintptr_t)ARG(0);
    HWND h = (HWND)(uintptr_t)ARG(1);
    UINT lo = ARG(2), hi = ARG(3), how = ARG(4);
    for (;;) {
        /* Without the machine: PeekMessage delivers sent messages (a change of
         * focus), and Allegro's procedure, run from inside it, can wait on a
         * lock the main thread holds while that thread waits for the machine. */
        int held = mach_release();
        BOOL r = PeekMessageA(m, h, lo, hi, how);
        mach_reacquire(held);
        g_eax = r;
        if (!g_eax) break;
        if (m->message == WM_PRESENT_FRAME) {
            if (!(how & PM_REMOVE)) PeekMessageA(m, m->hwnd, WM_PRESENT_FRAME, WM_PRESENT_FRAME, PM_REMOVE);
            show_frame(m->hwnd);
            continue;
        }
        if (!(how & PM_REMOVE)) break;
        if (!present_takes_message(m)) {
            if (g_remaster && m->hwnd == dustbowl_window()) feed_input(m);
            break;
        }
        held = mach_release();
        TranslateMessage(m);
        DispatchMessageA(m);
        mach_reacquire(held);
    }
    g_esp += 4 + 5 * 4;
}

/* Allegro's window thread peeks with PM_NOREMOVE and takes each message with
 * GetMessageA: the same filtering. It waits, so the machine is given up. */
static void shim_GetMessageA(void) {
    MSG* m = (MSG*)(uintptr_t)ARG(0);
    HWND h = (HWND)(uintptr_t)ARG(1);
    UINT lo = ARG(2), hi = ARG(3);
    BOOL r;
    int held;
    for (;;) {
        held = mach_release();
        r = GetMessageA(m, h, lo, hi);
        mach_reacquire(held);
        if (r <= 0) break;
        if (m->message == WM_PRESENT_FRAME) { show_frame(m->hwnd); continue; }
        if (!present_takes_message(m)) {
            if (g_remaster && m->hwnd == dustbowl_window()) feed_input(m);
            break;
        }
        held = mach_release();
        TranslateMessage(m);
        DispatchMessageA(m);
        mach_reacquire(held);
    }
    g_eax = (uint32_t)r;
    g_esp += 4 + 4 * 4;
}

native32_shim_t g_remaster_shims[] = {
    { "GetCursorPos", shim_GetCursorPos },
    { "SetCursorPos", shim_SetCursorPos },
    { "MoveWindow", shim_MoveWindow },
    { "SetWindowPos", shim_SetWindowPos },
    { "PeekMessageA", shim_PeekMessageA },
    { "GetMessageA", shim_GetMessageA },
};
int g_remaster_nshims = sizeof g_remaster_shims / sizeof g_remaster_shims[0];

/* ---- the pad ------------------------------------------------------------- */

int g_pad_on = 1;
static double g_px = -1, g_py = -1;   /* the pad's pointer, in frame pixels */
static unsigned g_held;

/* The pointer is the real cursor (Allegro reads it), moved to the frame pixel. */
static void pad_cursor(void) {
    HWND w = dustbowl_window();
    POINT o = { 0, 0 };
    int cw, ch;
    present_rect r;
    if (!w) return;
    ClientToScreen(w, &o);
    present_client(&cw, &ch);
    present_fit(cw, ch, &g_frame, g_present.scale, &r);
    SetCursorPos(o.x + r.left + (int)(g_px * (r.right - r.left) / g_frame.w),
                 o.y + r.top + (int)(g_py * (r.bottom - r.top) / g_frame.h));
}

static void pad_button(unsigned down, unsigned up, unsigned bit, int b) {
    if ((down | up) & bit) button(b, (down & bit) != 0);
}

static void pad_key(unsigned down, unsigned up, unsigned bit, int dik) {
    if ((down | up) & bit) native32_input_key(dik, (down & bit) != 0);
}

/* Once a frame, on the window's thread. The buttons go to native32's
 * synthetic DirectInput, as the mouse's do; the pointer is the real cursor,
 * moved only while the game's window is in front. */
static void pad_frame(void) {
    present_pad p;
    HWND w = dustbowl_window();
    if (!g_pad_on || !w || !present_pad_read(&p)) return;
    const double dz = 0.2;
    double sx = fabs(p.lx) > fabs(p.rx) ? p.lx : p.rx, sy = fabs(p.ly) > fabs(p.ry) ? p.ly : p.ry;
    if (g_px < 0) g_px = g_frame.w / 2.0, g_py = g_frame.h / 2.0;
    if (fabs(sx) > dz || fabs(sy) > dz) {
        double k = g_frame.w / 160.0;   /* a full stick crosses the picture in about 2.5 s */
        g_px += sx * fabs(sx) * k, g_py += sy * fabs(sy) * k;
        g_px = g_px < 0 ? 0 : g_px > g_frame.w - 1 ? g_frame.w - 1 : g_px;
        g_py = g_py < 0 ? 0 : g_py > g_frame.h - 1 ? g_frame.h - 1 : g_py;
        if (GetForegroundWindow() == w) pad_cursor();
    }
    unsigned b = p.buttons, down = b & ~g_held, up = g_held & ~b;
    if ((down & (PRESENT_PAD_A | PRESENT_PAD_B | PRESENT_PAD_Y)) && GetForegroundWindow() == w) pad_cursor();
    pad_button(down, up, PRESENT_PAD_A, 0);
    pad_button(down, up, PRESENT_PAD_B, 1);
    pad_button(down, up, PRESENT_PAD_Y, 2);
    pad_key(down, up, PRESENT_PAD_START, 0x01);   /* DIK_ESCAPE */
    pad_key(down, up, PRESENT_PAD_BACK, 0x0F);    /* DIK_TAB */
    g_held = b;
}

/* ---- start --------------------------------------------------------------- */

void remaster_start(void) {
    InitializeCriticalSection(&g_mirror_cs);
    if (g_remaster) native32_input_synthetic(1);   /* fed by feed_input and the pad */
    native32_on_present_take(take);   /* the mirror, in --classic too (for --shot) */
    if (!g_remaster) return;
    g_pad_on = present_ini_int("display", "pad", 1) != 0;
    present_dpi_aware();   /* the window's real pixels: the picture is drawn at them */
}
