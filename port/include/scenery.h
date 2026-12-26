#ifndef SCENERY_H
#define SCENERY_H

/* scenery.c: cell x, y of a level to draw it, whether the game has it loaded
 * or not; NULL if nothing is there. The level is read the first time. */
BlfItem *pc_scenery(Grid *g, s32 x, s32 y);

#endif
