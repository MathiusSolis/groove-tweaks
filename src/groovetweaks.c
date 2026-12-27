/* GrooveTweaks: The Emperor's New Groove (PC, 2001), frame interpolation experiment.
 *
 * The game runs its logic in fixed 30 Hz ticks (FUN_0041cee0(30) waits for the next tick and stores the number of
 * elapsed ticks in [0x5724D4]; the logic runs that many times) and then draws once (call 0x41DD20 at 0x41D853).
 * Between two logic steps the game is drawn every 1/FrameRate s, each draw blended between the previous and the
 * current logic state by the time elapsed (entities and camera in 3D scenes), the last one the current state. The draws' side effects (2D list, vertex pool, counters) are
 * put back between them. Blended: entity position, angles and scale, the camera, particles, the 2D layer queued by the
 * logic (HUD, texts: vertices of each item, paired with the previous step's item) and rigid-part animation (each
 * animation frame holds one 4x4 matrix per model part; the in-between draws get a blend of the previous and the
 * current frame's matrices). */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <stdlib.h>
#include <math.h>

#define VERSION "1.0.0"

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
#define PAUSED        0x00584240u   /* non-zero while the pause menu is open: the logic steps do not run */
#define SCREEN_WH     0x00583038u   /* width, height in pixels */
#define PLAY_SOUND    0x00546170u   /* (0, -0x80, 8): the menu's change sound */
#define ENT_HEAD      0x006D9A38u   /* entity list: next at +4 */
#define ENT_POOL      0x006D99C0u   /* pool base, entries of 0x154 */
#define ENT_STRIDE    0x154
#define ENT_MAX       2048
#define CAM_POS       0x005790B0u   /* 3 ints */
#define CAM_TARGET    0x006D9980u   /* 3 ints */
#define SNAP_DIST     32768         /* a jump larger than this (8 units) in one step is not blended */
#define CAM_SNAP_DIST 65536

#define ANIM_DRAW_CALL 0x004364B0u  /* call 0x41FB30 (draw a model) from the entity draw 0x436190 */
#define MODEL_DRAW     0x0041FB30u
#define MAX_PARTS      256

struct ent_state {
    unsigned int ent, model, anim, frame;
    int pos[3], ang[3], scale[3];
    int valid;
};
static struct ent_state g_prev[ENT_MAX], g_cur[ENT_MAX];
static int g_cam_prev[6], g_cam_cur[6], g_cam_prev_valid;

/* Particles: list at [0x6D97DC], next at +0, position (3 ints) at +8. Their previous positions are kept in a small
 * hash table keyed by node address, stamped with the frame they were seen in. */
#define PART_HEAD      0x006D97DCu
#define PART_MAX       4096
#define PART_SNAP_DIST 16384
#define PART_HASH      8192
struct part_state { unsigned int node, stamp; int pos[3]; };
static struct part_state g_part_prev[PART_HASH];
static struct { unsigned int node; int pos[3]; } g_part_cur[PART_MAX];
static int g_part_n;
static unsigned int g_frame;

/* 2D layer: the logic queues HUD items in the sorted list (3 layers x 0x800 buckets of nodes: next +0, vertices +4,
 * vertex count +8, texture +0x14), vertices XYZRHW+diffuse+specular+uv (FVF 0x1C4), 0x20 bytes, uv at +0x18. Each item is paired with an item
 * of the same bucket in the previous step with the same texture, vertex count and texture coordinates (a font letter
 * is a place in the font texture) and the same rank among those look-alikes from left to right, and its x, y
 * blended. Pairing by order made
 * texts tremble (letters paired with other letters); the nearest same letter, or the same occurrence in the list,
 * swapped repeated letters ("oo" in "Groove", waving letters). */
#define MAX_2D       8192
#define VERT_SIZE    0x20         /* a first version assumed 0x1C: it compared colours and wrote over texture coordinates */
#define MAX_2D_VERTS 131072
#define SNAP_2D      20.0f        /* pixels at 640x480 (scaled to the resolution): farther in one step is a wrong
                                     pair (e.g. menu rows), drawn as it is */
struct item2d { unsigned int bucket, node, verts, count, tex, xy; float uv[4]; int rank; };
static struct item2d g_2d_prev[MAX_2D], g_2d_cur[MAX_2D];
static int g_2d_prev_n, g_2d_cur_n, g_2d_prev_valid;
static float g_xy_prev[MAX_2D_VERTS * 2], g_xy_cur[MAX_2D_VERTS * 2];
static float g_z_cur[MAX_2D_VERTS];   /* the draw lowers z of some items in place (0x42530x): put back before each draw */
static int g_2d_match[MAX_2D];   /* index into g_2d_prev, or -1 */

static struct part_state *PartSlot(unsigned int node, int insert)
{
    unsigned int h = (node >> 3) * 2654435761u % PART_HASH, i;
    for (i = 0; i < 32; i++) {
        struct part_state *s = &g_part_prev[(h + i) % PART_HASH];
        if (s->node == node) return s;
        if (insert && (s->node == 0 || s->stamp + 2 < g_frame)) return s;
        if (!insert && s->node == 0) return 0;
    }
    return 0;
}

static FILE *g_log;
static char g_ini[MAX_PATH];
static volatile float g_aspect = 0.0f;   /* Aspect: 0 = auto (the screen's shape), else the width/height to use (4/3 = original) */
static volatile float g_fov = 1.0f;      /* FOV multiplier: 1 = the original view (vertical, Hor+ on wide screens) */
static volatile int g_proj_dirty;        /* settings changed: compute the projection again */
static volatile int g_rate = 120;   /* FrameRate from the INI: 30 = native (no extra draws), else draws per second */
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

static int Far(const int *a, const int *b, int limit)
{
    int i;
    for (i = 0; i < 3; i++)
        if (a[i] - b[i] > limit || b[i] - a[i] > limit)
            return 1;
    return 0;
}

static int g_k;           /* number of the draw being made in this logic step, from 1 */
static float g_alpha;     /* its blend factor: 0 = previous step, 1 = current step */

static int Mid(int a, int b) { return a + (int)((float)(b - a) * g_alpha); }

static int MidAngle(int a, int b)   /* angles: a full turn is 2^24 */
{
    int d = (int)((unsigned int)(b - a) << 8) >> 8;
    return a + (int)((float)d * g_alpha);
}

/* Remember the current state of every entity and the camera (g_cur). */
static void Capture(void)
{
    unsigned int pool = *(volatile unsigned int *)ENT_POOL, e = *(volatile unsigned int *)ENT_HEAD;
    int n = 0, i;

    for (i = 0; i < ENT_MAX; i++)
        g_cur[i].valid = 0;
    for (; e && n < 4096; e = *(volatile unsigned int *)(e + 4), n++) {
        unsigned int idx = (e - pool) / ENT_STRIDE;
        struct ent_state *c;
        if (e < pool || idx >= ENT_MAX)
            continue;
        c = &g_cur[idx];
        c->ent = e; c->model = *(unsigned int *)(e + 0x10);
        c->anim = *(unsigned int *)(e + 0x14); c->frame = *(unsigned int *)(e + 0x110);
        memcpy(c->ang, (void *)(e + 0x20), 12);
        memcpy(c->pos, (void *)(e + 0x30), 12);
        memcpy(c->scale, (void *)(e + 0x60), 12);
        c->valid = 1;
    }
    memcpy(g_cam_cur, (void *)CAM_POS, 12);
    memcpy(g_cam_cur + 3, (void *)CAM_TARGET, 12);
    g_part_n = 0;
    for (e = *(volatile unsigned int *)PART_HEAD, n = 0; e && n < PART_MAX; e = *(volatile unsigned int *)e, n++) {
        g_part_cur[g_part_n].node = e;
        memcpy(g_part_cur[g_part_n].pos, (void *)(e + 8), 12);
        g_part_n++;
    }
}

/* Put the state g_alpha of the way from the previous to the current one in the game. */
static void BlendIn(void)
{
    int i, j;

    for (j = 0; j < ENT_MAX; j++) {
        struct ent_state *c = &g_cur[j], *p = &g_prev[j];
        unsigned int e = c->ent;
        if (!c->valid || !p->valid || p->ent != e || p->model != c->model || Far(p->pos, c->pos, SNAP_DIST))
            continue;
        for (i = 0; i < 3; i++) {
            ((int *)(e + 0x30))[i] = Mid(p->pos[i], c->pos[i]);
            ((int *)(e + 0x20))[i] = MidAngle(p->ang[i], c->ang[i]);
            ((int *)(e + 0x60))[i] = Mid(p->scale[i], c->scale[i]);
        }
    }
    if (g_cam_prev_valid && !Far(g_cam_prev, g_cam_cur, CAM_SNAP_DIST) && !Far(g_cam_prev + 3, g_cam_cur + 3, CAM_SNAP_DIST))
        for (i = 0; i < 3; i++) {
            ((int *)CAM_POS)[i] = Mid(g_cam_prev[i], g_cam_cur[i]);
            ((int *)CAM_TARGET)[i] = Mid(g_cam_prev[3 + i], g_cam_cur[3 + i]);
        }
    for (j = 0; j < g_part_n; j++) {
        struct part_state *p = PartSlot(g_part_cur[j].node, 0);
        if (!p || p->stamp + 1 != g_frame || Far(p->pos, g_part_cur[j].pos, PART_SNAP_DIST))
            continue;
        for (i = 0; i < 3; i++)
            ((int *)(g_part_cur[j].node + 8))[i] = Mid(p->pos[i], g_part_cur[j].pos[i]);
    }
}


/* Put the current state back in the game. */
static void Restore(void)
{
    int i;

    for (i = 0; i < ENT_MAX; i++) {
        struct ent_state *c = &g_cur[i];
        if (c->valid) {
            memcpy((void *)(c->ent + 0x20), c->ang, 12);
            memcpy((void *)(c->ent + 0x30), c->pos, 12);
            memcpy((void *)(c->ent + 0x60), c->scale, 12);
        }
    }
    memcpy((void *)CAM_POS, g_cam_cur, 12);
    memcpy((void *)CAM_TARGET, g_cam_cur + 3, 12);
    for (i = 0; i < g_part_n; i++)
        memcpy((void *)(g_part_cur[i].node + 8), g_part_cur[i].pos, 12);
}

/* Keep the current state as the previous one for the next frame. */
static void Keep(void)
{
    int i;

    for (i = 0; i < g_part_n; i++) {
        struct part_state *p = PartSlot(g_part_cur[i].node, 1);
        if (!p) continue;
        p->node = g_part_cur[i].node; p->stamp = g_frame;
        memcpy(p->pos, g_part_cur[i].pos, 12);
    }
    g_frame++;
    memcpy(g_prev, g_cur, sizeof g_prev);
    memcpy(g_cam_prev, g_cam_cur, sizeof g_cam_prev);
    g_cam_prev_valid = 1;
}


static float g_parts[MAX_PARTS * 16];

/* Called instead of the model draw from the entity draw: on in-between draws, frame (one 4x4 float matrix per part)
 * is replaced by a blend of the previous and the current animation frame. tag is entity + 0x133. */
unsigned int __cdecl __attribute__((force_align_arg_pointer)) BlendedFrame(unsigned int model, unsigned int frame,
                                                                             unsigned int tag)
{
    unsigned int e = tag - 0x133, pool = *(volatile unsigned int *)ENT_POOL, idx, parts, prevframe, i;
    struct ent_state *c, *p;
    float t, *a, *b;

    if (!frame || g_k <= 0 || g_alpha >= 1.0f || e < pool)
        return frame;
    idx = (e - pool) / ENT_STRIDE;
    if (idx >= ENT_MAX)
        return frame;
    c = &g_cur[idx]; p = &g_prev[idx];
    if (!c->valid || !p->valid || c->ent != e || p->ent != e || !c->anim || p->anim != c->anim || p->frame == c->frame)
        return frame;
    prevframe = (*(unsigned int **)(c->anim + 0x1C))[p->frame];
    parts = *(unsigned short *)(model + 0x86);
    if (!prevframe || prevframe == frame || parts == 0 || parts > MAX_PARTS)
        return frame;
    t = g_alpha;
    a = (float *)prevframe; b = (float *)frame;
    for (i = 0; i < parts * 16; i++)
        g_parts[i] = a[i] + (b[i] - a[i]) * t;
    return (unsigned int)g_parts;
}

extern void AnimDrawStub(void);
__asm__(
    ".intel_syntax noprefix\n"
    ".text\n"
    ".globl _AnimDrawStub\n"
    "_AnimDrawStub:\n"
    "    push dword ptr [esp+0x38]\n"   /* arg 14: entity + 0x133 */
    "    push dword ptr [esp+0x28]\n"   /* arg 9: animation frame */
    "    push dword ptr [esp+0x0C]\n"   /* arg 1: model */
    "    call _BlendedFrame\n"
    "    add esp, 12\n"
    "    mov [esp+0x24], eax\n"
    "    push 0x41FB30\n"
    "    ret\n"
    ".att_syntax\n");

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

static void Capture2D(const unsigned int *heads)
{
    int b, n = 0, xy = 0, i;
    unsigned int node;

    for (b = 0; b < DRAW_HEADS_N; b++)
        for (node = heads[b]; node && n < MAX_2D; node = *(unsigned int *)node) {
            struct item2d *it = &g_2d_cur[n];
            unsigned int c = *(unsigned int *)(node + 8);
            it->bucket = b; it->node = node; it->verts = *(unsigned int *)(node + 4); it->count = c;
            it->tex = *(unsigned int *)(node + 0x14); it->xy = xy;
            if (!it->verts || c == 0 || xy + (int)c > MAX_2D_VERTS) { it->count = 0; n++; continue; }
            it->uv[0] = *(float *)(it->verts + 0x18); it->uv[1] = *(float *)(it->verts + 0x1C);
            it->uv[2] = *(float *)(it->verts + (c - 1) * VERT_SIZE + 0x18); it->uv[3] = *(float *)(it->verts + (c - 1) * VERT_SIZE + 0x1C);
            for (i = 0; i < (int)c; i++) {
                g_xy_cur[(xy + i) * 2] = *(float *)(it->verts + i * VERT_SIZE);
                g_xy_cur[(xy + i) * 2 + 1] = *(float *)(it->verts + i * VERT_SIZE + 4);
                g_z_cur[xy + i] = *(float *)(it->verts + i * VERT_SIZE + 8);
            }
            xy += c;
            n++;
        }
    g_2d_cur_n = n;
    /* rank of each item among the items of its bucket that look the same (texture, vertex count, texture
     * coordinates), left to right (top to bottom on ties): repeated letters keep their place in the text whatever
     * order the game queued them in */
    for (i = 0; i < n; i++) {
        struct item2d *c = &g_2d_cur[i];
        int j;
        float cx = g_xy_cur[c->xy * 2], cy = g_xy_cur[c->xy * 2 + 1];
        c->rank = 0;
        if (!c->count) continue;
        for (j = i - 1; j >= 0 && g_2d_cur[j].bucket == c->bucket; j--) ;
        for (j++; j < n && g_2d_cur[j].bucket == c->bucket; j++) {
            struct item2d *o = &g_2d_cur[j];
            float ox, oy;
            if (j == i || o->tex != c->tex || o->count != c->count || memcmp(o->uv, c->uv, sizeof c->uv)) continue;
            ox = g_xy_cur[o->xy * 2]; oy = g_xy_cur[o->xy * 2 + 1];
            if (ox < cx || (ox == cx && (oy < cy || (oy == cy && j < i))))   /* exact: a letter and its
                                                                                 shadow are 1-2 px apart */
                c->rank++;
        }
    }
    /* pair with the item of the same bucket, look and rank in the previous step */
    {
        int p = 0, q;
        for (i = 0; i < n; i++) {
            struct item2d *c = &g_2d_cur[i];
            g_2d_match[i] = -1;
            if (!g_2d_prev_valid || !c->count)
                continue;
            while (p < g_2d_prev_n && g_2d_prev[p].bucket < c->bucket)
                p++;
            for (q = p; q < g_2d_prev_n && g_2d_prev[q].bucket == c->bucket; q++) {
                struct item2d *o = &g_2d_prev[q];
                if (o->rank == c->rank && o->tex == c->tex && o->count == c->count && !memcmp(o->uv, c->uv, sizeof c->uv)) {
                    g_2d_match[i] = q;
                    break;
                }
            }
        }
    }
}

static float ScreenShape(void);
static int Round(float v) { return (int)(v >= 0.0f ? v + 0.5f : v - 0.5f); }

static void Blend2D(void)
{
    int i, j;
    float t = g_alpha, k = ScreenShape(), snap[2];

    snap[0] = SNAP_2D * (float)((volatile unsigned int *)SCREEN_WH)[0] / 640.0f / (k > 1.0f ? k : 1.0f);
    snap[1] = SNAP_2D * (float)((volatile unsigned int *)SCREEN_WH)[1] / 480.0f;
    if (snap[0] < SNAP_2D) snap[0] = SNAP_2D;
    if (snap[1] < SNAP_2D) snap[1] = SNAP_2D;
    for (i = 0; i < g_2d_cur_n; i++) {
        struct item2d *c = &g_2d_cur[i], *p;
        int jump = 0;
        if (g_2d_match[i] < 0)
            continue;
        p = &g_2d_prev[g_2d_match[i]];
        for (j = 0; j < (int)c->count * 2; j++) {
            float d = g_xy_cur[c->xy * 2 + j] - g_xy_prev[p->xy * 2 + j];
            if (d > snap[j & 1] || d < -snap[j & 1]) { jump = 1; break; }
        }
        if (jump)
            continue;
        for (j = 0; j < (int)c->count; j++) {
            float *v = (float *)(c->verts + j * VERT_SIZE);
            v[0] = g_xy_prev[(p->xy + j) * 2] + (g_xy_cur[(c->xy + j) * 2] - g_xy_prev[(p->xy + j) * 2]) * t;
            v[1] = g_xy_prev[(p->xy + j) * 2 + 1] + (g_xy_cur[(c->xy + j) * 2 + 1] - g_xy_prev[(p->xy + j) * 2 + 1]) * t;
        }
    }
}

static void Restore2D(void)
{
    int i, j;

    for (i = 0; i < g_2d_cur_n; i++) {
        struct item2d *c = &g_2d_cur[i];
        for (j = 0; j < (int)c->count; j++) {
            float *v = (float *)(c->verts + j * VERT_SIZE);
            v[0] = g_xy_cur[(c->xy + j) * 2];
            v[1] = g_xy_cur[(c->xy + j) * 2 + 1];
            v[2] = g_z_cur[c->xy + j];
        }
    }
}

static void Keep2D(void)
{
    memcpy(g_2d_prev, g_2d_cur, sizeof(struct item2d) * g_2d_cur_n);
    memcpy(g_xy_prev, g_xy_cur, sizeof(float) * 2 * (g_2d_cur_n ? g_2d_cur[g_2d_cur_n - 1].xy + g_2d_cur[g_2d_cur_n - 1].count : 0));
    g_2d_prev_n = g_2d_cur_n;
    g_2d_prev_valid = 1;
}

/* Menus build part of their 2D items while drawing, so there the 2D layer is captured and blended just before the
 * game draws the sorted list (FUN_00424be0, called from 0x43813E and 0x54AC96), when every item is in it. Each
 * draw of a step rebuilds the same items in the same pool memory (the pool mark is put back), so the captured
 * vertex pointers stay valid. */
#define LIST_DRAW 0x00424BE0u
static int g_menu_2d;   /* set by the render hook outside gameplay */
static int g_menu_captured;

void __cdecl __attribute__((force_align_arg_pointer)) ListDraw(void)
{

    if (!g_menu_2d) {
        ((void (__cdecl *)(void))LIST_DRAW)();
        return;
    }
    if (g_k == 1) {
        Capture2D((const unsigned int *)DRAW_HEADS);
        g_menu_captured = 1;
    }
    if (g_alpha < 1.0f)
        Blend2D();
    ((void (__cdecl *)(void))LIST_DRAW)();
    Restore2D();
}

/* Level select map (mode 12): the game runs it at 60 steps per second and its menu logic (input, selection, the
 * transition and the coin/blink counters) lives inside the draw (FUN_0041b140). For the extra draws of a step the
 * variables that logic changes are put back to how they were before the step, so each draw repeats the same step
 * instead of running another one, and its sound (call at 0x41B2D1) is muted; the 2D layer is blended as in menus. */
static const struct { unsigned int addr, len; } k_map_vars[] = {
    {0x5847F0, 0x20}, {0x57235A, 2}, {0x5845B8, 4}, {0x584AB8, 8}, {0x5FCBF0, 4}, {0x5FCB08, 4}, {0x5FCB30, 4},
};
static unsigned char g_map_saved[0x40];
static int g_mute;

static void MapVars(int save)
{
    size_t i, at = 0;
    for (i = 0; i < sizeof k_map_vars / sizeof k_map_vars[0]; at += k_map_vars[i++].len)
        memcpy(save ? g_map_saved + at : (void *)k_map_vars[i].addr, save ? (void *)k_map_vars[i].addr : g_map_saved + at,
               k_map_vars[i].len);
}

int __cdecl MapSound(int a, int b, int c)
{
    if (g_mute)
        return 0;
    return ((int (__cdecl *)(int, int, int))PLAY_SOUND)(a, b, c);
}

/* 3D projection (FUN_00402910, thiscall on the camera, called at 0x41A476 and 0x41E308 when the camera changes):
 * t = tan(camera FOV [cam+0x20] * 0.4545 [0x56E050] * a); horizontal scale [0x57D868] = 1 / t, vertical scale
 * [0x57D7E4] = 1 / (0.75 [0x582F84] * t * b). The 0.75 is a fixed 4:3 shape: on any other screen the image is
 * stretched. The replacement keeps the original vertical view and widens the horizontal one to the screen (Hor+;
 * on screens narrower than 4:3 it keeps the horizontal view and opens the vertical one), then applies FOV. */
#define PROJ_TAN      0x0057D7E0u
#define PROJ_X        0x0057D868u
#define PROJ_Y        0x0057D7E4u
#define PROJ_ASPECT   0x00582F84u   /* 0.75, set with the display mode */
#define PROJ_ANGLE_K  0x0056E050u   /* double */
#define PROJ_ONE      0x0056E008u   /* float, 1.0 */

static void *g_cam;
/* Scenery width of the menu scenes, in 4:3 screen widths: past it, on wider screens, the camera comes closer just
 * enough to hide the ends (title: the sky panel and a model end; options: the room's walls). Measured at 32:9 (k 2.667):
 * title 1.37 closer, options 2.18 (the least that shows no black), load/save 2.35 (framed by the user). 0 = left alone. */
/* Camera lift (world units, y is up) per unit of that zoom, set by eye at 32:9: zoomed, the load/save screen's
 * middle girl is framed from the waist up (320 up at zoom 2.35, chosen by the user), and the options screen's two characters sit low
 * (170 down at zoom 2.18). No zoom, no lift. */
static float SceneLift(int mode)
{
    switch (mode) {
    case 5: return -170.0f / 1.18f;
    case 6: return 320.0f / 1.35f;
    default: return 0.0f;
    }
}

static float SceneSpan(int mode)
{
    switch (mode) {
    case 2: return 1.95f;     /* title screen */
    case 5: return 1.2230f;   /* title options */
    case 6: return 1.1348f;   /* load/save screen */
    default: return 0.0f;
    }
}

/* Per-scene settings (menu: Escenas de menú; INI: TitleZoom/TitleHeight, OptionsZoom/OptionsHeight, LoadZoom/
 * LoadHeight): "auto" uses the values above for the current screen; a number sets the zoom (1 = none) or the camera
 * height (world units, + up). Choosing a resolution in the game's menu sets them back to auto. */
static const int k_scene_modes[3] = {2, 5, 6};
static volatile float g_scene_zoom[3], g_scene_height[3];
static volatile int g_scene_zoom_set[3], g_scene_height_set[3];

static int SceneIndex(int mode)
{
    int i;
    for (i = 0; i < 3; i++)
        if (k_scene_modes[i] == mode) return i;
    return -1;
}

static float SceneZoomAuto(int mode)
{
    float span = SceneSpan(mode), k = ScreenShape();
    return span > 0.0f && k > span ? k / span : 1.0f;
}

static float SceneZoom(int mode)
{
    int i = SceneIndex(mode);
    return i >= 0 && g_scene_zoom_set[i] ? g_scene_zoom[i] : SceneZoomAuto(mode);
}

static float SceneHeightAuto(int mode)
{
    return SceneLift(mode) * (SceneZoomAuto(mode) - 1.0f);
}

static float SceneHeight(int mode)
{
    int i = SceneIndex(mode);
    return i >= 0 && g_scene_height_set[i] ? g_scene_height[i] : SceneHeightAuto(mode);
}
static float g_sprite_x = 1.0f / 512.0f;   /* 3D sprite width factor, see k_sprite_sites */
static float g_fx_flat = 1.0f / 1280.0f;   /* particle width factors, see FxStub */
static float g_fx_pool = 1.0f / 128.0f;
float g_fx_inv_k = 1.0f;
static float g_cam_a, g_cam_b;
static unsigned int g_proj_w, g_proj_h;
static int g_proj_mode = -1;

static float ScreenShape(void)   /* screen width/height over 4:3; 1 when the original shape is asked for */
{
    unsigned int w = ((volatile unsigned int *)SCREEN_WH)[0], h = ((volatile unsigned int *)SCREEN_WH)[1];
    if (g_aspect > 0.0f)
        return g_aspect / (4.0f / 3.0f);
    if (!w || !h)
        return 1.0f;
    return ((float)w / (float)h) / (4.0f / 3.0f);
}

static void ProjCompute(void)
{
    float t, one = *(float *)PROJ_ONE, k = ScreenShape(), fov = g_fov, x, y;
    if (!g_cam)
        return;
    t = (float)tan((double)*(float *)((char *)g_cam + 0x20) * *(double *)PROJ_ANGLE_K * g_cam_a);
    *(float *)PROJ_TAN = t;
    x = one / t;
    y = one / (*(float *)PROJ_ASPECT * t * g_cam_b);
    if (k >= 1.0f) x /= k;   /* wider than 4:3: open the sides */
    else y *= k;             /* narrower: open the top and bottom */
    {
        float z = SceneZoom(*(volatile int *)GAME_MODE);   /* menu scenes: hide the scenery's ends */
        x *= z;
        y *= z;
    }
    g_sprite_x = (1.0f / 512.0f) / (k > 1.0f ? k : 1.0f);
    g_fx_flat = (1.0f / 1280.0f) / (k > 1.0f ? k : 1.0f);
    g_fx_pool = (1.0f / 128.0f) / (k > 1.0f ? k : 1.0f);
    g_fx_inv_k = 1.0f / (k > 1.0f ? k : 1.0f);
    *(float *)PROJ_X = x / fov;
    *(float *)PROJ_Y = y / fov;
    g_proj_w = ((volatile unsigned int *)SCREEN_WH)[0];
    g_proj_h = ((volatile unsigned int *)SCREEN_WH)[1];
}

void __attribute__((thiscall)) Projection(void *cam, float a, float b)
{
    g_cam = cam; g_cam_a = a; g_cam_b = b;
    ProjCompute();
}

/* 2D on wide screens. The game lays out its 2D (texts, HUD, dialog box, menu arrows) in a virtual 512x240 space
 * scaled to the screen, so on a wide screen every item comes out stretched. After each 2D emitter call below,
 * the items it added (at the head of draw list 0 or 1) are narrowed towards the screen's centre to the 4:3 layout
 * (narrowing each piece around its own centre split pictures made of several pieces and moved animation frames of
 * different widths). Calls nested in a text or dialog block do nothing of their own. 3D transparent items come from other functions; fades, overlays and the cinema bars
 * (FUN_00426510, not hooked) keep the full width. */
static const struct { unsigned int target, site; } k_emit_sites[] = {
    {0x435D10, 0x4366DE}, {0x435D10, 0x436C35},                                   /* text glyphs */
    {0x436550, 0x40DC62}, {0x436550, 0x40DCAA}, {0x436550, 0x40DCDA}, {0x436550, 0x40DD11}, {0x436550, 0x41B5DC},
    {0x436550, 0x41B628}, {0x436550, 0x41B67C}, {0x436550, 0x41B82C}, {0x436550, 0x436762}, {0x436550, 0x43686E},
    {0x436550, 0x436887}, {0x436550, 0x4368BB}, {0x436550, 0x436913}, {0x436550, 0x4369AC}, {0x436550, 0x4369DF},
    {0x436550, 0x436A0D}, {0x436A80, 0x436C79},                                   /* text strings */
    {0x40D970, 0x40DB75}, {0x40D970, 0x40DB7F},                                   /* dialog boxes */
    {0x425D40, 0x425D2E}, {0x425D40, 0x426EDB}, {0x425D40, 0x427035}, {0x425D40, 0x42716D}, {0x425D40, 0x42728F},
    {0x425D40, 0x427425}, {0x425D40, 0x427431}, {0x425D40, 0x42743D}, {0x425D40, 0x427449}, {0x425D40, 0x427455},
    {0x425D40, 0x427461}, {0x425D40, 0x427582}, {0x425D40, 0x427591}, {0x425D40, 0x4276F6}, {0x425D40, 0x427779},
    {0x425D40, 0x42779B}, {0x425D40, 0x427E35}, {0x425D40, 0x427E7D}, {0x425D40, 0x427EDB},   /* HUD sprites */
    {0x43C960, 0x40DAF9},                                                         /* dialog box background */
    {0x424710, 0x418E7B}, {0x424710, 0x418E9E},                                   /* menu arrows */
    {0x424900, 0x418453}, {0x424900, 0x41846D}, {0x424900, 0x41848D}, {0x424900, 0x418934}, {0x424900, 0x41895F},
};

#define WIDE_MENU 1.6f   /* how much wider the menu scenes page spreads its texts */
static unsigned int g_scenes_addr;   /* &g_scenes, defined with the menus below */

/* Extra move of one piece (x from lo to hi, before narrowing) on the menu scenes page: from its edge on the outer
 * side (pieces left of the centre from their left edge, right of it from their right edge, a centred title from
 * its centre), so names stay aligned left, values right, and the arrows outside them. */
static int g_text_align = -1;   /* FUN_00436550's alignment argument for the text being narrowed (-1: not a text) */

static float WideShift(float lo, float hi, float c, float k)
{
    float s2 = k < WIDE_MENU ? k : WIDE_MENU, mid = (lo + hi) * 0.5f, anchor;
    if (g_text_align == 2 || g_text_align == 6) anchor = lo;        /* left-aligned text */
    else if (g_text_align == 3 || g_text_align == 5) anchor = hi;   /* right-aligned text */
    else if (g_text_align >= 0) anchor = mid;                       /* centred text */
    else if (mid > c - c * 0.03f && mid < c + c * 0.03f) anchor = mid;
    else anchor = mid < c ? lo : hi;
    return (anchor - c) / k * (s2 - 1.0f);
}

static int OnScenesPage(void)
{
    return g_scenes_addr && *(volatile unsigned int *)0x00583770u == g_scenes_addr;
}
static int g_block;
static int g_per_item;   /* the emitter call being narrowed draws separate pieces (menu arrows) */   /* depth of nested emitter calls: only the outermost one narrows */

static void Narrow2D(unsigned int old0, unsigned int old1)
{
    static unsigned int done[512];
    float k = ScreenShape(), w = (float)((volatile unsigned int *)SCREEN_WH)[0], lo = 1e9f, hi = -1e9f, c = 0.0f, shift = 0.0f;
    unsigned int node, n_done, i, j, list, pass;
    if (k <= 1.0f)
        return;
    for (pass = 0; pass < 2; pass++) {   /* 0: extent of the block, 1: narrow it around its centre */
        n_done = 0;
        if (pass == 1) {
            if (lo > hi || (lo <= 1.0f && hi >= w - 1.0f))
                return;                  /* nothing, or the full screen width: left alone */
            c = w * 0.5f;   /* towards the screen's centre: pieces of one picture (logo, bars, the coin and its
                               count, a menu label and its value) keep their places to each other, as in 4:3 */
            if (OnScenesPage()) {
                /* the menu scenes page has long names: its texts keep their shape but spread wider (not past
                   the stretched layout) */
                /* each piece moves from its edge on the outer side (names from the left, values and the right
                   arrow from the right, a centred title from its centre), so alignment and order stay */
                shift = WideShift(lo, hi, c, k);
            }
        }
        for (list = 0; list < 2; list++)
            for (node = ((volatile unsigned int *)DRAW_HEADS)[list]; node && node != (list ? old1 : old0);
                 node = *(unsigned int *)node) {
                unsigned int v = *(unsigned int *)(node + 4), n = *(unsigned int *)(node + 8);
                for (i = 0; i < n_done && done[i] != v; i++) ;
                if (!v || n == 0 || n > 64 || i < n_done)   /* two items may share one vertex block */
                    continue;
                if (n_done < 512) done[n_done++] = v;
                if (pass == 1 && g_per_item && OnScenesPage()) {   /* both row arrows come in one call: each its own */
                    float ilo = 1e9f, ihi = -1e9f;
                    for (j = 0; j < n; j++) {
                        float x = *(float *)(v + j * VERT_SIZE);
                        if (x < ilo) ilo = x;
                        if (x > ihi) ihi = x;
                    }
                    shift = WideShift(ilo, ihi, c, k);
                }
                for (j = 0; j < n; j++) {
                    float *x = (float *)(v + j * VERT_SIZE);
                    if (pass == 0) { if (*x < lo) lo = *x; if (*x > hi) hi = *x; }
                    else *x = c + (*x - c) / k + shift;
                }
            }
    }
}

typedef long long (__cdecl *emit_fn)(int, int, int, int, int, int, int, int, int, int);
#define EMIT_WRAP(name, addr) \
    long long __cdecl __attribute__((force_align_arg_pointer)) name(int a, int b, int c, int d, int e, int f, int g, int h, int i, int j) \
    { \
        unsigned int h0 = ((volatile unsigned int *)DRAW_HEADS)[0], h1 = ((volatile unsigned int *)DRAW_HEADS)[1]; \
        long long r; \
        g_block++; \
        r = ((emit_fn)(addr))(a, b, c, d, e, f, g, h, i, j);   /* cdecl: extra arguments are ignored; edx:eax kept */ \
        if (--g_block == 0) \
            Narrow2D(h0, h1); \
        return r; \
    }
EMIT_WRAP(EmitGlyph, 0x435D10)
EMIT_WRAP(EmitTextCall, 0x436550)

/* FUN_00436550(text, y, r, g, b, ?, alignment, x): 0, 1, 4 centred; 2, 6 from x; 3, 5 ending at x */
long long __cdecl __attribute__((force_align_arg_pointer)) EmitText(int a, int b, int c, int d, int e, int f, int g, int h, int i, int j)
{
    long long r;
    int outer = g_block == 0;
    if (outer) g_text_align = g;
    r = EmitTextCall(a, b, c, d, e, f, g, h, i, j);
    if (outer) g_text_align = -1;
    return r;
}
EMIT_WRAP(EmitText2, 0x436A80)
EMIT_WRAP(EmitDialog, 0x40D970)
EMIT_WRAP(EmitHud, 0x425D40)
EMIT_WRAP(EmitBox, 0x43C960)
EMIT_WRAP(EmitArrowCall, 0x424710)
EMIT_WRAP(EmitTriCall, 0x424900)

long long __cdecl __attribute__((force_align_arg_pointer)) EmitArrow(int a, int b, int c, int d, int e, int f, int g, int h, int i, int j)
{
    long long r;
    g_per_item = 1;
    r = EmitArrowCall(a, b, c, d, e, f, g, h, i, j);
    g_per_item = 0;
    return r;
}

long long __cdecl __attribute__((force_align_arg_pointer)) EmitTri(int a, int b, int c, int d, int e, int f, int g, int h, int i, int j)
{
    long long r;
    g_per_item = 1;
    r = EmitTriCall(a, b, c, d, e, f, g, h, i, j);
    g_per_item = 0;
    return r;
}

static const void *EmitWrapper(unsigned int target)
{
    switch (target) {
    case 0x435D10: return (const void *)EmitGlyph;
    case 0x436550: return (const void *)EmitText;
    case 0x436A80: return (const void *)EmitText2;
    case 0x40D970: return (const void *)EmitDialog;
    case 0x425D40: return (const void *)EmitHud;
    case 0x43C960: return (const void *)EmitBox;
    case 0x424710: return (const void *)EmitArrow;
    default:       return (const void *)EmitTri;
    }
}

/* Bitmaps drawn at once, not through the draw list (FUN_0043B990: level select map, pictures on the pause and
 * level select screens): the six vertices it builds on the stack are narrowed the same way just before the draw
 * (the "push 0x1C4" at 0x43C0D7 becomes a call to BitmapStub). The tiled background behind those screens (the call
 * at 0x41B54F) keeps the full width. */
static int g_bitmap_full;

void __cdecl __attribute__((force_align_arg_pointer)) NarrowBitmap(float *v)
{
    float k = ScreenShape(), cx = (float)((volatile unsigned int *)SCREEN_WH)[0] * 0.5f;
    int j;
    float lo = 1e9f, hi = -1e9f, shift = 0.0f;
    if (g_bitmap_full || k <= 1.0f)
        return;
    if (OnScenesPage()) {   /* the row arrows: spread with the texts */
        for (j = 0; j < 6; j++) { if (v[j * 8] < lo) lo = v[j * 8]; if (v[j * 8] > hi) hi = v[j * 8]; }
        shift = WideShift(lo, hi, cx, k);
    }
    for (j = 0; j < 6; j++)
        v[j * 8] = cx + (v[j * 8] - cx) / k + shift;
}

extern void BitmapStub(void);
__asm__(
    ".intel_syntax noprefix\n"
    ".text\n"
    ".globl _BitmapStub\n"
    "_BitmapStub:\n"
    "    pushad\n"
    "    push ecx\n"                     /* the vertices */
    "    call _NarrowBitmap\n"
    "    add esp, 4\n"
    "    popad\n"
    "    mov dword ptr [esp], 0x1C4\n"   /* the return address slot becomes the replaced push */
    "    push 0x43C0DC\n"
    "    ret\n"
    ".att_syntax\n");

/* Particles (FUN_0042C8C0 walks the list at [0x6D97DC]): each billboard's half width comes from the screen width
 * with no shape term, so on a wide screen they were k times too wide. Perspective billboards (dust, splashes):
 * width * size / w at 0x42EE75 gets a last multiply by 1/k (6 bytes become a jump to FxStub). Flat-size billboards
 * read 1/1280 at 0x42C8F6 and the pooled effects (FUN_00431950) 1/128 at 0x434D4C: both read the mod's factor. The
 * heights and the centres are untouched. */
extern void FxStub(void);
__asm__(
    ".intel_syntax noprefix\n"
    ".text\n"
    ".globl _FxStub\n"
    "_FxStub:\n"
    "    fmul st, st(1)\n"                 /* the replaced instructions */
    "    fmul dword ptr [esp+0x34]\n"
    "    fmul dword ptr [_g_fx_inv_k]\n"
    "    push 0x42EE7B\n"
    "    ret\n"
    ".att_syntax\n");

static int PatchOperand(unsigned int at, unsigned int expect, const void *to)
{
    DWORD old;
    if (*(unsigned int *)at != expect || !VirtualProtect((void *)at, 4, PAGE_EXECUTE_READWRITE, &old))
        return 0;
    *(unsigned int *)at = (unsigned int)(UINT_PTR)to;
    VirtualProtect((void *)at, 4, old, &old);
    return 1;
}

static int PatchFxJump(void)
{
    static const unsigned char orig[6] = {0xD8, 0xC9, 0xD8, 0x4C, 0x24, 0x34};
    unsigned char code[6] = {0xE9, 0, 0, 0, 0, 0x90};
    int rel = (int)((UINT_PTR)FxStub - (0x42EE75 + 5));
    DWORD old;
    if (memcmp((void *)0x42EE75, orig, 6) || !VirtualProtect((void *)0x42EE75, 6, PAGE_EXECUTE_READWRITE, &old))
        return 0;
    memcpy(code + 1, &rel, 4);
    memcpy((void *)0x42EE75, code, 6);
    VirtualProtect((void *)0x42EE75, 6, old, &old);
    FlushInstructionCache(GetCurrentProcess(), (void *)0x42EE75, 6);
    return 1;
}

typedef int (__cdecl *bitmap_fn)(int, int, int, int, int, int, int, int);

int __cdecl __attribute__((force_align_arg_pointer)) BitmapTiled(int a, int b, int c, int d, int e, int f, int g, int h)
{
    int r;
    g_bitmap_full = 1;
    r = ((bitmap_fn)0x43B990)(a, b, c, d, e, f, g, h);
    g_bitmap_full = 0;
    return r;
}

/* 3D sprites (smoke, splashes, stars): their on-screen half width is screen width * 1/512 [0x56E1DC] * size, so
 * they are stretched too. The two instructions (0x42DB36, 0x43269A) read the mod's own factor instead, 1/512
 * divided by the screen shape. */
static const unsigned int k_sprite_sites[] = {0x42DB38, 0x43269C};

/* Replaces the game's render call: draws, waits half a tick, restores what the draw consumed and draws again. */
unsigned char __cdecl __attribute__((force_align_arg_pointer)) RenderTwice(void)
{
    render_fn render = (render_fn)RENDER;
    int mode = *(volatile int *)GAME_MODE, ticks;
    unsigned int mark_a, mark_b, blink, texanim;
    LARGE_INTEGER t0;
    unsigned char r = 0;

    static int last_mode = -1;
    int gameplay = mode == 3 || mode == 4 || mode == 5 || mode == 6, rate = mode == 12 ? 60 : 30;
                                            /* 5: title screen options, 6: load/save screen; both 3D scenes */

    if (mode != last_mode) { Log("Game mode %d", mode); last_mode = mode; g_2d_prev_valid = 0; }
    if (mode != g_proj_mode) { g_proj_mode = mode; g_proj_dirty = 1; }   /* the title camera zoom depends on it */
    if (g_proj_dirty || g_proj_w != ((volatile unsigned int *)SCREEN_WH)[0] || g_proj_h != ((volatile unsigned int *)SCREEN_WH)[1]) {
        if (g_proj_w && !g_proj_dirty) {   /* resolution changed in the game's menu: back to the new screen's values */
            static const char *keys[6] = {"TitleZoom", "TitleHeight", "OptionsZoom", "OptionsHeight", "LoadZoom", "LoadHeight"};
            int i;
            g_aspect = 0.0f;
            WritePrivateProfileStringA("GrooveTweaks", "Aspect", "auto", g_ini);
            for (i = 0; i < 3; i++) g_scene_zoom_set[i] = g_scene_height_set[i] = 0;
            for (i = 0; i < 6; i++) WritePrivateProfileStringA("GrooveTweaks", keys[i], "auto", g_ini);
            Log("Resolution changed: Aspect and menu scenes = auto");
        }
        g_proj_dirty = 0;            /* settings or resolution changed */
        ProjCompute();
    }
    /* left alone: native rate; 0x11 (drawn differently); the level select map (12) at 60 or less (its own rate);
     * the pause menu open in a level (the game is stopped: nothing to blend, and repeated draws only cause trouble) */
    if (g_rate <= 30 || mode == 0x11 || (mode == 12 && g_rate <= 60) ||
        ((mode == 3 || mode == 4) && *(volatile int *)PAUSED != 0))
    {
        memset(g_prev, 0, sizeof g_prev);   /* nothing to blend with when interpolation resumes */
        g_cam_prev_valid = 0;
        g_2d_prev_valid = 0;
        g_frame += 2;
        return render();
    }
    if (!gameplay) {
        memset(g_prev, 0, sizeof g_prev);   /* no entities to blend in menus; nothing to blend with afterwards */
        g_cam_prev_valid = 0;
        g_frame += 2;
    }
    {
        static LONGLONG base;               /* when this logic step was due (QPC): the game's tick boundary */
        LONGLONG next, now;
        int fixed, lift;
        LONGLONG tick = g_freq.QuadPart / rate, step = g_freq.QuadPart / g_rate;
    QueryPerformanceCounter(&t0);
    memcpy(g_heads, (void *)DRAW_HEADS, sizeof g_heads);
    mark_a = *(volatile unsigned int *)POOL_MARK_A;
    mark_b = *(volatile unsigned int *)POOL_MARK_B;
    blink = *(volatile unsigned int *)BLINK;
    texanim = *(volatile unsigned int *)TEXANIM;
    ticks = *(volatile int *)TICKS;

    if (mode == 12)
        MapVars(1);
    g_menu_2d = !gameplay;
    g_menu_captured = 0;
    if (gameplay) {
        Capture();
        Capture2D(g_heads);
    } else
        g_part_n = 0;
    /* Draws every 1/FrameRate s until the next logic step is due; each one blended by the time elapsed since this
     * step (one step of delay, as every interpolation). Any FrameRate works, not only multiples of 30. */
    /* The blend of each draw comes from the real time it is made, counted from the step's tick boundary, so motion
     * stays even whatever the draws cost (a draw waiting for the screen's vertical sync takes a whole refresh); no
     * draw is started that cannot finish before the next step is due, so the game never falls behind its 30 steps. */
    base += (LONGLONG)(ticks > 0 ? ticks : 1) * tick;
    if (base > t0.QuadPart || t0.QuadPart - base > tick)
        base = t0.QuadPart;
    next = t0.QuadPart;
    /* A FrameRate that is a multiple of the logic rate (120 = 4 draws per step) uses the fixed schedule of the
     * first versions: draw k of n at k/n of the step, blended k/n of the way. Other rates go by time. */
    fixed = g_rate % rate == 0 && g_rate / rate <= 16 ? g_rate / rate : 0;
    {
        lift = Round(SceneHeight(mode));
    }
    for (g_k = 1; g_k <= 16; g_k++) {
        if (g_k > 1) {
            WaitUntil(fixed ? t0.QuadPart + tick * (g_k - 1) / fixed : next);
            memcpy((void *)DRAW_HEADS, g_heads, sizeof g_heads);
            *(volatile unsigned int *)POOL_MARK_A = mark_a;
            *(volatile unsigned int *)POOL_MARK_B = mark_b;
            *(volatile unsigned int *)BLINK = blink;
            *(volatile unsigned int *)TEXANIM = texanim;
            *(volatile int *)TICKS = 0;      /* effects that advance by the tick count move only once */
            if (mode == 12) {
                MapVars(0);                 /* repeat the same map step */
                g_mute = 1;
            }
        }
        if (fixed)
            g_alpha = (float)g_k / (float)fixed;
        else {
            QueryPerformanceCounter((LARGE_INTEGER *)&now);
            g_alpha = (float)(now - base + step) / (float)tick;
            if (g_alpha < 0.0f) g_alpha = 0.0f;
        }
        if (g_alpha > 1.0f) g_alpha = 1.0f;
        if (g_alpha < 1.0f && gameplay) {
            BlendIn();
            Blend2D();
        }
        if (lift) {                         /* the game sets the camera every step: lifted for the draw only */
            ((volatile int *)CAM_POS)[1] += lift;
            ((volatile int *)CAM_TARGET)[1] += lift;
        }
        r = render();
        if (lift) {
            ((volatile int *)CAM_POS)[1] -= lift;
            ((volatile int *)CAM_TARGET)[1] -= lift;
        }
        if (gameplay) {
            Restore();
            Restore2D();
        }
        next += step;
        QueryPerformanceCounter((LARGE_INTEGER *)&now);
        if (now < next) now = next;              /* the next draw would start then */
        if (g_alpha >= 1.0f || (!fixed && now + step > base + tick + step / 2))
            break;                               /* shown at the current state, or no time left before the next step */
    }
    g_mute = 0;
    }
    *(volatile int *)TICKS = ticks;
    if (gameplay)
        Keep();
    if (gameplay || g_menu_captured)
        Keep2D();
    g_menu_2d = 0;
    if (!g_logged_extra) { Log("Extra draw running (mode %d)", mode); g_logged_extra = 1; }
    return r;
}

/* GrooveTweaks.ini, next to the ASI. Read at start and again whenever the file changes (checked every second), so
 * an edit with the game running applies at once; the pause menu option writes it. */
static int ParseRate(const char *v)
{
    int r;
    while (*v == ' ' || *v == '\t') v++;
    if (!_strnicmp(v, "native", 6) || !_strnicmp(v, "nativo", 6) || !_strnicmp(v, "off", 3))
        return 30;
    r = atoi(v);
    if (r < 30) return 30;
    if (r > 360) return 360;
    return r;
}

static void ReadIni(void)
{
    char buf[64];
    int r;
    GetPrivateProfileStringA("GrooveTweaks", "FrameRate", "120", buf, sizeof buf, g_ini);
    r = ParseRate(buf);
    if (r != g_rate || !g_logged_extra) {
        Log("FrameRate = %s (%d draws per second%s)", buf, r, r <= 30 ? ", native: no interpolation" : "");
        g_rate = r;
    }
    {
        float a = 0.0f, f;
        GetPrivateProfileStringA("GrooveTweaks", "Aspect", "auto", buf, sizeof buf, g_ini);
        if (!_strnicmp(buf, "original", 8))
            a = 4.0f / 3.0f;
        else if (_strnicmp(buf, "auto", 4)) {   /* "16:9" or a number like 1.78 */
            char *colon = strchr(buf, ':');
            a = colon ? (float)atof(buf) / (float)atof(colon + 1) : (float)atof(buf);
            if (!(a >= 0.5f && a <= 6.0f)) a = 0.0f;
        }
        GetPrivateProfileStringA("GrooveTweaks", "FOV", "1.0", buf, sizeof buf, g_ini);
        f = (float)atof(buf);
        if (f < 0.5f) f = 0.5f;
        if (f > 2.0f) f = 2.0f;
        {
            static const char *zk[3] = {"TitleZoom", "OptionsZoom", "LoadZoom"}, *hk[3] = {"TitleHeight", "OptionsHeight", "LoadHeight"};
            int i;
            for (i = 0; i < 3; i++) {
                int set;
                float v;
                GetPrivateProfileStringA("GrooveTweaks", zk[i], "auto", buf, sizeof buf, g_ini);
                set = _strnicmp(buf, "auto", 4) != 0; v = (float)atof(buf);
                if (set && (v < 0.5f || v > 5.0f)) set = 0;
                if (set != g_scene_zoom_set[i] || (set && v != g_scene_zoom[i])) {
                    g_scene_zoom_set[i] = set; g_scene_zoom[i] = v; g_proj_dirty = 1;
                }
                GetPrivateProfileStringA("GrooveTweaks", hk[i], "auto", buf, sizeof buf, g_ini);
                set = _strnicmp(buf, "auto", 4) != 0; v = (float)atof(buf);
                g_scene_height_set[i] = set; g_scene_height[i] = v;
            }
        }
        if (a != g_aspect || f != g_fov) {
            g_aspect = a; g_fov = f; g_proj_dirty = 1;
            Log("Aspect = %s (%.3f), FOV = %.2f", a == 0.0f ? "auto" : buf[0] ? "set" : "?", a, f);
        }
    }
}

static DWORD WINAPI IniWatch(LPVOID unused)
{
    WIN32_FILE_ATTRIBUTE_DATA a;
    FILETIME last = {0, 0};
    (void)unused;
    for (;;) {
        if (GetFileAttributesExA(g_ini, GetFileExInfoStandard, &a) &&
            CompareFileTime(&a.ftLastWriteTime, &last) != 0) {
            last = a.ftLastWriteTime;
            ReadIni();
        }
        Sleep(1000);
    }
    return 0;
}

/* ---------------------------------------------------------------------------------------------------------------
 * Pause menu: a "Groove Tweaks" row (before "Continuar") opens our page, built like the game's "Opciones diversas"
 * (title, blank, label row + value row on the same line, back). The game's menus are descriptors {y, dy, count,
 * cursor, items, tick} of 0x18-byte items {text, selectable, callback(arg), arg, draw flags, input mask}; the current
 * one is [0x583770], a sub-page is opened by pushing it (0x4170A0) and making ours current; back pops it. The pause
 * root (0x571DA0, items 0x583780) is handled every frame by 0x419280, which calls the input function 0x418EE0(desc)
 * at 0x4192F3: there the row is added to a copy of its items. The same menu is the title screen's "Opciones"
 * (mode 5), so the row is there too.
 * ------------------------------------------------------------------------------------------------------------- */
#define MENU_INPUT_CALL 0x004192F3u
#define MENU_INPUT      0x00418EE0u
#define PAUSE_ROOT      0x00571DA0u
#define PAUSE_ITEMS     0x00583780u
#define CUR_MENU        0x00583770u
#define MENU_PUSH       0x004170A0u
#define MENU_BACK_CB    0x004171A0u   /* "Volver ..." rows */
#define IN_LEVEL        0x00584240u
#define PRESSED         0x005FCB08u   /* 0x20 right, 0x80 left, 0x4000 accept */

#define BACK_TEXT_ITEM  0x00584128u   /* "Volver al menú principal" item of "Opciones diversas" (its text pointer) */

struct menu_item { const char *text; int selectable; int (__cdecl *cb)(int); int arg; int flags; int mask; };
struct menu_desc { int y, dy, count, cursor; struct menu_item *items; void *tick; };

static struct menu_item g_root_items[16];
static struct menu_item g_page_items[10];
static struct menu_desc g_page = {26, 20, 10, 2, g_page_items, 0};
static struct menu_item g_scene_items[14];
static struct menu_desc g_scenes = {36, 20, 14, 1, g_scene_items, 0};
static char g_scene_text[6][80];
static char g_rate_text[16], g_aspect_text[24], g_fov_text[16];
static const int k_rates[] = {30, 60, 75, 90, 100, 120, 144, 165, 180, 240, 360};

static void Save(const char *key, const char *value)
{
    if (!WritePrivateProfileStringA("GrooveTweaks", key, value, g_ini))
        Log("Could not save %s to the INI", key);
    Log("Menu: %s = %s", key, value);
}

static void RateText(void)
{
    if (g_rate <= 30) strcpy(g_rate_text, "Nativo");
    else snprintf(g_rate_text, sizeof g_rate_text, "%d", g_rate);
}

static int __cdecl RateRow(int arg)
{
    int pressed = *(volatile int *)PRESSED, i, n = sizeof k_rates / sizeof k_rates[0], sel = -1;
    char buf[16];
    (void)arg;
    if (pressed & 0xA0) {
        for (i = 0; i < n; i++)
            if (k_rates[i] == g_rate) sel = i;
        if (sel < 0) {   /* a value from the INI outside the list: go to the next one up or down */
            for (sel = 0; sel < n && k_rates[sel] < g_rate; sel++) ;
            if (pressed & 0x80) sel--;
        } else
            sel += (pressed & 0x20) ? 1 : -1;
        sel = (sel + n) % n;
        g_rate = k_rates[sel];
        ((void (__cdecl *)(int, int, int))PLAY_SOUND)(0, -0x80, 8);
        if (g_rate <= 30) strcpy(buf, "native"); else snprintf(buf, sizeof buf, "%d", g_rate);
        Save("FrameRate", buf);
    }
    RateText();
    return 0;
}

/* Screen shape and field of view rows: they write the INI like the frame rate; an INI edit shows here at once. */
static const struct { float ratio; const char *name, *ini; } k_aspects[] = {
    {0.0f, "Autom\xE1tica", "auto"}, {4.0f / 3.0f, "Original 4:3", "original"}, {16.0f / 10.0f, "16:10", "16:10"},
    {16.0f / 9.0f, "16:9", "16:9"}, {21.0f / 9.0f, "21:9", "21:9"}, {32.0f / 9.0f, "32:9", "32:9"},
};
#define N_ASPECTS (int)(sizeof k_aspects / sizeof k_aspects[0])

static int AspectIndex(void)
{
    int i;
    for (i = 0; i < N_ASPECTS; i++)
        if (k_aspects[i].ratio == 0.0f ? g_aspect == 0.0f : g_aspect > k_aspects[i].ratio - 0.01f && g_aspect < k_aspects[i].ratio + 0.01f)
            return i;
    return -1;
}

static void PageTexts(void)
{
    int a = AspectIndex();
    RateText();
    if (a >= 0) strcpy(g_aspect_text, k_aspects[a].name);
    else snprintf(g_aspect_text, sizeof g_aspect_text, "%.2f:1", g_aspect);
    snprintf(g_fov_text, sizeof g_fov_text, "%.2f", g_fov);
}

static int __cdecl AspectRow(int arg)
{
    int pressed = *(volatile int *)PRESSED, sel = AspectIndex();
    (void)arg;
    if (pressed & 0xA0) {
        sel = sel < 0 ? 0 : (sel + ((pressed & 0x20) ? 1 : -1) + N_ASPECTS) % N_ASPECTS;
        g_aspect = k_aspects[sel].ratio;
        g_proj_dirty = 1;
        ((void (__cdecl *)(int, int, int))PLAY_SOUND)(0, -0x80, 8);
        Save("Aspect", k_aspects[sel].ini);
    }
    PageTexts();
    return 0;
}

static int __cdecl FovRow(int arg)
{
    int pressed = *(volatile int *)PRESSED;
    char buf[16];
    (void)arg;
    if (pressed & 0xA0) {
        float f = g_fov + ((pressed & 0x20) ? 0.05f : -0.05f);
        f = (float)(int)(f * 20.0f + 0.5f) / 20.0f;   /* keep it on the 0.05 steps */
        if (f > 2.0f) f = 0.5f;
        if (f < 0.5f) f = 2.0f;
        g_fov = f;
        g_proj_dirty = 1;
        ((void (__cdecl *)(int, int, int))PLAY_SOUND)(0, -0x80, 8);
        snprintf(buf, sizeof buf, "%.2f", f);
        Save("FOV", buf);
    }
    PageTexts();
    return 0;
}

/* Menu scenes page: zoom and camera height of the title, options and load/save scenes. Left/right change the value
 * (from what is shown), accept sets it back to auto. */
static const char *const k_scene_names[3] = {"la pantalla de t\xEDtulo", "la pantalla de opciones", "la pantalla de carga"};
static char g_scene_label[6][64];

static void SceneTexts(void)   /* "(por defecto)" only while the value is the screen's own */
{
    int i;
    for (i = 0; i < 3; i++) {
        int m = k_scene_modes[i];
        float z = SceneZoom(m), za = SceneZoomAuto(m);
        int h = Round(SceneHeight(m)), ha = Round(SceneHeightAuto(m));
        snprintf(g_scene_label[i * 2], sizeof g_scene_label[0], "FOV de %s", k_scene_names[i]);
        snprintf(g_scene_label[i * 2 + 1], sizeof g_scene_label[0], "Posici\xF3n vertical de la c\xE1mara en %s", k_scene_names[i]);
        snprintf(g_scene_text[i * 2], sizeof g_scene_text[0], "%.2f%s", z,
                 Round(z * 100.0f) == Round(za * 100.0f) ? " (por defecto)" : "");
        snprintf(g_scene_text[i * 2 + 1], sizeof g_scene_text[0], "%d%s", h, h == ha ? " (por defecto)" : "");
    }
}

static void SceneChange(int row)
{
    static const char *keys[6] = {"TitleZoom", "TitleHeight", "OptionsZoom", "OptionsHeight", "LoadZoom", "LoadHeight"};
    int pressed = *(volatile int *)PRESSED, i = row / 2, m = k_scene_modes[i];
    char buf[16];
    if (pressed & 0x4000) {                         /* accept: back to auto */
        if (row & 1) g_scene_height_set[i] = 0; else g_scene_zoom_set[i] = 0;
        strcpy(buf, "auto");
    } else if (pressed & 0xA0) {
        int up = (pressed & 0x20) != 0;
        if (row & 1) {
            float h = SceneHeight(m) + (up ? 10.0f : -10.0f);
            h = (float)(int)(h >= 0 ? h / 10.0f + 0.5f : h / 10.0f - 0.5f) * 10.0f;
            if (h > 1000.0f) h = 1000.0f;
            if (h < -1000.0f) h = -1000.0f;
            g_scene_height[i] = h; g_scene_height_set[i] = 1;
            snprintf(buf, sizeof buf, "%d", (int)h);
        } else {
            float z = SceneZoom(m) + (up ? 0.01f : -0.01f);
            z = (float)(int)(z * 100.0f + 0.5f) / 100.0f;
            if (z > 4.0f) z = 4.0f;
            if (z < 0.5f) z = 0.5f;
            g_scene_zoom[i] = z; g_scene_zoom_set[i] = 1;
            snprintf(buf, sizeof buf, "%.2f", z);
        }
    } else {
        SceneTexts();
        return;
    }
    g_proj_dirty = 1;
    ((void (__cdecl *)(int, int, int))PLAY_SOUND)(0, -0x80, 8);
    Save(keys[row], buf);
    SceneTexts();
}

#define SCENE_ROW(n) static int __cdecl SceneRow##n(int arg) { (void)arg; SceneChange(n); return 0; }
SCENE_ROW(0) SCENE_ROW(1) SCENE_ROW(2) SCENE_ROW(3) SCENE_ROW(4) SCENE_ROW(5)
static int (__cdecl *const k_scene_rows[6])(int) = {SceneRow0, SceneRow1, SceneRow2, SceneRow3, SceneRow4, SceneRow5};

static int __cdecl OpenScenes(int arg)
{
    struct menu_item *it = g_scene_items;
    int i;
    (void)arg;
    memset(g_scene_items, 0, sizeof g_scene_items);
    it[0].text = "Configuraci\xF3n de c\xE1mara y FOV de los men\xFAs"; it[0].flags = 4;
    for (i = 0; i < 6; i++) {   /* as the game's own pages: a name with arrows (0x41), its value at the right (0x26) */
        it[1 + i * 2].text = g_scene_label[i]; it[1 + i * 2].selectable = 1; it[1 + i * 2].cb = k_scene_rows[i];
        it[1 + i * 2].arg = 7; it[1 + i * 2].flags = 0x41; it[1 + i * 2].mask = 0xA0 | 0x4000;
        it[2 + i * 2].text = g_scene_text[i]; it[2 + i * 2].flags = 0x26;
    }
    it[13].text = *(const char **)BACK_TEXT_ITEM; it[13].selectable = 1; it[13].cb = (int (__cdecl *)(int))MENU_BACK_CB;
    it[13].flags = 4; it[13].mask = 0x4000;
    SceneTexts();
    ((void (__cdecl *)(unsigned int))MENU_PUSH)(*(volatile unsigned int *)CUR_MENU);
    *(volatile unsigned int *)CUR_MENU = (unsigned int)&g_scenes;
    g_scenes.cursor = 1;
    g_scenes_addr = (unsigned int)&g_scenes;
    return 0;
}

/* Pause menu in a level: "Salir al escritorio" closes the game (as closing its window). */
static int __cdecl QuitGame(int arg)
{
    HWND w = GetActiveWindow();
    (void)arg;
    Log("Menu: quit to desktop");
    if (!w || !PostMessageA(w, WM_CLOSE, 0, 0))
        ExitProcess(0);
    return 0;
}

static int __cdecl OpenPage(int arg)
{
    (void)arg;
    ((void (__cdecl *)(unsigned int))MENU_PUSH)(*(volatile unsigned int *)CUR_MENU);
    *(volatile unsigned int *)CUR_MENU = (unsigned int)&g_page;
    g_page_items[9].text = *(const char **)BACK_TEXT_ITEM;   /* the game's own text, set up after the DLL loads */
    g_page.cursor = 2;
    PageTexts();
    return 0;
}

static void BuildPage(void)
{
    struct menu_item *it = g_page_items;
    memset(g_page_items, 0, sizeof g_page_items);
    it[0].text = "Groove Tweaks"; it[0].flags = 4;
    it[1].text = ""; it[1].flags = 4;
    it[2].text = "Interpolaci\xF3n"; it[2].selectable = 1; it[2].cb = RateRow; it[2].arg = 7; it[2].flags = 0x41; it[2].mask = 0xA0;
    it[3].text = g_rate_text; it[3].flags = 0x26;
    it[4].text = "Proporci\xF3n"; it[4].selectable = 1; it[4].cb = AspectRow; it[4].arg = 7; it[4].flags = 0x41; it[4].mask = 0xA0;
    it[5].text = g_aspect_text; it[5].flags = 0x26;
    it[6].text = "Campo de visi\xF3n"; it[6].selectable = 1; it[6].cb = FovRow; it[6].arg = 7; it[6].flags = 0x41; it[6].mask = 0xA0;
    it[7].text = g_fov_text; it[7].flags = 0x26;
    it[8].text = "Configuraci\xF3n de c\xE1mara y FOV de los men\xFAs"; it[8].selectable = 1; it[8].cb = OpenScenes; it[8].flags = 4; it[8].mask = 0x4000;
    it[9].text = ""; it[9].selectable = 1; it[9].cb = (int (__cdecl *)(int))MENU_BACK_CB;
    it[9].flags = 4; it[9].mask = 0x4000;
    PageTexts();
}

int __cdecl __attribute__((force_align_arg_pointer)) MenuInput(struct menu_desc *desc)
{
    if (desc == &g_page)
        PageTexts();   /* an INI edit shows at once */
    if (desc == &g_scenes)
        SceneTexts();
    if ((unsigned int)desc == PAUSE_ROOT) {
        if (desc->count > 0 && desc->count < 15) {
            int n = desc->count, i;
            struct menu_item *src = (struct menu_item *)PAUSE_ITEMS;
            for (i = 0; i < 7 && i < n; i++) g_root_items[i] = src[i];
            memset(&g_root_items[7], 0, sizeof g_root_items[7]);
            g_root_items[7].text = "Groove Tweaks"; g_root_items[7].selectable = 1; g_root_items[7].cb = OpenPage;
            g_root_items[7].flags = 4; g_root_items[7].mask = 0x4000;
            for (i = 7; i < n; i++) g_root_items[i + 1] = src[i];
            desc->items = g_root_items;
            desc->count = n + 1;
            if (*(volatile int *)PAUSED != 0 && n + 1 < 16) {   /* in a level: quit to desktop, last */
                memset(&g_root_items[n + 1], 0, sizeof g_root_items[0]);
                g_root_items[n + 1].text = "Salir al escritorio"; g_root_items[n + 1].selectable = 1;
                g_root_items[n + 1].cb = QuitGame; g_root_items[n + 1].flags = 4; g_root_items[n + 1].mask = 0x4000;
                desc->count = n + 2;
                desc->dy = 16;   /* one more row: closer rows keep it all on screen (the game's 18 ran off the bottom) */
            } else
                desc->dy = 18;   /* the game's spacing (title screen options) */
        }
    }
    return ((int (__cdecl *)(struct menu_desc *))MENU_INPUT)(desc);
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
        if (dot) { strcpy(dot, ".ini"); strcpy(g_ini, path); strcpy(dot, ".log"); }
        g_log = fopen(path, "w");
        Log("GrooveTweaks " VERSION);
        ReadIni();
        CloseHandle(CreateThread(NULL, 0, IniWatch, NULL, 0, NULL));
        QueryPerformanceFrequency(&g_freq);
        if (HookCall(RENDER_CALL, RENDER, (const void *)RenderTwice))
            Log("Render hooked: extra draws by FrameRate");
        else
            Log("Render call not as expected at 0x%X: not groove.exe 2001 Spanish? Nothing patched.", RENDER_CALL);
        BuildPage();
        if (HookCall(0x41A476, 0x402910, (const void *)Projection) && HookCall(0x41E308, 0x402910, (const void *)Projection))
            Log("Projection hooked: 3D view fits the screen");
        else
            Log("Projection calls not as expected: the 3D view keeps the 4:3 shape");
        {
            unsigned int i, ok = 0, n = sizeof k_emit_sites / sizeof k_emit_sites[0];
            for (i = 0; i < n; i++)
                ok += HookCall(k_emit_sites[i].site, k_emit_sites[i].target, EmitWrapper(k_emit_sites[i].target)) != 0;
            Log("2D on wide screens: %u of %u emitter calls hooked", ok, n);
            for (i = 0, ok = 0; i < sizeof k_sprite_sites / sizeof k_sprite_sites[0]; i++) {
                unsigned int *op = (unsigned int *)k_sprite_sites[i];
                DWORD old;
                if (*op == 0x0056E1DCu && VirtualProtect(op, 4, PAGE_EXECUTE_READWRITE, &old)) {
                    *op = (unsigned int)&g_sprite_x;
                    VirtualProtect(op, 4, old, &old);
                    ok++;
                }
            }
            Log("3D sprites on wide screens: %u of 2 sites patched", ok);
            ok = PatchFxJump() + PatchOperand(0x42C8F8, 0x56E430, &g_fx_flat) + PatchOperand(0x434D4E, 0x56E444, &g_fx_pool);
            Log("Particles on wide screens: %u of 3 sites patched", ok);
            {
                static const unsigned char push1c4[5] = {0x68, 0xC4, 0x01, 0x00, 0x00};
                unsigned char code[5] = {0xE8};
                int rel = (int)((UINT_PTR)BitmapStub - (0x43C0D7 + 5));
                DWORD old;
                if (!memcmp((void *)0x43C0D7, push1c4, 5) && HookCall(0x41B54F, 0x43B990, (const void *)BitmapTiled) &&
                    VirtualProtect((void *)0x43C0D7, 5, PAGE_EXECUTE_READWRITE, &old)) {
                    memcpy(code + 1, &rel, 4);
                    memcpy((void *)0x43C0D7, code, 5);
                    VirtualProtect((void *)0x43C0D7, 5, old, &old);
                    FlushInstructionCache(GetCurrentProcess(), (void *)0x43C0D7, 5);
                    Log("Bitmaps on wide screens: hooked");
                } else
                    Log("Bitmap draw not as expected: level select pictures stay stretched");
            }
        }
        if (!HookCall(0x41B2D1, PLAY_SOUND, (const void *)MapSound))
            Log("Level select sound call not as expected: its sound may repeat");
        if (HookCall(MENU_INPUT_CALL, MENU_INPUT, (const void *)MenuInput))
            Log("Menu: \"Groove Tweaks\" row added to the pause menu");
        else
            Log("Menu: code not as expected at 0x%X, no menu row (the INI still applies)", MENU_INPUT_CALL);
        if (!HookCall(0x43813E, LIST_DRAW, (const void *)ListDraw) || !HookCall(0x54AC96, LIST_DRAW, (const void *)ListDraw))
            Log("2D list draw calls not as expected: menus are not blended");
        if (HookCall(ANIM_DRAW_CALL, MODEL_DRAW, (const void *)AnimDrawStub))
            Log("Animation blending on");
        else
            Log("Model draw call not as expected at 0x%X: no animation blending", ANIM_DRAW_CALL);
    }
    return TRUE;
}
