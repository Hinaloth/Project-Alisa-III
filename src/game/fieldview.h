/*
 * fieldview.h - the port's map zoom and minimap (F1 menu: Quality of
 * Life). Both draw over the frame the VDP made, and only while the player
 * is on a map with nothing else on screen (no window, menu or battle).
 */
#ifndef PS3_GAME_FIELDVIEW_H
#define PS3_GAME_FIELDVIEW_H

#include <stdbool.h>
#include <stdint.h>

int         FieldView_ZoomChoices(void);
const char *FieldView_ZoomName(int i);

/* While zoomed: the part of the map shown, in screen pixels relative to
 * the normal view (it reaches past all four edges). The game draws people
 * in it too, not just on the normal screen (Obj_SpritePosOnScreenTest). */
bool FieldView_WideRect(int *x0, int *y0, int *x1, int *y1);

/* Draws the map zoomed out into `pixels` (320x224) when a zoom is set for
 * this kind of map; false if the normal frame should stay. */
bool FieldView_Render(uint32_t *pixels);
/* The Zoom in / Zoom out buttons: change this kind of map's zoom (world
 * map or towns) while a map is shown, and say so. Once a frame. */
void FieldView_ZoomKeys(void);
/* The port: an object still being placed on the map (called from
 * Obj_SpritePosOnScreenTest). Objects that stop doing so, such as guards
 * parked out of sight after walking off, get no minimap marker. */
void FieldView_NoteObject(uint32_t obj);
void FieldView_MinimapKey(void);   /* the Minimap button: hide or show it */

/* Draws the minimap in a corner, if it is turned on. */
void FieldView_Minimap(uint32_t *pixels, int frame);

#endif
