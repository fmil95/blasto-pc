/*
 * aim.c: the crosshair of the normal play, and the launcher's options for an easier game.
 *
 * The game has a reticle only in its aiming mode. A shot (func_8008E160)
 * leaves from the gun in the direction the body has, tipped as its torso is,
 * and the camera is well above the gun: what the shot is over on the screen
 * depends on how far it gets. So the crosshair is where it would hit.
 */
#include "common.h"
#include "psyq.h"
#include "../../../decomp/src/blasto/blasto.h"
#include "psxpc.h"
#include "aim.h"

#define PAD(type, at)     (*(type *)(D_800CDC9C + (at)))
#define OBJ(o, type, at)  (*(type *)((o) + (at)))

extern u8 *D_800CDC9C;
extern void *func_80059A3C(VECTOR *pos, VECTOR *dir, s32 kind, s32 check);
extern s32 func_800871A8(s32 *a, s16 *b, long *sxy);
extern s32 D_801F43A0[8];
extern u8 *D_800CCF98;
extern s32 D_800CDC24, D_800CDC28, D_800CDD38, D_800CDD64, D_800CDD7C, D_800CDD84, D_800CDE04, D_800CDEF4, D_800CDEF8;
extern s32 D_800CCD34;
extern u8 *D_800CDC6C; /* the levels loaded */
extern s16 *func_800589CC(void *o, s32 which); /* a polygon the object touches; 4 is the one under it */
extern s16 D_800CD430, D_800CD432, D_800CD436, D_800CD51A;
extern u8 D_800CD554[], D_800CD61C[];
extern s32 func_80062D60(s32 o, u8 *script, u8 *kind, s32 a);
extern s32 func_80062E50(s32 o, s32 n, ...);
extern void func_8008B584(void);
extern s32 func_80094EA8(void);
extern u32 *D_800CDCC4;
extern MATRIX D_801F4788;
extern u8 D_800C42AC[]; /* the weapons, 0x28 bytes each */
extern s32 D_800CCCD8;  /* on the ground */
extern u8 *D_800CDE90, *D_800CDCE8;
extern s32 D_800CDD90;
extern s32 func_8004FD0C(u8 *o, MATRIX *mat, s32 joint);

/* func_80059A3C, and nothing it leaves behind for the game's own next step: is something
 * between pos and pos + dir? dir then ends there. */
static s32 ray(VECTOR *pos, VECTOR *dir, s32 kind)
{
    s32 *const globals[] = {&D_800CDC24, &D_800CDC28, &D_800CDD38, &D_800CDD64, &D_800CDD7C,
                            &D_800CDD84, &D_800CDE04, &D_800CDEF4, &D_800CDEF8, (s32 *)&D_800CCF98};
    s32 saved[10], hit[8], pad[16];
    s32 i, r;

    for (i = 0; i < 10; i++)
    {
        saved[i] = *globals[i];
    }
    for (i = 0; i < 8; i++)
    {
        hit[i] = D_801F43A0[i];
    }
    for (i = 0; i < 16; i++)
    {
        pad[i] = ((s32 *)SCRATCHPAD_ADDR(0))[i];
    }
    D_800CDD38 = 0; /* no polygon to try first */
    D_800CDD64 = 0; /* nor what happens on touching one */
    r = func_80059A3C(pos, dir, kind, 0) != NULL;
    for (i = 0; i < 10; i++)
    {
        *globals[i] = saved[i];
    }
    for (i = 0; i < 8; i++)
    {
        D_801F43A0[i] = hit[i];
    }
    for (i = 0; i < 16; i++)
    {
        ((s32 *)SCRATCHPAD_ADDR(0))[i] = pad[i];
    }
    return r;
}

#define SWITCH(function, key) /* on if not in blasto.ini */ \
    s32 function(void)                          \
    {                                           \
        static s32 setting = -1;                \
                                                \
        if (setting < 0)                        \
        {                                       \
            setting = psx_setting(key, 1) != 0; \
        }                                       \
        return setting;                         \
    }

SWITCH(pc_no_fall_damage, "no_fall_damage")
static SWITCH(keep_weapon, "keep_weapon")
static SWITCH(long_invincibility, "long_invincibility")
static SWITCH(no_one_shots, "no_one_shots")
static SWITCH(weak_panels, "weak_electric_panels")
SWITCH(pc_weak_flames, "weak_flamethrowers")
static SWITCH(weak_enemies, "less_spongy_enemies")

/* An alien's shot is worth a few hundred of the player's 6000 (8000 with the big health), and
 * a charged one, which the aliens' script makes of it, all 6000. */
s32 pc_charged_damage(s32 damage)
{
    s32 half = D_800CD430 != 0 ? 4000 : 3000;

    return no_one_shots() && damage > half ? half : damage;
}

/* The electric panels of Alienville take all of the health in a step, of which the game makes 30
 * a second, where they are steep, and 300 where one can stand on them. With the option all
 * of the full health takes 3.5 seconds, which are 105 steps. The game knows them by the same mark
 * as lava, which goes on as it is: Alienville's is flat and at one height, where no panel is. */
#define ALIENVILLE 12
#define LAVA_Y     330

s32 pc_panel_damage(u8 *o, s32 damage)
{
    s32 full = D_800CD430 != 0 ? 8000 : 6000;
    u8 *level = D_800CDC6C;
    s16 *floor;

    if (!weak_panels())
    {
        return damage;
    }
    while (level != NULL && (OBJ(level, s32, 0x84) != 1 || OBJ(level, s32, 0x78) != ALIENVILLE))
    {
        level = OBJ(level, u8 *, 0x14);
    }
    if (level == NULL)
    {
        return damage;
    }
    floor = func_800589CC(o, 4);
    if (floor != NULL && (floor[7] & 0xF) == 7 && floor[5] == LAVA_Y && floor[9] == LAVA_Y && floor[13] == LAVA_Y)
    {
        return damage;
    }
    return (full + 104) / 105;
}

/* The flames of the flamethrowers on the spaceport's ramps (the script "HAZJET") take 6000, and kill
 * whoever has no more than that (func_8008C1D0). With the option all of the full health takes 3.5 seconds in them: each flame that hurts takes what the
 * time since the last one is worth, as not every step has one. */
#define FLAME 12 /* the weapon */

s32 pc_flame_damage(s32 weapon, s32 damage, s32 hurts)
{
    static s32 last;
    s32 full = D_800CD430 != 0 ? 8000 : 6000;
    s32 now = PAD(s32, 0x60), steps = now - last;

    if (!pc_weak_flames() || (weapon & 0xFF) != FLAME)
    {
        return damage;
    }
    if (hurts)
    {
        last = now;
    }
    if (steps < 4 || steps > 15) /* the first one; after a hit nothing hurts for three steps */
    {
        steps = 4;
    }
    return (full * steps + 104) / 105;
}

/* The health an enemy starts with. Bosc's Elite Guards have theirs, 1600, from the table of the
 * classes; the metal poles that come out of the ground and throw fireballs, 2000, from their script. */
s32 pc_enemy_health(u8 *o, s32 health)
{
    u8 *model = OBJ(o, u8 *, 0x64);

    if (model == NULL || health <= 0 || !weak_enemies())
    {
        return health;
    }
    if (strcmp((char *)model + 0x1C, "ELITE") == 0)
    {
        return health * 3 / 4;
    }
    if (strcmp((char *)model + 0x1C, "TURRET") == 0)
    {
        return health * 67 / 100;
    }
    return health;
}

/* Nothing hurts the player while the field at 0x4E0 is 2: the script "casper" sets that for some
 * steps as the player comes back, and makes them blink. Here both go on for as many more. */
extern s32 D_800CCD0C; /* the level stands still: it loads, or the player comes back */
#define SAFE   PAD(s16, 0x4E0)
#define HIDDEN OBJ(PAD(u8 *, 0x54), s16, 0x484)
static s32 safe_state; /* 1: back, 2: the script's steps, 3: ours */
static s32 safe_last;  /* the game's step count at our last step */
static s32 safe_steps; /* steps in this state, without those of the pause menu: the script stands still there as well */
static s32 safe_length;

void pc_respawned(void)
{
    s16 weapon = D_800CD432, ammo = D_800CD436, last = D_800CD51A;

    func_8008B584();
    if (keep_weapon() && weapon != 0)
    {
        D_800CD432 = weapon;
        D_800CD436 = ammo;
        D_800CD51A = last;
        func_80062E50(func_80062D60(PAD(s32, 0x54), D_800CD61C, D_800CD554, 0), 1, weapon); /* as func_800942EC */
    }
    safe_state = long_invincibility();
    safe_last = PAD(s32, 0x60);
    safe_steps = 0;
}

void pc_invincibility(void)
{
    s32 step = PAD(s32, 0x60), before = safe_last;

    safe_last = step;
    if (safe_state == 0)
    {
        return;
    }
    if (step < before || SAFE == 1) /* another level, or the power-up that does the same */
    {
        HIDDEN = 0;
        safe_state = 0;
        return;
    }
    if (D_800CCD0C != 0 || PAD(s16, 0x164) != 0) /* the scripts stand still */
    {
        return;
    }
    safe_steps++;
    if (safe_state == 1)
    {
        if (SAFE == 2)
        {
            safe_state = 2;
            safe_steps = 0;
        }
        else if (safe_steps > 300)
        {
            safe_state = 0;
        }
    }
    else if (safe_state == 2 && SAFE == 0)
    {
        safe_state = 3;
        safe_length = safe_steps;
        safe_steps = 0;
        SAFE = 2;
    }
    else if (safe_state == 2 && safe_steps > 300) /* nothing of the game's lasts this long: what set it is gone */
    {
        safe_state = 0;
        SAFE = 0;
        HIDDEN = 0;
    }
    else if (safe_state == 3 && (safe_steps >= safe_length || D_800CCD08 != 0)) /* or falling into the void */
    {
        safe_state = 0;
        SAFE = 0;
        HIDDEN = 0;
        func_80094EA8(); /* the health picked up meanwhile */
    }
    else if (safe_state == 3)
    {
        HIDDEN = safe_steps >> 1 & 1;
    }
}

s32 pc_floor_below(s32 x, s32 y, s32 z)
{
    VECTOR pos, dir;
    u8 *e, *model;

    /* a platform or the like, from the ones func_80059824 looks through; if it is missed, it is no longer below */
    for (e = PAD(u8 *, 0x48); e != NULL; e = OBJ(e, u8 *, 0x14))
    {
        model = OBJ(e, u8 *, 0x64);
        if (e != PAD(u8 *, 0x54) && model != NULL && OBJ(model, u8 *, 0x58) != NULL && OBJ(e, s32, 0x24) == 0 &&
            OBJ(e, s16, 0x47C) == 0 && OBJ(e, s16, 0x470) == 0 && OBJ(e, s32, 0x1F8) > y - 200 &&
            abs(OBJ(e, s32, 0x1F4) - x) < OBJ(e, s16, 0x20A) && abs(OBJ(e, s32, 0x1FC) - z) < OBJ(e, s16, 0x20A))
        {
            return 1;
        }
    }
    for (; y < 0x7000; y += 3000) /* 16 bits are what a line may have */
    {
        pos.vx = x;
        pos.vy = y;
        pos.vz = z;
        dir.vx = dir.vz = 0;
        dir.vy = 3100;
        if (ray(&pos, &dir, 4))
        {
            return 1;
        }
    }
    return 0;
}

#define RANGE 12000
#define STEP  2000

/* How far a shot gets from `from`; dir is 0x1000 long. */
static s32 shot_length(const s32 *from, const s32 *dir)
{
    VECTOR pos, part;
    s32 at, length = RANGE;
    u8 *e;

    for (at = 0; at < RANGE; at += STEP)
    {
        pos.vx = from[0] + dir[0] * at / 0x1000;
        pos.vy = from[1] + dir[1] * at / 0x1000;
        pos.vz = from[2] + dir[2] * at / 0x1000;
        part.vx = dir[0] * STEP / 0x1000;
        part.vy = dir[1] * STEP / 0x1000;
        part.vz = dir[2] * STEP / 0x1000;
        if (pos.vy < -0x7000 || pos.vy > 0x7000)
        {
            break;
        }
        if (ray(&pos, &part, 1))
        {
            length = at + csqrt((part.vx * part.vx + part.vy * part.vy + part.vz * part.vz) >> 12);
            break;
        }
    }
    /* what can be shot, as func_8008DC60 finds it */
    for (e = PAD(u8 *, 0x44); e != NULL; e = OBJ(e, u8 *, 0x14))
    {
        s32 v[3], along, off;

        if (!(OBJ(e, s32, 0x110) & 0x4802) || OBJ(e, s16, 0x3E4) <= 0 || OBJ(e, s16, 0x470) != 0)
        {
            continue;
        }
        v[0] = OBJ(e, s32, 0x1F4) - from[0];
        v[1] = OBJ(e, s32, 0x1F8) - from[1] - (OBJ(e, s16, 0x20E) == 0 ? OBJ(e, s16, 0x206) * 3 / 4 : 0);
        v[2] = OBJ(e, s32, 0x1FC) - from[2];
        if (abs(v[0]) > RANGE || abs(v[1]) > RANGE || abs(v[2]) > RANGE)
        {
            continue;
        }
        along = (v[0] * dir[0] + v[1] * dir[1] + v[2] * dir[2]) / 0x1000;
        off = v[0] * v[0] + v[1] * v[1] + v[2] * v[2] - along * along;
        if (along > 0 && along < length && off < 300 * 300)
        {
            length = along;
        }
    }
    return length;
}

/* Where a shot would leave the gun now, and which way, 0x1000 long: as func_8008C050 has it, with the
 * arm as it is in the frame of the shot and the body as it happens to be. */
static void gun_now(u8 *o, s32 *from, s32 *dir)
{
    static const s16 posed[] = {0x288, 0x2AC, 0x2B0}; /* the joint the arm starts at, and its frames */
    s32 saved[3], pad[16];
    u8 *skeleton = D_800CDE90, *object = D_800CDCE8;
    s32 joint = D_800CDD90;
    s32 muzzle = D_800C42AC[0x28 + 7];
    MATRIX m;
    s32 i;

    for (i = 0; i < 3; i++)
    {
        saved[i] = OBJ(o, s32, posed[i]);
    }
    for (i = 0; i < 16; i++)
    {
        pad[i] = ((s32 *)SCRATCHPAD_ADDR(0))[i];
    }
    OBJ(o, s32, 0x288) = D_800CCCD8 != 0 && OBJ(o, s32, 0x60) == 0 ? 0xE : 0x1C;
    OBJ(o, s32, 0x2AC) = OBJ(o, s32, 0x2B0) = 0x4800;
    func_8004FD0C(o, &m, OBJ(o, s32, 0x358));
    for (i = 0; i < 3; i++)
    {
        OBJ(o, s32, posed[i]) = saved[i];
        dir[i] = m.m[i][1];
        from[i] = m.t[i] + dir[i] * muzzle / 0x1000;
    }
    for (i = 0; i < 16; i++)
    {
        ((s32 *)SCRATCHPAD_ADDR(0))[i] = pad[i];
    }
    D_800CDE90 = skeleton;
    D_800CDCE8 = object;
    D_800CDD90 = joint;
}

#define THIN 0.62f /* a pixel is that much wider than it is high: strokes are as thick both ways, if they can be */

/* A stroke as func_8009643C's, around x, y; ox, oy is where that was in the last step. */
static void stroke(float x, float y, float ox, float oy, float left, float top, float w, float h)
{
    POLY_F4 *p = (POLY_F4 *)D_800CDD98;
    s32 i;

    D_800CDD98 += sizeof(POLY_F4);
    setPolyF4(p);
    setRGB0(p, 0x32, 0x32, 0xA0);
    for (i = 0; i < 4; i++)
    {
        s16 *xy = &p->x0 + i * 2;
        float dx = left + (i & 1 ? w : 0), dy = top + (i & 2 ? h : 0);

        xy[0] = (s16)(x + dx + 1024.5f) - 1024;
        xy[1] = (s16)(y + dy + 1024.5f) - 1024;
        if (h == 1 && w > 1 && (i & 2))
        {
            dy = top + THIN;
        }
        psx_exact_at(xy, x + dx, y + dy, (x + ox) / 2 + dx, (y + oy) / 2 + dy);
    }
    SetSemiTrans(p, 1);
    addPrim((u8 *)D_800CDCC4 + 0x14, p);
}

/* The aiming mode's reticle is 170 x 80, with ticks of 10. This is at the launcher's 100%. */
#define HALF_W 7.0f
#define HALF_H 3.0f
#define TICK   1.0f

void pc_crosshair(void)
{
    static s32 last_step;
    static float last_x, last_y, near_; /* near_: 1 / length */
    static s32 percent = -1;            /* crosshair_size in blasto.ini: 0 (none) to 200 */
    u8 *o = PAD(u8 *, 0x54), *cam = PAD(u8 *, 0x58);
    s32 from[3], dir[3], at[3];
    s32 step = PAD(s32, 0x60);
    s32 yaw, up, lean, c, s, ahead, high, swims, k;
    s32 shown = last_step == step - 1;
    PsxExact e;
    DVECTOR sxy;
    float x, y, near_now, hw, hh, tick, wide;

    if (percent < 0)
    {
        percent = psx_setting("crosshair_size", 100);
        percent = percent < 0 ? 0 : percent > 200 ? 200 : percent;
    }
    if (percent == 0)
    {
        return;
    }

    /* only with the normal cameras (5 is the one for swimming), alive and in control, and as the reticle out of the
     * water: wading or afloat, but not under it */
    if (o == NULL || cam == NULL || PAD(s32, 0x90) > 4 || PAD(s32, 0x78) != 0 || PAD(s32, 0x7C) != 0 ||
        PAD(s32, 0x328) != 0 || PAD(s16, 0x164) != 0 || D_800CCD08 != 0)
    {
        return;
    }
    swims = PAD(s32, 0x90) == 4;
    if ((OBJ(cam, s16, 0x394) != (swims ? 5 : 1) && OBJ(cam, s16, 0x394) != 7) ||
        (swims ? !pc_afloat(OBJ(o, s32, 0x298)) : PAD(s32, 0x90) != 2 && OBJ(o, s32, 0x27C) < OBJ(o, s32, 0x1F8)))
    {
        return;
    }
    if (swims || OBJ(o, s32, 0x60) != 0)
    {
        /* afloat and on the turkey the body moves with the animation as the gun shoots */
        gun_now(o, from, dir);
    }
    else
    {
        yaw = D_800CCD34 & 0xFFF;
        up = pc_mouse_elevation();
        c = rcos(up);
        s = rsin(up);
        /* where the gun's end is as it shoots: the arm turns around the shoulder */
        ahead = (557 * c - 138 * s) / 0x1000 - 8;
        high = 277 + (557 * s + 138 * c) / 0x1000;
        /* and with the jetpack the whole body leans */
        lean = OBJ(o, s16, 0x23C);
        k = (ahead * rcos(lean) - high * rsin(lean)) / 0x1000;
        high = (ahead * rsin(lean) + high * rcos(lean)) / 0x1000;
        ahead = k;
        c = rcos(up + lean);
        s = rsin(up + lean);
        from[0] = OBJ(o, s32, 0x1F4) + (ahead * rsin(yaw) + 166 * rcos(yaw)) / 0x1000;
        from[1] = OBJ(o, s32, 0x1F8) - high;
        from[2] = OBJ(o, s32, 0x1FC) + (ahead * rcos(yaw) - 166 * rsin(yaw)) / 0x1000;
        dir[0] = rsin(yaw) * c / 0x1000;
        dir[1] = -s;
        dir[2] = rcos(yaw) * c / 0x1000;
    }

    k = shot_length(from, dir);
    near_now = 1.0f / (k > 300 ? k : 300);
    near_ = shown ? near_ + (near_now - near_) / 3 : near_now; /* not at once from a wall to what is behind it */
    for (k = 0; k < 3; k++)
    {
        at[k] = from[k] + (s32)(dir[k] / 4096.0f / near_);
    }
    PushMatrix();
    SetRotMatrix(&D_801F4788);
    k = func_800871A8(at, NULL, (long *)&sxy);
    PopMatrix();
    if (k == 0)
    {
        return;
    }
    x = sxy.vx;
    y = sxy.vy;
    if (psx_exact_load(&sxy, *(u32 *)&sxy, &e))
    {
        x = e.x;
        y = e.y;
    }
    if (x < SCREEN_LEFT || x > SCREEN_RIGHT || y < 0 || y > 240)
    {
        return;
    }
    if (!shown)
    {
        last_x = x;
        last_y = y;
    }
#define STROKE(left, top, w, h) stroke(x, y, last_x, last_y, left, top, w, h)
    hw = HALF_W * percent / 100;
    hh = HALF_H * percent / 100;
    tick = percent > 100 ? TICK * percent / 100 : TICK;
    wide = hw > 1 ? 2 * hw - 1 : 1;
    STROKE((1 - wide) / 2, -hh, wide, 1);
    STROKE((1 - wide) / 2, hh, wide, 1);
    if (percent >= 50) /* no room for them in a smaller one */
    {
        STROKE(-hw, 1 - hh, 1, tick);
        STROKE(hw, 1 - hh, 1, tick);
        STROKE(-hw, hh - tick, 1, tick);
        STROKE(hw, hh - tick, 1, tick);
        STROKE(0, -hh - tick, 1, tick);
        STROKE(0, hh + 1, 1, tick);
    }
    last_x = x;
    last_y = y;
    last_step = step;
}
