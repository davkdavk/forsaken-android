// Test build only (make LEAKS=1): which callers hold more memory at each level start than at the last.
#include <gccore.h>
#include <ogc/machine/processor.h>
#include <malloc.h>
#include <stdlib.h>
#include <string.h>

void *__real_malloc( size_t ); void *__real_calloc( size_t, size_t ); void *__real_realloc( void *, size_t );
void *__real_memalign( size_t, size_t ); void __real_free( void * );

#define SLOTS (1 << 17)
static struct { void *p; u32 size, who; } live[SLOTS];
static struct { u32 who; s32 now, last; } callers[2048];

static u32 home( void *p ) { return (((u32) p >> 4) * 2654435761u) >> 15; }
static void count( u32 who, s32 n )
{
	u32 i = (who >> 2) % 2048;
	while( callers[i].who && callers[i].who != who ) i = (i + 1) % 2048;
	callers[i].who = who; callers[i].now += n;
}
static void add( void *p, u32 size, u32 who )
{
	u32 level, i = home( p );
	if( !p ) return;
	_CPU_ISR_Disable( level );
	while( live[i].p && live[i].p != (void *) 1 ) i = (i + 1) % SLOTS;
	live[i].p = p; live[i].size = size; live[i].who = who;
	count( who, size );
	_CPU_ISR_Restore( level );
}
// Each block has 32 marked bytes after it: a changed one means a write past the end.
#define PAD 32
static void mark( void *p, u32 n ) { if( p ) memset( (u8 *) p + n, 0xa5, PAD ); }
static void check( u32 i, const char *when )
{
	const u8 *e = (u8 *) live[i].p + live[i].size;
	int k;
	for( k = 0; k < PAD; k++ )
		if( e[k] != 0xa5 )
		{
			SYS_Report( "[GUARD] %s: block %p of %u from %08x has byte %d after its end set to %02x\n", when, live[i].p, live[i].size, live[i].who, k, e[k] );
			memset( (void *) e, 0xa5, PAD );
			return;
		}
}
void wii_guards( const char *when )
{
	u32 level, i;
	_CPU_ISR_Disable( level );
	for( i = 0; i < SLOTS; i++ )
		if( (u32) live[i].p > 1 )
			check( i, when );
	_CPU_ISR_Restore( level );
}
static void drop( void *p, u32 who )
{
	u32 level, i = home( p );
	if( !p ) return;
	_CPU_ISR_Disable( level );
	while( live[i].p && live[i].p != p ) i = (i + 1) % SLOTS;
	if( live[i].p ) { check( i, "free" ); count( live[i].who, -(s32) live[i].size ); live[i].p = (void *) 1; }
	else SYS_Report( "[GUARD] free of unknown %p from %08x\n", p, who );
	_CPU_ISR_Restore( level );
}
#define WHO ((u32) __builtin_return_address( 0 ))
void *__wrap_malloc( size_t n ) { void *p = __real_malloc( n + PAD ); mark( p, n ); add( p, n, WHO ); return p; }
void *__wrap_calloc( size_t a, size_t b ) { void *p = __real_calloc( 1, a * b + PAD ); mark( p, a * b ); add( p, a * b, WHO ); return p; }
void *__wrap_memalign( size_t a, size_t n ) { void *p = __real_memalign( a, n + PAD ); mark( p, n ); add( p, n, WHO ); return p; }
void *__wrap_realloc( void *o, size_t n ) { void *p; drop( o, WHO ); p = __real_realloc( o, n + PAD ); mark( p, n ); add( p, n, WHO ); return p; }
void __wrap_free( void *p ) { drop( p, WHO ); __real_free( p ); }

void wii_leaks( void )
{
	int i; s32 all = 0;
	for( i = 0; i < 2048; i++ )
	{
		s32 d = callers[i].now - callers[i].last;
		all += callers[i].now;
		if( d > 20000 || d < -20000 )
			SYS_Report( "[LEAK] %08x %+d now %d\n", callers[i].who, (int) d, (int) callers[i].now );
		callers[i].last = callers[i].now;
	}
	SYS_Report( "[LEAK] all %d\n", (int) all );
}
