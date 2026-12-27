/* GrooveTweaks: The Emperor's New Groove (PC, 2001), frame interpolation experiment.
 *
 * The game runs its logic in fixed 30 Hz ticks (FUN_0041cee0(30) waits for the next tick and stores the number of
 * elapsed ticks in [0x5724D4]; the logic runs that many times) and then draws once (call 0x41DD20 at 0x41D853).
 * Stage 1: draw every logic frame twice, the second time half a tick later, with the state the first draw changed put
 * back, and no interpolation yet. It proves that the HUD, effects and pacing survive extra draws. */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>

#define VERSION "0.0.1"

#define RENDER_CALL   0x0041D853u   /* call 0x41DD20 (render + present), returns al */
#define RENDER        0x0041DD20u
#define TICKS         0x005724D4u   /* logic ticks run this frame */
#define GAME_MODE     0x005842E4u   /* 3, 4 = gameplay */
#define DRAW_HEADS    0x005F6AF8u   /* sorted 2D/transparent draw list: 0x1800 bucket heads, cleared by the render */
#define DRAW_HEADS_N  0x1800
#define POOL_MARK_A   0x0058616Cu   /* vertex pool marks */
#define POOL_MARK_B   0x00586170u
#define BLINK         0x005844D8u   /* per-render counters */
#define TEXANIM       0x005861D4u

static FILE *g_log;
static unsigned int g_heads[DRAW_HEADS_N];
static LARGE_INTEGER g_freq;
static int g_logged_extra;

static void Log(const char *fmt, ...)
{
    va_list ap;
    if (!g_log) return;
    va_start(ap, fmt); vfprintf(g_log, fmt, ap); va_end(ap);
    fputc('\n', g_log); fflush(g_log);
}

typedef unsigned char (__cdecl *render_fn)(void);

static void WaitUntil(LONGLONG t)
{
    LARGE_INTEGER now;
    for (;;) {
        QueryPerformanceCounter(&now);
        if (now.QuadPart >= t) return;
        if (t - now.QuadPart > g_freq.QuadPart / 500)   /* more than 2 ms left: give the CPU away */
            Sleep(1);
    }
}

/* Replaces the game's render call: draws, waits half a tick, restores what the draw consumed and draws again. */
unsigned char __cdecl __attribute__((force_align_arg_pointer)) RenderTwice(void)
{
    render_fn render = (render_fn)RENDER;
    int mode = *(volatile int *)GAME_MODE, ticks;
    unsigned int mark_a, mark_b, blink, texanim;
    LARGE_INTEGER t0;
    unsigned char r;

    if (mode != 3 && mode != 4)
        return render();
    QueryPerformanceCounter(&t0);
    memcpy(g_heads, (void *)DRAW_HEADS, sizeof g_heads);
    mark_a = *(volatile unsigned int *)POOL_MARK_A;
    mark_b = *(volatile unsigned int *)POOL_MARK_B;
    blink = *(volatile unsigned int *)BLINK;
    texanim = *(volatile unsigned int *)TEXANIM;
    ticks = *(volatile int *)TICKS;

    r = render();

    WaitUntil(t0.QuadPart + g_freq.QuadPart / 60);
    memcpy((void *)DRAW_HEADS, g_heads, sizeof g_heads);
    *(volatile unsigned int *)POOL_MARK_A = mark_a;
    *(volatile unsigned int *)POOL_MARK_B = mark_b;
    *(volatile unsigned int *)BLINK = blink;
    *(volatile unsigned int *)TEXANIM = texanim;
    *(volatile int *)TICKS = 0;              /* effects that advance by the tick count stay put */
    r = render();
    *(volatile int *)TICKS = ticks;
    if (!g_logged_extra) { Log("Extra draw running (mode %d)", mode); g_logged_extra = 1; }
    return r;
}

static int HookCall(unsigned int site, unsigned int target, const void *to)
{
    unsigned char code[5] = {0xE8};
    int rel = (int)((UINT_PTR)to - (site + 5));
    DWORD old;

    if (*(unsigned char *)site != 0xE8 || site + 5 + *(int *)(site + 1) != target)
        return 0;
    memcpy(code + 1, &rel, 4);
    if (!VirtualProtect((void *)site, 5, PAGE_EXECUTE_READWRITE, &old))
        return 0;
    memcpy((void *)site, code, 5);
    VirtualProtect((void *)site, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), (void *)site, 5);
    return 1;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        char path[MAX_PATH], *dot;
        DisableThreadLibraryCalls(inst);
        GetModuleFileNameA(inst, path, MAX_PATH);
        dot = strrchr(path, '.');
        if (dot) strcpy(dot, ".log");
        g_log = fopen(path, "w");
        Log("GrooveTweaks " VERSION);
        QueryPerformanceFrequency(&g_freq);
        if (HookCall(RENDER_CALL, RENDER, (const void *)RenderTwice))
            Log("Render hooked: two draws per logic frame in gameplay");
        else
            Log("Render call not as expected at 0x%X: not groove.exe 2001 Spanish? Nothing patched.", RENDER_CALL);
    }
    return TRUE;
}
