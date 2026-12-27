// The game's data files hold little endian numbers.
//
//   LE( *pnt++ )              a number of 1, 2 or 4 bytes read from a file's buffer
//   LE32_COPY( to, from, bytes )  a struct made of 4 byte numbers; LE16_COPY for 2
//   LE16_ARRAY( pnt, n )      turns n numbers of 2 bytes around where they are
//   LE32_ARRAY( pnt, n )      the same for 4 bytes: ints, floats, colours
//   fread_le( ... )           fread() of numbers or of structs made of floats
//
// All of them do nothing on a little endian machine.
#ifndef LENDIAN_INCLUDED
#define LENDIAN_INCLUDED

#if defined( __BYTE_ORDER__ ) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__

#include <stdint.h>
#include <stdio.h>
#include <string.h>

// The files are packed, so numbers can be at any address. Whole number instructions can read those,
// but a PowerPC stops at a float that is not on a multiple of 4: nothing here reads one as a float.
typedef struct { u_int16_t v; } __attribute__(( packed, may_alias )) le_u16;
typedef struct { u_int32_t v; } __attribute__(( packed, may_alias )) le_u32;

static inline void le_copy( void * to, const void * from, size_t size, int width )
{
	size_t i;
	if( width == 2 )
		for( i = 0; i < size / 2; i++ ) ((le_u16 *) to)[i].v = __builtin_bswap16( ((const le_u16 *) from)[i].v );
	else if( width == 4 )
		for( i = 0; i < size / 4; i++ ) ((le_u32 *) to)[i].v = __builtin_bswap32( ((const le_u32 *) from)[i].v );
	else
		memmove( to, from, size );
}

// Size of the numbers that something is made of.
#define LE_WIDTH( X ) _Generic( (X), \
	char: 1, signed char: 1, unsigned char: 1, _Bool: 1, \
	short: 2, unsigned short: 2, \
	int: 4, unsigned int: 4, long: 4, unsigned long: 4, float: 4, \
	VECTOR: 4, VERT: 4, MATRIX: 4, QUAT: 4 )

// X has to be something in memory, such as *pnt++ or pnt->x.
#define LE( X ) ({ __typeof__( X ) * le_p = &(X); __typeof__( X ) le_v; \
	le_copy( &le_v, le_p, sizeof( le_v ), LE_WIDTH( X ) ); le_v; })
#define LE16_COPY( TO, FROM, SIZE ) le_copy( (TO), (FROM), (SIZE), 2 )
#define LE32_COPY( TO, FROM, SIZE ) le_copy( (TO), (FROM), (SIZE), 4 )
#define LE16_ARRAY( P, N ) le_copy( (P), (P), (N) * 2, 2 )
#define LE32_ARRAY( P, N ) le_copy( (P), (P), (N) * 4, 4 )

static inline size_t fread_fix( void * p, size_t size, size_t n, FILE * f, int width )
{
	size_t got = fread( p, size, n, f );
	le_copy( p, p, size * got, width );
	return got;
}
#define fread_le( P, SIZE, N, F ) fread_fix( (P), (SIZE), (N), (F), LE_WIDTH( *(P) ) )

#else

#define LE( X ) (X)
#define LE16_COPY( TO, FROM, SIZE ) memcpy( (TO), (FROM), (SIZE) )
#define LE32_COPY( TO, FROM, SIZE ) memcpy( (TO), (FROM), (SIZE) )
#define LE16_ARRAY( P, N ) ((void) 0)
#define LE32_ARRAY( P, N ) ((void) 0)
#define fread_le fread

#endif
#endif
