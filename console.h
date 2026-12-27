#ifndef CONSOLE_H
#define CONSOLE_H

// What the game asks of the parts for the Wii (wii) and the Xbox 360 (x360).

#include "controls.h"

void console_log( const char *text );
void console_pad_ship( SHIPCONTROL *ctrl );	// adds the pads to the ship's controls

#endif
