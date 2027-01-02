#ifndef AIM_H
#define AIM_H

/* aim.c: the crosshair, and what is in the way of a line; the launcher's options for an easier game. */

/* Draws the crosshair where the player's shots go, when the player is free to
 * shoot outside the aiming mode, which has a reticle of its own. */
void pc_crosshair(void);
/* Is there a floor somewhere below? */
s32 pc_floor_below(s32 x, s32 y, s32 z);
/* "Remove fall damage" (no_fall_damage=1 in blasto.ini) */
s32 pc_no_fall_damage(void);
/* The player is back after dying: func_8008B584, but for "Keep Special Weapon when respawning"
 * (keep_weapon=1), and the start of "Longer invincibility after dying" (long_invincibility=1) */
void pc_respawned(void);
/* The latter, each step after the scripts */
void pc_invincibility(void);
/* "Disable one-shotting aliens" (no_one_shots=1): what a charged shot takes, of what it would */
s32 pc_charged_damage(s32 damage);
/* "Reduce electric panel damage" (weak_electric_panels=1): what touching a deadly surface takes in a step, of what it would */
s32 pc_panel_damage(u8 *o, s32 damage);
/* "Disable one-shotting flamethrowers" (weak_flamethrowers=1): what a shot of a weapon takes from the player, of what it
 * would; hurts is whether it takes anything now */
s32 pc_weak_flames(void);
s32 pc_flame_damage(s32 weapon, s32 damage, s32 hurts);
/* "Lower enemy sponginess" (less_spongy_enemies=1): the health an enemy starts with, of what it would */
s32 pc_enemy_health(u8 *o, s32 health);
/* actor.c: how far up the mouse aims, 0x1000 a turn; 0 when it does not */
s32 pc_mouse_elevation(void);
/* actor.c: whether that is a swimming animation with the head out of the water */
s32 pc_afloat(s32 anim);

#endif
