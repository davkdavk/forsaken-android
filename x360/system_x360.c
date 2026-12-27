// Start up, time, log and the parts of SDL that the game expects, for the Xbox 360.

#include "main.h"
#include "file.h"
#include "main_sdl.h"
#include "util.h"
#include "x360.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <xsdk/kernel.h>
#include <xsdk/log.h>
#include <xsdk/thread.h>
#include <xsdk/xam.h>

static struct timespec started;

void x360_log_flush( void ) {}	// xsdk's log, default.log beside default.xex, is written as it goes

void console_log( const char *text )
{
	// Thousands of these come at each level start.
	static const char *const dull[] = { "file: check", "trinagles", "put ", "created ", "MxaLoad", "Mxload", "Added Tex", "texture groups", "REALFPS",
		"net_msg", "stopping looping", "Packet Size" };
	const char *line = text + strspn( text, " .0123456789" );	// after the time
	size_t n = strlen( line );
	int i;
	for( i = 0; i < (int) (sizeof(dull) / sizeof(dull[0])); i++ )
		if( !strncmp( line, dull[i], strlen( dull[i] ) ) )
			return;
	while( n && line[n - 1] == '\n' )
		n--;
	xsdk_log_write( "%.*s", (int) n, line );
}

int __android_log_print( int level, const char *tag, const char *format, ... )
{
	char text[1024];
	va_list args;
	va_start( args, format );
	vsnprintf( text, sizeof(text), format, args );
	va_end( args );
	console_log( text );
	return 0;
}

// Nothing works without the game's files: say so, then go back to the dashboard.
static void stop( const char *why )
{
	static uint16_t title[16], text[256], ok[4];
	static const uint16_t *const buttons[1] = { ok };
	static XAM_OVERLAPPED call;
	uint32_t pressed;
	int i;
	for( i = 0; "Forsaken"[i]; i++ ) title[i] = "Forsaken"[i];
	for( i = 0; why[i] && i < 255; i++ ) text[i] = why[i];
	ok[0] = 'O'; ok[1] = 'K';
	xsdk_log_write( "stop: %s", why );
	if( xsdk_xam_message_box( 0, title, text, buttons, 1, &pressed, &call ) == ERROR_IO_PENDING )
		xsdk_xam_wait( &call, 60000, NULL );
	exit( 1 );
}

bool sdl_init( void )
{
	clock_gettime( CLOCK_MONOTONIC, &started );
	x360_pack_open();
	if( !is_folder( "data" ) )
		stop( "The game's files were not found. Copy the whole Forsaken folder, with forsaken.pak beside default.xex." );
	mkdir( "logs", 0777 );
	mkdir( "savegame", 0777 );
	mkdir( "pilots", 0777 );
	if( !x360_video_init() )
		stop( "The display could not be opened." );
	return true;
}

Uint32 SDL_GetTicks( void )
{
	struct timespec now;
	clock_gettime( CLOCK_MONOTONIC, &now );
	return (Uint32) ((now.tv_sec - started.tv_sec) * 1000 + (now.tv_nsec - started.tv_nsec) / 1000000);
}
void SDL_Delay( Uint32 ms ) { xsdk_thread_sleep( ms ); }
void SDL_Quit( void ) {}
const char *SDL_GetError( void ) { return ""; }

// Lua's os library names these; there are no other programs to run.
int system( const char *command ) { errno = ENOSYS; return command ? -1 : 0; }
clock_t clock( void ) { return (clock_t) ((uint64_t) SDL_GetTicks() * CLOCKS_PER_SEC / 1000); }
