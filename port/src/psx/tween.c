/*
 * tween.c: the 60 FPS mode (fps_limit=60).
 *
 * The game moves in fixed steps, 30 a second, and its drawing changes its own
 * state, so it can neither run nor draw more often. Instead, the list of each
 * step is drawn twice (libgpu.c): first with every vertex where it was halfway
 * between the last step and this one, and then as it is. The first picture is
 * shown for a blank while the game is busy with the next step.
 *
 * The GTE (gte.c) works out that halfway position when it projects a vertex.
 * What the game says nothing about holds still in the level and only the
 * camera moves (psx_tween_camera, once a step). For what moves by itself, the
 * game names each matrix it makes (psx_tween_matrix): the same name in the
 * step before gives where it was.
 */
#include <math.h>
#include <string.h>

#include "libgte.h"
#include "psx_internal.h"
#include "psxpc.h"

static uint32_t step = 2; /* the display's switches: one for each step the game draws */

typedef struct
{
    double m[3][3], t[3];
} Affine;

static struct
{
    uint32_t step; /* of m and pos */
    double m[3][3], pos[3];
    int middle;    /* there is a halfway for this step */
} cam;

/* view coordinates of this step (0) and of the last (1) to those of the halfway camera, for what is still */
static Affine to_middle[2];

/* ---- 3x3 matrices ------------------------------------------------------------- */

static void mul(double r[3][3], const double a[3][3], const double b[3][3])
{
    double t[3][3];
    int i, j;

    for (i = 0; i < 3; i++)
    {
        for (j = 0; j < 3; j++)
        {
            t[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j];
        }
    }
    memcpy(r, t, sizeof(t));
}

static int invert(double r[3][3], const double a[3][3])
{
    double t[3][3], det;
    int i, j;

    for (i = 0; i < 3; i++)
    {
        for (j = 0; j < 3; j++)
        {
            int i1 = (j + 1) % 3, i2 = (j + 2) % 3, j1 = (i + 1) % 3, j2 = (i + 2) % 3;

            t[i][j] = a[i1][j1] * a[i2][j2] - a[i1][j2] * a[i2][j1];
        }
    }
    det = a[0][0] * t[0][0] + a[0][1] * t[1][0] + a[0][2] * t[2][0];
    if (fabs(det) < 1e-9)
    {
        return 0;
    }
    for (i = 0; i < 3; i++)
    {
        for (j = 0; j < 3; j++)
        {
            r[i][j] = t[i][j] / det;
        }
    }
    return 1;
}

/* The matrix that done twice is a: half of a turn (Denman and Beavers). */
static int half_turn(double r[3][3], const double a[3][3])
{
    double y[3][3], z[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, yi[3][3], zi[3][3];
    int n, i, j;

    memcpy(y, a, sizeof(y));
    for (n = 0; n < 6; n++)
    {
        if (!invert(yi, y) || !invert(zi, z))
        {
            return 0;
        }
        for (i = 0; i < 3; i++)
        {
            for (j = 0; j < 3; j++)
            {
                y[i][j] = (y[i][j] + zi[i][j]) / 2;
                z[i][j] = (z[i][j] + yi[i][j]) / 2;
            }
        }
    }
    memcpy(r, y, sizeof(y));
    return 1;
}

static void apply(double out[3], const Affine *a, const double v[3])
{
    int i;

    for (i = 0; i < 3; i++)
    {
        out[i] = a->m[i][0] * v[0] + a->m[i][1] * v[1] + a->m[i][2] * v[2] + a->t[i];
    }
}

/* ---- the camera ----------------------------------------------------------------- */

/* A turn or a move in one step that is a cut to another view, not a motion. */
#define CUT_COS  0.70 /* 45 degrees */
#define CUT_MOVE 1500.0

PSXAPI void psx_tween_camera(const void *matrix, int x, int y, int z)
{
    const MATRIX *m = (const MATRIX *)matrix;
    double was[3][3], pos_was[3], inv[3][3], inv_was[3][3], turn[3][3], middle[3][3], moved = 0, d[3];
    int i, j, k, follows = cam.step + 1 == step;

    if (!psx_fps60 || cam.step == step)
    {
        return;
    }
    memcpy(was, cam.m, sizeof(was));
    memcpy(pos_was, cam.pos, sizeof(pos_was));
    for (i = 0; i < 3; i++)
    {
        for (j = 0; j < 3; j++)
        {
            cam.m[i][j] = m->m[i][j] / 4096.0;
        }
    }
    cam.pos[0] = x;
    cam.pos[1] = y;
    cam.pos[2] = z;
    cam.step = step;
    cam.middle = 0;
    psx_gte_middle(NULL);
    if (!follows || !invert(inv, cam.m) || !invert(inv_was, was))
    {
        return;
    }
    mul(turn, was, inv);
    for (i = 0; i < 3; i++)
    {
        d[i] = cam.pos[i] - pos_was[i];
        moved += d[i] * d[i];
    }
    if ((turn[0][0] + turn[1][1] + turn[2][2] - 1) / 2 < CUT_COS || moved > CUT_MOVE * CUT_MOVE || !half_turn(middle, turn))
    {
        if (psx_trace_on)
        {
            psx_log("tween: a cut at step %u (moved %.0f)\n", step, sqrt(moved));
        }
        return;
    }
    mul(middle, middle, cam.m); /* the halfway camera's; its place is the mean of the two */
    for (k = 0; k < 2; k++)
    {
        double side = k == 0 ? 0.5 : -0.5;

        mul(to_middle[k].m, middle, k == 0 ? inv : inv_was);
        for (i = 0; i < 3; i++)
        {
            to_middle[k].t[i] = side * (middle[i][0] * d[0] + middle[i][1] * d[1] + middle[i][2] * d[2]);
        }
    }
    cam.middle = 1;
    psx_gte_middle(to_middle[0].m);
}

PSXAPI void psx_tween_none(void)
{
    cam.middle = 0;
}

PSXAPI int psx_tween_enabled(void)
{
    return psx_fps60;
}

/* Whether the list the game draws after its display switch was made with a halfway. */
int psx_tween_ready(void)
{
    return psx_fps60 && cam.middle && cam.step + 1 == step;
}

/* The display switched: the next step begins. */
void psx_tween_step(void)
{
    step++;
    psx_gte_middle(NULL); /* until the camera is known */
}

/* ---- what moves ------------------------------------------------------------------- */

typedef struct
{
    const void *a;
    int b;
    uint32_t step, step_was; /* when it was now, and was */
    MATRIX now, was;
} Named;

#define NAMED 4096
static Named named[NAMED];

#define RECENT 32
static struct
{
    MATRIX m;
    double was[3][4]; /* from the model to the halfway camera's view, as it was */
} recent[RECENT]; /* those of this step with a place in the last, the newest at recent_next - 1 */
static int recent_next, recent_count;
static uint32_t recent_step;

/* An object further than this from where it was did not move there. */
#define JUMP 1200.0

PSXAPI void psx_tween_matrix(const void *matrix, const void *a, int b)
{
    const MATRIX *m = (const MATRIX *)matrix;
    uint32_t h = ((uint32_t)(size_t)a >> 2) * 0x9E3779B1u ^ (uint32_t)b * 0x85EBCA77u;
    double now[3], was[3], p[3], far_off = 0;
    Named *n = NULL, *oldest = NULL;
    int i, j;

    if (!psx_fps60)
    {
        return;
    }
    h ^= h >> 15;
    for (i = 0; i < 8; i++)
    {
        Named *at = &named[(h + i) % NAMED];

        if (at->a == a && at->b == b)
        {
            n = at;
            break;
        }
        if (oldest == NULL || at->step < oldest->step)
        {
            oldest = at;
        }
    }
    if (n == NULL)
    {
        n = oldest;
        n->a = a;
        n->b = b;
        n->step = n->step_was = 0;
    }
    if (n->step != step) /* a second one in a step is the same thing drawn again */
    {
        n->was = n->now;
        n->step_was = n->step;
    }
    n->now = *m;
    n->step = step;
    if (!cam.middle || cam.step != step || n->step_was + 1 != step)
    {
        return;
    }
    for (i = 0; i < 3; i++)
    {
        p[i] = m->t[i];
    }
    apply(now, &to_middle[0], p);
    for (i = 0; i < 3; i++)
    {
        p[i] = n->was.t[i];
    }
    apply(was, &to_middle[1], p);
    for (i = 0; i < 3; i++)
    {
        far_off += (now[i] - was[i]) * (now[i] - was[i]);
    }
    if (far_off > JUMP * JUMP)
    {
        return;
    }
    if (recent_step != step)
    {
        recent_step = step;
        recent_next = recent_count = 0;
    }
    i = recent_next;
    recent_next = (recent_next + 1) % RECENT;
    recent_count += recent_count < RECENT;
    recent[i].m = *m;
    for (j = 0; j < 3; j++)
    {
        int k;

        for (k = 0; k < 3; k++)
        {
            recent[i].was[j][k] = (to_middle[1].m[j][0] * n->was.m[0][k] + to_middle[1].m[j][1] * n->was.m[1][k] +
                                   to_middle[1].m[j][2] * n->was.m[2][k]) / 4096.0;
        }
        recent[i].was[j][3] = was[j];
    }
    psx_gte_middle_changed(); /* the GTE may have it already */
}

/* The GTE's matrix was loaded: what it was in the last step, or NULL for what is still. */
const double *psx_tween_find(const int16_t rt[3][3], const int32_t tr[3])
{
    int n;

    if (recent_step != step)
    {
        return NULL;
    }
    for (n = 1; n <= recent_count; n++)
    {
        int i = (recent_next - n + RECENT) % RECENT;

        if (recent[i].m.t[0] == tr[0] && recent[i].m.t[1] == tr[1] && recent[i].m.t[2] == tr[2] &&
            memcmp(recent[i].m.m, rt, sizeof(int16_t) * 9) == 0)
        {
            return &recent[i].was[0][0];
        }
    }
    return NULL;
}
