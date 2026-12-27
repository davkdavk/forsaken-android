#ifndef CONTROLS_SCREEN_H
#define CONTROLS_SCREEN_H

// The picture of the pad that "controls" shows, in place of a list of bindings. Built with CONTROLS_PICTURE.

#include <stdbool.h>

struct _MENUITEM;
void ControlsScreenShow( struct _MENUITEM *Item );	// a menu's function
bool ControlsScreenOpen( void );
void ControlsScreenClose( void );	// on any button
void ControlsScreenDraw( void );	// last, over everything else

#endif
