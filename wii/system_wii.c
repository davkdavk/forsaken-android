// Start up, time, log and the parts of SDL and Linux that the game expects.

#include "main.h"
#include "file.h"
#include "main_sdl.h"
#include "net.h"
#include "util.h"
#include "wii.h"

#include <ctype.h>
#include <fat.h>
#include <gccore.h>
#include <wiiuse/wpad.h>
#include <ogc/lwp_watchdog.h>
#include <stdarg.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>
#include <lauxlib.h>
#include "luasocket.h"
#include "mime.h"

static u64 start_time;

// The log is kept in memory and written now and then: a write takes as long as several frames.
static char held[16 * 1024];
static size_t held_size;
static bool card;
static char log_file[64];

void wii_log_flush( void )
{
	FILE *f;
	if( !card || !held_size )
		return;
	f = fopen( log_file, "a" );
	if( f )
	{
		fwrite( held, 1, held_size, f );
		fclose( f );
	}
	held_size = 0;
}

void wii_log( const char *text )
{
	// Thousands of these come at each level start.
	static const char *const dull[] = { "file: check", "trinagles", "put ", "created ", "MxaLoad", "Mxload", "Added Tex", "texture groups", "REALFPS",
		"net_msg", "stopping looping", "Packet Size" };
	size_t n = strlen( text );
	const char *line = text + strspn( text, " .0123456789" );	// after the time
	int i;
	for( i = 0; i < (int) (sizeof(dull) / sizeof(dull[0])); i++ )
		if( !strncmp( line, dull[i], strlen( dull[i] ) ) )
			return;
	SYS_Report( "%s", text );
	if( n > sizeof(held) )
		n = sizeof(held);
	if( held_size + n > sizeof(held) )
		wii_log_flush();
	if( held_size + n > sizeof(held) )
		held_size = 0;
	memcpy( held + held_size, text, n );
	held_size += n;
}

// Nothing works without the game folder: say so and go back when a button is pressed.
static void stop_screen( void )
{
	GXRModeObj *mode;
	void *picture;
	VIDEO_Init();
	WPAD_Init();
	PAD_Init();
	mode = VIDEO_GetPreferredMode( NULL );
	picture = MEM_K0_TO_K1( SYS_AllocateFramebuffer( mode ) );
	console_init( picture, 20, 20, mode->fbWidth, mode->xfbHeight, mode->fbWidth * VI_DISPLAY_PIX_SZ );
	VIDEO_Configure( mode );
	VIDEO_SetNextFramebuffer( picture );
	VIDEO_SetBlack( false );
	VIDEO_Flush();
	printf( "\n\n\n    FORSAKEN\n\n    The game's files were not found.\n\n"
		"    Copy the folder \"forsaken\" from the zip to the top of the SD card\n"
		"    or USB drive, so that it has a folder \"data\" in it.\n\n    Press any button to go back.\n" );
	for( ;; )
	{
		WPAD_ScanPads();
		PAD_ScanPads();
		if( WPAD_ButtonsDown( 0 ) || PAD_ButtonsDown( 0 ) )
			exit( 0 );
		VIDEO_WaitVSync();
	}
}

int __android_log_print( int level, const char *tag, const char *format, ... )
{
	char text[1024];
	va_list args;
	va_start( args, format );
	vsnprintf( text, sizeof(text) - 1, format, args );
	va_end( args );
	if( text[0] && text[strlen( text ) - 1] != '\n' )
		strcat( text, "\n" );
	wii_log( text );
	return 0;
}

bool sdl_init( void )
{
	static const char *const places[] = { "sd:/forsaken", "usb:/forsaken", "sd:/apps/forsaken" };
	size_t i;

	start_time = gettime();
	SYS_STDIO_Report( true );
	wii_video_init();
	if( fatInitDefault() )
		for( i = 0; i < sizeof(places) / sizeof(places[0]); i++ )
			if( chdir( places[i] ) == 0 && is_folder( "data" ) )
			{
				card = true;
				snprintf( log_file, sizeof(log_file), "%s/debug.log", places[i] );
				remove( log_file );
				mkdir( "logs", 0777 );
				DebugPrintf( "game folder %s\n", places[i] );
				return true;
			}
	stop_screen();
	return false;
}

Uint32 SDL_GetTicks( void ) { return ticks_to_millisecs( gettime() - start_time ); }
void SDL_Delay( Uint32 ms ) { usleep( ms * 1000 ); }
void SDL_Quit( void ) { wii_log_flush(); }
const char *SDL_GetError( void ) { return ""; }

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
	return (*pattern == '?' || tolower( (u8) *pattern ) == tolower( (u8) *name )) && fits( pattern + 1, name + 1 );
}

static int by_name( const void *a, const void *b ) { return strcasecmp( *(char *const *) a, *(char *const *) b ); }

int glob( const char *pattern, int flags, int (*error)( const char *, int ), glob_t *g )
{
	char folder[256], path[512];
	const char *file = strrchr( pattern, '/' );
	size_t length = file ? file - pattern : 0;
	struct dirent *entry;
	DIR *dir;

	memset( g, 0, sizeof(*g) );
	if( length >= sizeof(folder) )
		return GLOB_NOMATCH;
	memcpy( folder, pattern, length );
	folder[length] = 0;
	file = file ? file + 1 : pattern;
	dir = opendir( length ? folder : "." );
	if( !dir )
		return GLOB_NOMATCH;
	while( (entry = readdir( dir )) )
	{
		char **more;
		if( entry->d_name[0] == '.' || !fits( file, entry->d_name ) )
			continue;
		more = realloc( g->gl_pathv, (g->gl_pathc + 2) * sizeof(char *) );
		if( !more )
			break;
		g->gl_pathv = more;
		snprintf( path, sizeof(path), "%s%s%s", folder, length ? "/" : "", entry->d_name );
		g->gl_pathv[g->gl_pathc++] = strdup( path );
		g->gl_pathv[g->gl_pathc] = NULL;
	}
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
