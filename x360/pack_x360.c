// The game's thousands of small files in one, forsaken.pak, made by tools/x360_pack.py.
//
// The link sends every fopen, stat and access here first (--wrap in the Makefile). What is not in the pack, such as
// settings, pilots and saved games, is looked for on the disk as before, so a folder of loose files works too.
//
// The pack is big endian: "FPAK", the number of files, the bytes of names, then for each file its name's place, its
// data's place and its size, in order of name; then the names, each ended by a zero, then the data.

#include "x360.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include <xsdk/log.h>

typedef struct { uint32_t name, at, size; } entry_t;
typedef struct { const entry_t *entry; uint32_t place; } reader_t;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static int pack = -1;
static uint32_t count;
static entry_t *entries;
static char *names;

FILE *__real_fopen( const char *path, const char *mode );
int __real_stat( const char *path, struct stat *st );
int __real_access( const char *path, int mode );

static bool read_all( void *to, uint32_t size )
{
	char *p = to;
	while( size )
	{
		const ssize_t n = read( pack, p, size );
		if( n <= 0 )
			return false;
		p += n;
		size -= n;
	}
	return true;
}

bool x360_pack_open( void )
{
	uint32_t head[3];
	pack = open( "forsaken.pak", O_RDONLY );
	if( pack < 0 )
		return false;
	if( read_all( head, sizeof(head) ) && head[0] == 0x4650414B && head[1] < 100000 && head[2] < 16 * 1024 * 1024 )
	{
		entries = malloc( head[1] * sizeof(entry_t) );
		names = malloc( head[2] );
		if( entries && names && read_all( entries, head[1] * sizeof(entry_t) ) && read_all( names, head[2] ) )
		{
			count = head[1];
			xsdk_log_write( "pack: %u files", (unsigned) count );
			return true;
		}
	}
	xsdk_log_write( "pack: forsaken.pak is damaged" );
	close( pack );
	pack = -1;
	return false;
}

// As names are in the pack: small letters, / between folders, nothing in front.
static bool tidy( const char *path, char *out, size_t size )
{
	size_t n = 0;
	if( !strncasecmp( path, "game:", 5 ) )
		path += 5;
	while( *path == '.' && (path[1] == '/' || path[1] == '\\') )
		path += 2;
	while( *path == '/' || *path == '\\' )
		path++;
	for( ; *path; path++ )
	{
		char c = *path == '\\' ? '/' : *path >= 'A' && *path <= 'Z' ? *path + 32 : *path;
		if( c == '/' && n && out[n - 1] == '/' )
			continue;
		if( n + 1 >= size )
			return false;
		out[n++] = c;
	}
	while( n && out[n - 1] == '/' )
		n--;
	out[n] = 0;
	return n > 0;
}

// The first name that is not before this one.
static uint32_t place_of( const char *name )
{
	uint32_t low = 0, high = count;
	while( low < high )
	{
		const uint32_t middle = (low + high) / 2;
		if( strcmp( names + entries[middle].name, name ) < 0 ) low = middle + 1;
		else high = middle;
	}
	return low;
}

static const entry_t *find( const char *path )
{
	char name[256];
	uint32_t i;
	if( !count || !path || !tidy( path, name, sizeof(name) ) )
		return NULL;
	i = place_of( name );
	return i < count && !strcmp( names + entries[i].name, name ) ? &entries[i] : NULL;
}

static bool is_packed_folder( const char *path )
{
	char name[256];
	size_t n;
	uint32_t i;
	if( !count || !path || !tidy( path, name, sizeof(name) - 1 ) )
		return false;
	n = strlen( name );
	name[n] = '/';
	name[n + 1] = 0;
	i = place_of( name );
	return i < count && !strncmp( names + entries[i].name, name, n + 1 );
}

// The files of a folder, for glob(): gives the next name after *at, or NULL.
const char *x360_pack_list( const char *folder, unsigned *at )
{
	char name[256];
	size_t n;
	if( !is_packed_folder( folder ) || !tidy( folder, name, sizeof(name) - 1 ) )
		return NULL;
	n = strlen( name );
	name[n++] = '/';
	name[n] = 0;
	if( !*at )
		*at = place_of( name ) + 1;
	while( *at - 1 < count )
	{
		const char *found = names + entries[*at - 1].name;
		if( strncmp( found, name, n ) )
			return NULL;
		++*at;
		if( !strchr( found + n, '/' ) )
			return found + n;
	}
	return NULL;
}

static int read_part( void *cookie, char *to, int size )
{
	reader_t *r = cookie;
	int n;
	if( (uint32_t) size > r->entry->size - r->place )
		size = r->entry->size - r->place;
	if( size <= 0 )
		return 0;
	pthread_mutex_lock( &lock );
	n = lseek( pack, r->entry->at + r->place, SEEK_SET ) < 0 ? -1 : read( pack, to, size );
	pthread_mutex_unlock( &lock );
	if( n > 0 )
		r->place += n;
	return n;
}

static fpos_t seek_part( void *cookie, fpos_t to, int from )
{
	reader_t *r = cookie;
	const long place = (long) to + (from == SEEK_CUR ? (long) r->place : from == SEEK_END ? (long) r->entry->size : 0);
	if( place < 0 || place > (long) r->entry->size )
	{
		errno = EINVAL;
		return -1;
	}
	r->place = place;
	return place;
}

static int close_part( void *cookie ) { free( cookie ); return 0; }

FILE *__wrap_fopen( const char *path, const char *mode )
{
	const entry_t *e = strpbrk( mode, "wa+" ) ? NULL : find( path );
	reader_t *r;
	FILE *f;
	if( !e )
		return __real_fopen( path, mode );
	r = malloc( sizeof(*r) );
	if( !r )
		return NULL;
	r->entry = e;
	r->place = 0;
	f = funopen( r, read_part, NULL, seek_part, close_part );
	if( !f )
	{
		free( r );
		return NULL;
	}
	setvbuf( f, NULL, _IOFBF, e->size < 64 * 1024 ? (e->size + 1023) & ~1023u : 64 * 1024 );
	return f;
}

int __wrap_stat( const char *path, struct stat *st )
{
	const entry_t *e = find( path );
	if( !e && !is_packed_folder( path ) )
		return __real_stat( path, st );
	memset( st, 0, sizeof(*st) );
	st->st_mode = e ? S_IFREG | 0444 : S_IFDIR | 0555;
	st->st_size = e ? e->size : 0;
	return 0;
}

int __wrap_access( const char *path, int mode )
{
	return find( path ) || is_packed_folder( path ) ? 0 : __real_access( path, mode );
}
