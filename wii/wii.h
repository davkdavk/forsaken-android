#ifndef WII_H
#define WII_H
#include "controls.h"
void wii_video_init( void );
void wii_sound_update( void );	// once a frame
void wii_leaks( void );	// test builds only
void wii_guards( const char *when );
void wii_pad_ship( SHIPCONTROL *ctrl );	// adds the pads to the ship's controls
#endif

