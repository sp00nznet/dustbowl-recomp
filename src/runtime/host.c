/*
 * Dustbowl (Vagabond Dog, 2015; the Steam release) - static recompilation host.
 *
 * Dustbowl.exe is the Adventure Game Studio 3.3.3 engine with the game's data
 * appended. The engine is lifted whole and runs on pcrecomp's runtime/native32
 * as a 32-bit host: the PE part (work/Dustbowl.exe, cut by setup) is mapped at
 * its own base 0x00400000 and reported as the installed game\Dustbowl.exe,
 * whose appended data the engine reads itself. Every import goes to the real
 * Windows DLL, DirectDraw to native32's (the engine's Allegro/DX5 driver,
 * picked in gamecsetup.cfg by setup). agsteam.dll, the game's Steam plugin,
 * loads natively. What is here is only what is specific to this game:
 *
 *  - saves: the engine's "Saved Games" folder answered with saves\ beside the
 *    program, so the original's saves are never touched;
 *  - --shot and --record from the frames it presents, scripted input, the
 *    watchdog and the fault report.
 *
 * Linked at /BASE:0x60000000 (CMakeLists.txt) so the guest's
 * 0x00400000..0x00387000 is free when the image is mapped.
 */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <ddraw.h>
#include <psapi.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "native32.h"
#include "recomp_trace.h"
#include "dustbowl.h"
#include "present/present.h"

#define EXE_BASE 0x00400000u

static native32_module_t g_mods[] = { { "Dustbowl.exe", EXE_BASE } };
static char g_game_dir[MAX_PATH], g_work_dir[MAX_PATH];
static DWORD g_watchdog_s;
static void record_close(void);

static void shim_MessageBoxA(void) {
    const char* text = ARG(1) ? (const char*)(uintptr_t)ARG(1) : "";
    const char* cap = ARG(2) ? (const char*)(uintptr_t)ARG(2) : "";
    fprintf(stderr, "[messagebox] %s: %s\n", cap, text);
    uint32_t b = ARG(3) & MB_TYPEMASK;
    g_eax = (b == MB_YESNO || b == MB_YESNOCANCEL) ? IDNO
          : (b == MB_RETRYCANCEL || b == MB_OKCANCEL) ? IDCANCEL
          : b == MB_ABORTRETRYIGNORE ? IDABORT : IDOK;
    g_esp += 4 + 4 * 4;
}

static void shim_OutputDebugStringA(void) {
    if (ARG(0)) fprintf(stderr, "[dbg] %s", (const char*)(uintptr_t)ARG(0));
    g_esp += 4 + 4;
}

/* The game ends itself with ExitProcess, which would skip the recording's end. */
static void shim_ExitProcess(void) {
    printf("[host] ExitProcess(%u) from sub_%08X\n", ARG(0), g_cur_func);
    record_close();
    recomp_trace_flush();
    ExitProcess(ARG(0));
}

/* Where the profiles go: a folder that cannot be made is said, not silent. */
static void shim_CreateDirectoryA(void) {
    const char* p = (const char*)(uintptr_t)ARG(0);
    g_eax = CreateDirectoryA(p, (LPSECURITY_ATTRIBUTES)(uintptr_t)ARG(1));
    DWORD e = GetLastError();
    if (!g_eax && e != ERROR_ALREADY_EXISTS) fprintf(stderr, "[host] CreateDirectoryA(\"%s\") failed: %lu\n", p ? p : "", e);
    SetLastError(e);
    g_esp += 4 + 2 * 4;
}

/* Where the saves go: the engine asks the shell for the user's Documents
 * (and, on Vista and later, Saved Games) and keeps a folder named for the game
 * under it. Each folder it asks for is answered with saves\ beside the
 * program, so the recompiled game's saves are its own. */
static char g_saves[MAX_PATH];
static void shim_SHGetSpecialFolderPathA(void) {
    char* out = (char*)(uintptr_t)ARG(1);
    printf("[host] SHGetSpecialFolderPathA(0x%X) -> saves\n", ARG(2));
    CreateDirectoryA(g_saves, NULL);
    if (out) lstrcpynA(out, g_saves, MAX_PATH);
    g_eax = out != NULL;
    g_esp += 4 + 4 * 4;
}

static void shim_SHGetSpecialFolderPathW(void) {
    WCHAR* out = (WCHAR*)(uintptr_t)ARG(1);
    printf("[host] SHGetSpecialFolderPathW(0x%X) -> saves\n", ARG(2));
    CreateDirectoryA(g_saves, NULL);
    if (out) MultiByteToWideChar(CP_ACP, 0, g_saves, -1, out, MAX_PATH);
    g_eax = out != NULL;
    g_esp += 4 + 4 * 4;
}

static native32_shim_t g_shims[] = {
    { "SHGetSpecialFolderPathA", shim_SHGetSpecialFolderPathA },
    { "SHGetSpecialFolderPathW", shim_SHGetSpecialFolderPathW },
    { "CreateDirectoryA", shim_CreateDirectoryA },
    { "MessageBoxA", shim_MessageBoxA },
    { "OutputDebugStringA", shim_OutputDebugStringA },
    { "ExitProcess", shim_ExitProcess },
};

/* ---- diagnostics ---------------------------------------------------------- */

void recomp_not_lifted(uint32_t va) {
    fprintf(stderr, "\n[not-lifted] sub_%08X  (called from 0x%08X)\n", va, g_cur_func);
    recomp_dump_trace("not-lifted");
    native32_dump_icalls(8);
    fflush(stderr);
    TerminateProcess(GetCurrentProcess(), 2);
}

recomp_func_t recomp_lookup_manual(uint32_t va) { (void)va; return NULL; }

/* DUSTBOWL_SCRIPT_TRACE=1 in a trace build (-DDUSTBOWL_TRACE=ON): each game
 * script function the engine queues or calls, by name. The engine's own
 * entry points, read from its code: 0x475D70 and 0x475CD0 queue a function
 * (its name in esi), 0x475AF0 calls one (the name its first argument). */
static void script_trace(uint32_t va) {
    const char* nm = NULL;
    if (va == 0x00475D70u || va == 0x00475CD0u) nm = (const char*)(uintptr_t)g_esi;
    else if (va == 0x00475AF0u) nm = (const char*)(uintptr_t)MEM32(g_esp + 4);
    if (!nm || IsBadStringPtrA(nm, 64)) return;
    if (va == 0x00475D70u && !IsBadReadPtr((void*)(uintptr_t)g_ecx, 8) && !IsBadReadPtr((void*)(uintptr_t)MEM32(g_esp + 8), 8))
        printf("[script] %08X %.64s (%d, %d)\n", va, nm, (int)MEM32(g_ecx + 4), (int)MEM32(MEM32(g_esp + 8) + 4));
    else
        printf("[script] %08X %.64s\n", va, nm);
}

static LONG CALLBACK crash(EXCEPTION_POINTERS* ep) {
    static volatile LONG once;
    EXCEPTION_RECORD* r = ep->ExceptionRecord;
    HMODULE hm;
    if ((r->ExceptionCode & 0xF0000000u) != 0xC0000000u) return EXCEPTION_CONTINUE_SEARCH;
    /* A fault inside a DLL is its own business first (ddraw and bass probe
     * with __try); only the host (lifted code) and code outside any module. */
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCSTR)r->ExceptionAddress, &hm) && hm != GetModuleHandleA(NULL))
        return EXCEPTION_CONTINUE_SEARCH;
    if (InterlockedExchange(&once, 1)) { Sleep(5000); TerminateProcess(GetCurrentProcess(), 3); }
    fprintf(stderr, "\n=== fault 0x%08lX at %p, thread %lu ===\n", r->ExceptionCode, r->ExceptionAddress,
            GetCurrentThreadId());
    if (r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters >= 2)
        fprintf(stderr, "  %s of 0x%08X\n", r->ExceptionInformation[0] == 0 ? "read" :
                r->ExceptionInformation[0] == 1 ? "write" : "execute", (uint32_t)r->ExceptionInformation[1]);
    fprintf(stderr, "  in lifted sub_%08X, last native call %s\n", g_cur_func, g_cur_import);
    fprintf(stderr, "  eax=%08X ecx=%08X edx=%08X ebx=%08X esp=%08X ebp=%08X esi=%08X edi=%08X\n",
            g_eax, g_ecx, g_edx, g_ebx, g_esp, g_ebp, g_esi, g_edi);
    native32_dump_icalls(12);
    recomp_trace_flush();
    TerminateProcess(GetCurrentProcess(), 3);
    return EXCEPTION_CONTINUE_SEARCH;
}

static DWORD g_close_s;   /* --close S: the window closed then, as its close box would */
static DWORD WINAPI close_later(LPVOID unused) {
    (void)unused;
    Sleep(g_close_s * 1000);
    printf("[close] WM_CLOSE to the game's window\n");
    PostMessageA(dustbowl_window(), WM_CLOSE, 0, 0);
    return 0;
}

static DWORD g_trace_at;   /* --native-trace-at S: the trace from then on */
static DWORD WINAPI trace_later(LPVOID unused) {
    (void)unused;
    Sleep(g_trace_at * 1000);
    native32_trace_native = 1;
    return 0;
}

static int g_stats;   /* --stats: frames a second, every 5 s */
static DWORD WINAPI stats_thread(LPVOID unused) {
    (void)unused;
    for (LONG last = 0;; ) {
        Sleep(5000);
        LONG now = g_frames;
        PROCESS_MEMORY_COUNTERS_EX m = { sizeof m };
        GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&m, sizeof m);
        printf("[stats] %.1f frames/s, private %u MB, working set %u MB (peak %u)\n", (now - last) / 5.0,
               (unsigned)(m.PrivateUsage >> 20), (unsigned)(m.WorkingSetSize >> 20), (unsigned)(m.PeakWorkingSetSize >> 20));
        last = now;
    }
}

static DWORD WINAPI watchdog(LPVOID unused) {
    (void)unused;
    Sleep(g_watchdog_s * 1000);
    fprintf(stderr, "\n[watchdog] %lu s: in sub_%08X, last native call %s, %u indirect calls, %ld frames\n",
            g_watchdog_s, g_cur_func, g_cur_import, g_icall_count, g_frames);
    native32_dump_icalls(8);
    recomp_trace_flush();
    fflush(stderr);
    record_close();
    TerminateProcess(GetCurrentProcess(), 4);
    return 0;
}

/* ---- the frames: --shot S FILE and --record FILE.mp4 ----------------------
 * native32 hands over the surface each frame is blitted to the window from
 * (Allegro windowed: its back buffer) or the primary after a flip
 * (fullscreen). Read with Lock: on --headless's private desktop a GDI copy
 * of the window is black. */
volatile LONG g_frames;
static DWORD g_shot_s[16];
static char g_shot_file[16][MAX_PATH];
static int g_shots;
static volatile LONG g_shot_due = -1;
static char g_record[MAX_PATH];
static FILE* g_rec;
static int g_rec_w, g_rec_h;

static void write_bmp(const char* file, int w, int h, const uint8_t* bgrx) {
    DWORD stride = ((DWORD)w * 3 + 3) & ~3u;
    BITMAPINFOHEADER bh = { sizeof bh, w, h, 1, 24, BI_RGB };
    BITMAPFILEHEADER fh = { 0x4D42, sizeof fh + sizeof bh + stride * h, 0, 0, sizeof fh + sizeof bh };
    uint8_t* row = (uint8_t*)calloc(1, stride);
    FILE* f = fopen(file, "wb");
    if (f && row) {
        fwrite(&fh, sizeof fh, 1, f);
        fwrite(&bh, sizeof bh, 1, f);
        for (int y = h - 1; y >= 0; y--) {
            for (int x = 0; x < w; x++) memcpy(row + x * 3, bgrx + ((size_t)y * w + x) * 4, 3);
            fwrite(row, stride, 1, f);
        }
        printf("[shot] %dx%d -> %s\n", w, h, file);
    }
    if (f) fclose(f);
    free(row);
}

/* The picture as 32-bit BGRX, top-down. */
static uint8_t* to_bgrx(const uint8_t* px, int w, int h, int bpp) {
    uint8_t* out = (uint8_t*)malloc((size_t)w * h * 4);
    if (out && bpp == 32) memcpy(out, px, (size_t)w * h * 4);
    else
        for (int i = 0; out && i < w * h; i++) {
            uint16_t p = ((const uint16_t*)px)[i];
            uint32_t r = (p >> 11) & 31, g = (p >> 5) & 63, b = p & 31;
            ((uint32_t*)out)[i] = (r << 19 | r >> 2 << 16) | (g << 10 | g >> 4 << 8) | (b << 3 | b >> 2);
        }
    return out;
}

static void on_present(void* surface, int version) {
    (void)surface, (void)version;
    InterlockedIncrement(&g_frames);
}

/* The window's picture after each blit (remaster.c keeps it: a blit can be only
 * the rectangles that changed, so its back buffer alone can be stale). */
void dustbowl_frame(const uint8_t* src, int w, int h, int bpp) {
    if (g_shot_due < 0 && !g_record[0]) return;
    uint8_t* px = to_bgrx(src, w, h, bpp);
    if (!px) return;
    LONG due = g_shot_due;
    if (due >= 0) {
        write_bmp(g_shot_file[due], w, h, px);
        InterlockedExchange(&g_shot_due, -1);
    }
    if (g_record[0]) {
        if (!g_rec) {
            char cmd[MAX_PATH + 256];
            _snprintf(cmd, sizeof cmd - 1, "ffmpeg -hide_banner -loglevel error -y -f rawvideo -pix_fmt bgr0 -s %dx%d "
                      "-use_wallclock_as_timestamps 1 -i - -vf format=yuv420p -fps_mode vfr \"%s\"", w, h, g_record);
            cmd[sizeof cmd - 1] = 0;
            g_rec = _popen(cmd, "wb");
            g_rec_w = w, g_rec_h = h;
            if (!g_rec) { fprintf(stderr, "[record] cannot start ffmpeg\n"); g_record[0] = 0; }
        }
        if (g_rec && w == g_rec_w && h == g_rec_h) fwrite(px, (size_t)w * h * 4, 1, g_rec);
    }
    free(px);
}

/* ponytail: a 200 ms grace for the frame in flight, not a lock. */
static void record_close(void) {
    if (!g_rec) return;
    g_record[0] = 0;
    Sleep(200);
    _pclose(g_rec);
    g_rec = NULL;
}

static DWORD WINAPI shot_thread(LPVOID unused) {
    (void)unused;
    DWORD t0 = GetTickCount();
    for (int i = 0; i < g_shots; i++) {
        DWORD at = t0 + g_shot_s[i] * 1000, now = GetTickCount();
        if (at > now) Sleep(at - now);
        InterlockedExchange(&g_shot_due, i);
        for (int k = 0; k < 100 && g_shot_due >= 0; k++) Sleep(20);
        if (InterlockedExchange(&g_shot_due, -1) >= 0) {
            HWND w = dustbowl_window();
            RECT r = { 0 };
            if (w) GetClientRect(w, &r);
            printf("[shot] no frame in 2 s (%ld so far); window %p %ldx%ld%s%s%s: its contents instead\n",
                   g_frames, (void*)w, r.right, r.bottom, w && IsWindowVisible(w) ? " visible" : "",
                   w && IsIconic(w) ? " minimized" : "", w && GetForegroundWindow() == w ? " in front" : "");
            if (w && r.right > 0 && r.bottom > 0) {   /* a GDI copy: black on --headless's desktop */
                HDC wdc = GetDC(w), mdc = CreateCompatibleDC(wdc);
                BITMAPINFO bi = { { sizeof(BITMAPINFOHEADER), r.right, -r.bottom, 1, 32, BI_RGB } };
                void* bits;
                HBITMAP bm = CreateDIBSection(wdc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
                HGDIOBJ old = SelectObject(mdc, bm);
                BitBlt(mdc, 0, 0, r.right, r.bottom, wdc, 0, 0, SRCCOPY);
                GdiFlush();
                write_bmp(g_shot_file[i], r.right, r.bottom, (const uint8_t*)bits);
                SelectObject(mdc, old);
                DeleteObject(bm);
                DeleteDC(mdc);
                ReleaseDC(w, wdc);
            }
        }
    }
    return 0;
}

/* ---- --key VK@S, --click X,Y@S, --click X,Y,X2,Y2@S (a drag), --move X,Y@S -----
 * Posted to the game's window in its client coordinates, not
 * SendInput: under --headless the window is on a desktop of its own, and
 * SendInput would type into the user's session. Real input (netlab play
 * steps, a person) reaches the game the usual way. */
static struct { int x, y, x2, y2, move; WORD vk; DWORD at; } g_input[128];
static int g_ninput;

static BOOL CALLBACK find_window(HWND w, LPARAM out) {
    DWORD pid;
    char cls[64];
    GetWindowThreadProcessId(w, &pid);
    if (pid == GetCurrentProcessId() && GetClassNameA(w, cls, sizeof cls) && !strcmp(cls, "AllegroWindow")) {
        *(HWND*)out = w;
        return FALSE;
    }
    return TRUE;
}

HWND dustbowl_window(void) {
    HWND w = NULL;
    EnumWindows(find_window, (LPARAM)&w);
    return w;
}

static DWORD WINAPI input_thread(LPVOID unused) {
    (void)unused;
    DWORD t0 = GetTickCount();
    for (int i = 0; i < g_ninput; i++) {
        DWORD at = t0 + g_input[i].at, now = GetTickCount();
        if (at > now) Sleep(at - now);
        HWND w = dustbowl_window();
        if (!w) { printf("[input] no window\n"); continue; }
        if (g_input[i].vk) {
            UINT sc = MapVirtualKeyA(g_input[i].vk, 0);
            LPARAM lp = 1 | ((LPARAM)sc << 16);
            PostMessageA(w, WM_KEYDOWN, g_input[i].vk, lp);   /* its TranslateMessage makes the WM_CHAR */
            Sleep(120);
            PostMessageA(w, WM_KEYUP, g_input[i].vk, lp | 0xC0000000);
            printf("[key] 0x%02X at %lu ms\n", g_input[i].vk, GetTickCount() - t0);
            continue;
        }
        int x = g_input[i].x, y = g_input[i].y, x2 = g_input[i].x2, y2 = g_input[i].y2;
        PostMessageA(w, WM_MOUSEMOVE, 0, MAKELPARAM(x, y));
        if (g_input[i].move) { printf("[move] %d,%d at %lu ms\n", x, y, GetTickCount() - t0); continue; }
        Sleep(200);
        PostMessageA(w, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
        Sleep(120);
        for (int k = 1; k <= 10 && (x2 != x || y2 != y); k++) {
            PostMessageA(w, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(x + (x2 - x) * k / 10, y + (y2 - y) * k / 10));
            Sleep(60);
        }
        PostMessageA(w, WM_LBUTTONUP, 0, MAKELPARAM(x2, y2));
        printf("[click] %d,%d at %lu ms\n", x, y, GetTickCount() - t0);
    }
    return 0;
}

static int add_input(const char* spec, int kind) {   /* 0 key, 1 click, 2 move */
    const char* at = strchr(spec, '@');
    if (!at || g_ninput >= 128) return 0;
    memset(&g_input[g_ninput], 0, sizeof g_input[0]);
    if (kind) {
        int n = sscanf(spec, "%d,%d,%d,%d", &g_input[g_ninput].x, &g_input[g_ninput].y,
                       &g_input[g_ninput].x2, &g_input[g_ninput].y2);
        if (n == 2) g_input[g_ninput].x2 = g_input[g_ninput].x, g_input[g_ninput].y2 = g_input[g_ninput].y;
        else if (n != 4) return 0;
        g_input[g_ninput].move = kind == 2;
    } else {
        g_input[g_ninput].vk = (WORD)strtoul(spec, NULL, 0);
    }
    g_input[g_ninput++].at = (DWORD)(atof(at + 1) * 1000);
    return 1;
}

static int host_main(int argc, char** argv) {
    const char* game = "game";
    const char* exe = "work\\Dustbowl.exe";
    const char* guest_args = "";
    int run = 0, sound = 0;
    setvbuf(stderr, NULL, _IONBF, 0);
    setvbuf(stdout, NULL, _IONBF, 0);
    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "--classic")) g_remaster = 0;
    if (g_remaster) present_load_settings();   /* dustbowl.ini; the command line wins */
    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "--sound")) sound = 1;
    if (g_remaster && g_present.muted) sound = 0;   /* the F10 menu's Mute */
    /* Muted unless --sound: native32_init mutes the process's audio session
     * when PCRECOMP_MUTE=1. Set before the relaunches, which inherit it. */
    if (!sound) SetEnvironmentVariableA("PCRECOMP_MUTE", "1");
    for (int i = 1; i < argc; i++) {
        int rc;
        if (!strcmp(argv[i], "--headless") && (rc = native32_headless()) >= 0) return rc;
    }
    for (int i = 1; i < argc; i++) {
        int n = recomp_trace_arg(argc, argv, i);
        if (n) { i += n - 1; continue; }
        if (!strcmp(argv[i], "--run")) run = 1;
        else if (!strcmp(argv[i], "--headless") || !strcmp(argv[i], "--sound")) ;
        else if (!strcmp(argv[i], "--game") && i + 1 < argc) game = argv[++i];
        else if (!strcmp(argv[i], "--exe") && i + 1 < argc) exe = argv[++i];
        else if (!strcmp(argv[i], "--args") && i + 1 < argc) guest_args = argv[++i];
        else if (!strcmp(argv[i], "--watchdog") && i + 1 < argc) g_watchdog_s = strtoul(argv[++i], NULL, 0);
        else if (!strcmp(argv[i], "--shot") && i + 2 < argc && g_shots < 16) {
            g_shot_s[g_shots] = strtoul(argv[++i], NULL, 0);
            GetFullPathNameA(argv[++i], MAX_PATH, g_shot_file[g_shots++], NULL);
        }
        else if (!strcmp(argv[i], "--key") && i + 1 < argc) { if (!add_input(argv[++i], 0)) return 1; }
        else if (!strcmp(argv[i], "--click") && i + 1 < argc) { if (!add_input(argv[++i], 1)) return 1; }
        else if (!strcmp(argv[i], "--move") && i + 1 < argc) { if (!add_input(argv[++i], 2)) return 1; }
        else if (!strcmp(argv[i], "--record") && i + 1 < argc) GetFullPathNameA(argv[++i], MAX_PATH, g_record, NULL);
        else if (!strcmp(argv[i], "--env") && i + 1 < argc) _putenv(argv[++i]);   /* K=V: native32's log knobs */
        else if (!strcmp(argv[i], "--native-trace")) native32_trace_native = 1;
        else if (!strcmp(argv[i], "--stats")) g_stats = 1;
        else if (!strcmp(argv[i], "--close") && i + 1 < argc) g_close_s = strtoul(argv[++i], NULL, 0);
        else if (!strcmp(argv[i], "--saves") && i + 1 < argc) GetFullPathNameA(argv[++i], MAX_PATH, g_saves, NULL);
        else if (!strcmp(argv[i], "--native-trace-at") && i + 1 < argc) g_trace_at = strtoul(argv[++i], NULL, 0);
        else if (!strcmp(argv[i], "--callbacks")) native32_trace_callbacks = 1;
        else if (!strcmp(argv[i], "--classic")) ;
        else if (!strcmp(argv[i], "--no-pad")) g_pad_on = 0;
        else if (g_remaster && present_arg(argc, argv, &i)) ;   /* --fullscreen, --windowed, --scale ... */
        else {
            printf("usage: dustbowl [--run] [--game DIR] [--exe FILE] [--classic] [--sound] [--no-pad]\n"
                   "              [--fullscreen|--windowed] [--scale sharp|smooth|crt|nearest|integer]\n"
                   "              [--headless] [--watchdog S] [--stats] [--shot S FILE.bmp] [--record FILE.mp4]\n"
                   "              [--close S] [--saves DIR (default: saves beside the program)]\n"
                   "              [--key VK@S] [--click X,Y@S] [--click X,Y,X2,Y2@S] [--move X,Y@S]\n"
                   "              [--args \"<the game's switches>\"] [--native-trace] [--native-trace-at S] [--callbacks]\n"
                   "              [--env K=V (set before native32 starts: its NATIVE32_* logs)]\n"
                   "  --game: the game folder setup made (game\\: Dustbowl.exe, acsetup.cfg, audio.vox);\n"
                   "  --exe: the engine's image (setup writes work\\Dustbowl.exe). Settings: dustbowl.ini.\n");
            recomp_trace_help();
            return argv[i][1] == 'h' || argv[i][2] == 'h' ? 0 : 1;
        }
    }
    char exe_full[MAX_PATH], *base;
    GetFullPathNameA(game, MAX_PATH, g_game_dir, NULL);
    GetFullPathNameA(exe, MAX_PATH, exe_full, &base);
    if (!base || _stricmp(base, "Dustbowl.exe")) { fprintf(stderr, "--exe must name a Dustbowl.exe\n"); return 1; }
    lstrcpynA(g_work_dir, exe_full, (int)(base - exe_full));
    if (!g_saves[0]) {   /* saves\ beside the program */
        char* slash;
        GetModuleFileNameA(NULL, g_saves, MAX_PATH);
        if ((slash = strrchr(g_saves, '\\')) != NULL) strcpy(slash + 1, "saves");
    }
    native32_hold_image(exe_full, EXE_BASE);

    native32_init();
    {   /* The engine's command line: its exe in the game folder, and --args. */
        char line[2 * MAX_PATH];
        _snprintf(line, sizeof line - 1, "\"%s\\Dustbowl.exe\"%s%s", g_game_dir, *guest_args ? " " : "", guest_args);
        line[sizeof line - 1] = 0;
        native32_set_command_line(line);
    }
    if (!native32_registry_sandbox("dustbowl-recomp")) { fprintf(stderr, "cannot make the registry sandbox\n"); return 1; }
    AddVectoredExceptionHandler(0, crash);
    printf("Dustbowl recomp host\n  lifted functions in dispatch: %u\n", recomp_dispatch_count);
    /* Mapped from work\, reported in the game folder: the engine reads its
     * game data from the end of its own exe there. */
    if (native32_modules_map(g_work_dir, g_game_dir, g_mods, 1) != 1) {
        fprintf(stderr, "cannot map %s at 0x%08X\n", exe_full, EXE_BASE);
        return 1;
    }
    /* The host's shims, and the remaster's window calls unless --classic. */
    native32_shim_t shims[32];
    int nshims = 0;
    for (int i = 0; i < (int)(sizeof g_shims / sizeof g_shims[0]); i++) shims[nshims++] = g_shims[i];
    for (int i = 0; g_remaster && i < g_remaster_nshims; i++) shims[nshims++] = g_remaster_shims[i];
    int missing = native32_modules_bind(shims, nshims);
    if (getenv("NATIVE32_LOG_DD"))   /* ponytail: bring-up check, the IAT slot of DDRAW!DirectDrawCreate */
        fprintf(stderr, "[host] DirectDrawCreate IAT %08X, shim %08X\n", MEM32(0x005AA008), native32_shim_va("DirectDrawCreate"));
    if (missing) fprintf(stderr, "warning: %d imports unresolved\n", missing);
    IMAGE_NT_HEADERS32* nt = (IMAGE_NT_HEADERS32*)(uintptr_t)(EXE_BASE + MEM32(EXE_BASE + 0x3C));
    uint32_t entry = EXE_BASE + nt->OptionalHeader.AddressOfEntryPoint;
    if (!run) {
        printf("\n(dry run: mapped and bound; --run enters 0x%08X)\n", entry);
        return missing ? 1 : 0;
    }
    if (!SetCurrentDirectoryA(g_game_dir)) { fprintf(stderr, "cannot enter %s\n", g_game_dir); return 1; }
    native32_on_present(on_present);
    if (getenv("DUSTBOWL_SCRIPT_TRACE")) recomp_trace_extra = script_trace;
    remaster_start();
    if (g_watchdog_s) CloseHandle(CreateThread(NULL, 0, watchdog, NULL, 0, NULL));
    if (g_shots) CloseHandle(CreateThread(NULL, 0, shot_thread, NULL, 0, NULL));
    if (g_stats) CloseHandle(CreateThread(NULL, 0, stats_thread, NULL, 0, NULL));
    if (g_close_s) CloseHandle(CreateThread(NULL, 0, close_later, NULL, 0, NULL));
    if (g_trace_at) CloseHandle(CreateThread(NULL, 0, trace_later, NULL, 0, NULL));
    if (g_ninput) CloseHandle(CreateThread(NULL, 0, input_thread, NULL, 0, NULL));
    if (!native32_attach_imports(EXE_BASE)) return 1;
    printf("  audio: %s\n  entering 0x%08X\n\n", sound ? "on" : "muted (--sound to hear it)", entry);
    native32_call_guest(entry, 0, NULL);
    record_close();
    printf("\nentry returned eax=%08X\n", g_eax);
    return (int)g_eax;
}

/* Lifted code runs on the host's C stack and nests deeply, so it gets 16 MB on
 * a thread of its own; the first thread is linked with 256 KB (CMakeLists.txt)
 * so its stack fits below the image (native32_hold_image). */
static int g_argc;
static char** g_argv;
static DWORD WINAPI host_thread(LPVOID unused) { (void)unused; return (DWORD)host_main(g_argc, g_argv); }

int main(int argc, char** argv) {
    DWORD code = 1;
    g_argc = argc;
    g_argv = argv;
    HANDLE t = CreateThread(NULL, 16u << 20, host_thread, NULL, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (!t) return 1;
    WaitForSingleObject(t, INFINITE);
    GetExitCodeThread(t, &code);
    return (int)code;
}
