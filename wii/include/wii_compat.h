// Included before everything else: names that Linux has and devkitPPC does not.
#ifndef WII_COMPAT_H
#define WII_COMPAT_H
#include <stdint.h>
#include <sys/types.h>
typedef uint8_t u_int8_t;
typedef uint16_t u_int16_t;
typedef uint32_t u_int32_t;
#endif
#ifndef GLOB_ABORTED
#define GLOB_ABORTED GLOB_ABEND
#endif
char *strcasestr( const char *text, const char *find );
#ifdef WII_GAME
// The game reads some memory that it never set. Big blocks are zero on other systems, not here.
#include <stdlib.h>
#define malloc( SIZE ) calloc( 1, SIZE )
#endif
