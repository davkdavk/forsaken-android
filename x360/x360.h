#ifndef X360_H
#define X360_H
#include "../console.h"
#include <stdbool.h>
bool x360_video_init( void );
void x360_sound_start( void );
void x360_log_flush( void );
bool x360_pack_open( void );
const char *x360_pack_list( const char *folder, unsigned *at );
#endif
