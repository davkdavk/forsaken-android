// Stand-ins that the Wii and the Xbox 360 share: no network, and glob().

#include "main.h"
#include "net.h"
#include "util.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <lauxlib.h>
#include "luasocket.h"
#include "mime.h"
#ifdef X360
#include "x360.h"
#endif

// Used by the scripts for looking up servers on the internet.
static int nothing( lua_State *L, const char *text )
{
	if( luaL_loadstring( L, text ) || lua_pcall( L, 0, 1, 0 ) )
		return lua_error( L );
	return 1;
}
int luaopen_socket_core( lua_State *L )
{
	return nothing( L,
		"local function none() return nil, 'no network' end "
		"local t = { newtry = function() return function( ... ) return ... end end, protect = function( f ) return f end, "
		"  try = function( ... ) return ... end, sleep = none, select = none, gettime = os.time, _VERSION = 'none' } "
		"socket = setmetatable( t, { __index = function( _, k ) return rawget( _G, k ) or none end } ) return socket" );
}
int luaopen_mime_core( lua_State *L )
{
	return nothing( L,
		"local function same( ... ) return ... end "
		"mime = setmetatable( {}, { __index = function( _, k ) return rawget( _G, k ) or same end } ) return mime" );
}

/////////////////////////////////////////////////////////////////////////////
// No network yet: enough for one player, who is always the host.

network_state_t network_state = NETWORK_DISCONNECTED;
network_players_t network_players;
network_return_t network_setup( char *name, int port ) { network_state = NETWORK_DISCONNECTED; return NETWORK_OK; }
int network_join( char *address, int port ) { return 0; }
void network_host( void ) { network_state = NETWORK_CONNECTED; }
void network_pump( void ) {}
void network_cleanup( void ) { network_state = NETWORK_DISCONNECTED; }
void network_set_player_name( char *name ) {}
void network_send( network_player_t *to, void *data, int size, network_flags_t flags, int channel ) {}
void network_broadcast( void *data, int size, network_flags_t flags, int channel ) {}

bool bIgnoreWM_SIZE;	// of the window that a PC has
void send_tracker_finished( char *address, char *port ) {}
void send_tracker_update( char *address, char *port, void *info ) {}

/////////////////////////////////////////////////////////////////////////////
// glob() for "folder/name*.ext"

#include <dirent.h>
#include <glob.h>

static bool fits( const char *pattern, const char *name )
{
	if( *pattern == '*' )
		return fits( pattern + 1, name ) || (*name && fits( pattern, name + 1 ));
	if( !*pattern || !*name )
		return *pattern == *name;
	return (*pattern == '?' || tolower( (unsigned char) *pattern ) == tolower( (unsigned char) *name )) && fits( pattern + 1, name + 1 );
}

static int by_name( const void *a, const void *b ) { return strcasecmp( *(char *const *) a, *(char *const *) b ); }

int glob( const char *pattern, int flags, int (*error)( const char *, int ), glob_t *g )
{
	char folder[256], path[512];
	const char *file = strrchr( pattern, '/' );
	size_t length = file ? file - pattern : 0;
	const char *name = NULL;
	unsigned at = 0;
	struct dirent *entry;
	DIR *dir;

	memset( g, 0, sizeof(*g) );
	if( length >= sizeof(folder) )
		return GLOB_NOMATCH;
	memcpy( folder, pattern, length );
	folder[length] = 0;
	file = file ? file + 1 : pattern;
	dir = opendir( length ? folder : "." );
#ifdef X360
	if( !dir && !(name = x360_pack_list( folder, &at )) )
		return GLOB_NOMATCH;
	for( ;; name = NULL )
#else
	if( !dir )
		return GLOB_NOMATCH;
	for( ;; name = NULL )
#endif
	{
		char **more;
		if( !name && dir && (entry = readdir( dir )) )
			name = entry->d_name;
#ifdef X360
		if( !name )
			name = x360_pack_list( folder, &at );
#endif
		if( !name )
			break;
		if( name[0] == '.' || !fits( file, name ) )
			continue;
		more = realloc( g->gl_pathv, (g->gl_pathc + 2) * sizeof(char *) );
		if( !more )
			break;
		g->gl_pathv = more;
		snprintf( path, sizeof(path), "%s%s%s", folder, length ? "/" : "", name );
		g->gl_pathv[g->gl_pathc++] = strdup( path );
		g->gl_pathv[g->gl_pathc] = NULL;
	}
	if( dir )
		closedir( dir );
	if( !g->gl_pathc )
		return GLOB_NOMATCH;
	qsort( g->gl_pathv, g->gl_pathc, sizeof(char *), by_name );
	return 0;
}

void globfree( glob_t *g )
{
	int i;
	for( i = 0; i < (int) g->gl_pathc; i++ )
		free( g->gl_pathv[i] );
	free( g->gl_pathv );
	memset( g, 0, sizeof(*g) );
}
