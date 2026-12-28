// Wii Remote with Nunchuk, Classic Controller and GameCube pad.
//
// Menus get the keys that a keyboard would send. The ship gets an INPUT_INTENT.

#include "main.h"
#include "input.h"
#include "input_intent.h"
#include "title.h"
#include "util.h"
#include "networking.h"
#include "new3d.h"
#include "oct2.h"
#include "text.h"
#include "wii.h"
#include "config.h"
#include "controls_screen.h"
extern USERCONFIG Config;

#include <gccore.h>
#include <malloc.h>
#include <math.h>
#include <stdio.h>
#include <wiiuse/wpad.h>

JOYSTICKINFO JoystickInfo[MAX_JOYSTICKS];
int Num_Joysticks = 0;

extern bool quitting;
extern void CleanUpAndPostQuit( void );

enum { NAV_UP, NAV_DOWN, NAV_LEFT, NAV_RIGHT, NAV_COUNT };

typedef struct
{
	INPUT_INTENT ship;
	bool nav[NAV_COUNT];
	bool accept, back, menu;
	bool next_primary, prev_primary, next_secondary, prev_secondary;
} pads_t;

static pads_t now, before;
static bool menu_buttons;	// held since a menu was open: they must not fire

// Tests can press buttons through sd:/forsaken/input_test.txt: one letter each half second.
// u d l r a b m: menus; F forward, L R U D turn, 1 2 fire, . nothing.
// @ visits every level in turn for the rest of the run, flying and firing.
static char script[1024];
static size_t script_at;
static int script_wait;
static const int tour_frames = 420;
static int tour_from;	// @5 starts at level 5

static u8 key_states[SDLK_LAST];
Uint8 *SDL_GetKeyState( int *count )
{
	if( count )
		*count = SDLK_LAST;
	return key_states;
}
SDLMod SDL_GetModState( void ) { return KMOD_NONE; }
int SDL_EnableUNICODE( int on ) { return 0; }

const char *SDL_GetKeyName( int key )
{
	static char name[8];
	switch( key )
	{
	case SDLK_RETURN: return "return";
	case SDLK_ESCAPE: return "escape";
	case SDLK_SPACE: return "space";
	case SDLK_UP: return "up";
	case SDLK_DOWN: return "down";
	case SDLK_LEFT: return "left";
	case SDLK_RIGHT: return "right";
	}
	if( key > 32 && key < 127 )
		sprintf( name, "%c", key );
	else
		sprintf( name, "key%d", key );
	return name;
}

static float axis( float v )
{
	const float dead = 0.15f, a = fabsf( v );
	float out;
	if( a <= dead )
		return 0.0f;
	out = (a - dead) / (1.0f - dead);
	if( out > 1.0f )
		out = 1.0f;
	// Fine near the middle, full at the edge.
	out = out * (0.4f + 0.6f * out);
	return v < 0.0f ? -out : out;
}

static float stick( const joystick_t *j, bool vertical )
{
	const float a = j->ang * (float) M_PI / 180.0f;
	const float v = j->mag * (vertical ? cosf( a ) : sinf( a ));
	return v == v ? axis( v ) : 0.0f;
}

static void add( float *to, float v )
{
	*to += v;
	if( *to > 1.0f ) *to = 1.0f;
	if( *to < -1.0f ) *to = -1.0f;
}

// Ours, in patches/libogc-nunchuk.patch: libogc itself gives up on a Nunchuk that does not answer the first time.
extern s32 WPAD_RetryExpansion( s32 chan ) __attribute__(( weak ));

// Says in the game what is plugged into the Remote, once and whenever it changes.
static void tell_extension( int type )
{
	extern BYTE MyGameStatus;
	extern int SystemMessageColour;
	static int told = -1, frames;
	if( MyGameStatus != STATUS_SinglePlayer )
	{
		frames = 0;
		return;
	}
	if( type == told || ++frames < 90 )
		return;
	told = type;
	frames = 0;
	AddColourMessageToQue( SystemMessageColour, type == WPAD_EXP_NUNCHUK ? "NUNCHUK FOUND" : type == WPAD_EXP_CLASSIC ? "CLASSIC CONTROLLER FOUND" : "NO NUNCHUK FOUND. HOLD THE REMOTE SIDEWAYS" );
}

static void read_remote( void )
{
	struct expansion_t ext;
	static int seen = -1, wait, tries;
	u32 type, held;
	if( WPAD_Probe( 0, &type ) != WPAD_ERR_NONE )
		return;
	held = WPAD_ButtonsHeld( 0 );
	WPAD_Expansion( 0, &ext );
	if( ext.type != WPAD_EXP_NONE )
		wait = tries = 0;
	else if( WPAD_RetryExpansion && ++wait >= (tries < 20 ? 30 : 300) )
	{
		wait = 0;
		if( WPAD_RetryExpansion( 0 ) )
			DebugPrintf( "Remote: something is plugged in but does not answer, try %d\n", ++tries );
	}
	tell_extension( ext.type );
	if( ext.type != seen )
	{
		seen = ext.type;
		DebugPrintf( "Remote: extension %d (1 Nunchuk, 2 Classic), stick %d %d, centre %d %d, limits %d-%d %d-%d\n", ext.type, ext.nunchuk.js.pos.x, ext.nunchuk.js.pos.y,
			ext.nunchuk.js.center.x, ext.nunchuk.js.center.y, ext.nunchuk.js.min.x, ext.nunchuk.js.max.x, ext.nunchuk.js.min.y, ext.nunchuk.js.max.y );
	}
	if( ext.type == WPAD_EXP_CLASSIC )
	{
		add( &now.ship.right, stick( &ext.classic.ljs, false ) );
		add( &now.ship.up, stick( &ext.classic.ljs, true ) );
		add( &now.ship.yaw, stick( &ext.classic.rjs, false ) );
		add( &now.ship.pitch, stick( &ext.classic.rjs, true ) );
		if( held & WPAD_CLASSIC_BUTTON_FULL_R ) add( &now.ship.forward, 1.0f );
		if( held & WPAD_CLASSIC_BUTTON_FULL_L ) add( &now.ship.forward, -1.0f );
		if( held & WPAD_CLASSIC_BUTTON_ZL ) add( &now.ship.roll, 1.0f );
		if( held & WPAD_CLASSIC_BUTTON_ZR ) add( &now.ship.roll, -1.0f );
		now.ship.fire_primary |= (held & WPAD_CLASSIC_BUTTON_A) != 0;
		now.ship.fire_secondary |= (held & WPAD_CLASSIC_BUTTON_B) != 0;
		now.ship.fire_mine |= (held & WPAD_CLASSIC_BUTTON_Y) != 0;
		now.ship.turbo |= (held & WPAD_CLASSIC_BUTTON_X) != 0;
		now.next_primary |= (held & WPAD_CLASSIC_BUTTON_RIGHT) != 0;
		now.prev_primary |= (held & WPAD_CLASSIC_BUTTON_LEFT) != 0;
		now.next_secondary |= (held & WPAD_CLASSIC_BUTTON_DOWN) != 0;
		now.prev_secondary |= (held & WPAD_CLASSIC_BUTTON_UP) != 0;
		now.nav[NAV_UP] |= (held & WPAD_CLASSIC_BUTTON_UP) || stick( &ext.classic.ljs, true ) > 0.4f;
		now.nav[NAV_DOWN] |= (held & WPAD_CLASSIC_BUTTON_DOWN) || stick( &ext.classic.ljs, true ) < -0.4f;
		now.nav[NAV_LEFT] |= (held & WPAD_CLASSIC_BUTTON_LEFT) || stick( &ext.classic.ljs, false ) < -0.4f;
		now.nav[NAV_RIGHT] |= (held & WPAD_CLASSIC_BUTTON_RIGHT) || stick( &ext.classic.ljs, false ) > 0.4f;
		now.accept |= (held & WPAD_CLASSIC_BUTTON_A) != 0;
		now.back |= (held & WPAD_CLASSIC_BUTTON_B) != 0;
		now.menu |= (held & (WPAD_CLASSIC_BUTTON_PLUS | WPAD_CLASSIC_BUTTON_HOME)) != 0;
		return;
	}
	if( ext.type == WPAD_EXP_NUNCHUK )
	{
		// The stick is worked out here: some Nunchuks hold wrong limits, and libogc then gives no position.
		const joystick_t *j = &ext.nunchuk.js;
		const int cx = j->center.x > 96 && j->center.x < 160 ? j->center.x : 128;
		const int cy = j->center.y > 96 && j->center.y < 160 ? j->center.y : 128;
		const bool set = j->pos.x || j->pos.y;	// 0, 0 is before the first report
		const float x = set ? axis( (j->pos.x - cx) / 90.0f ) : 0.0f, y = set ? axis( (j->pos.y - cy) / 90.0f ) : 0.0f;
		const bool z = (held & WPAD_NUNCHUK_BUTTON_Z) != 0, c = (held & WPAD_NUNCHUK_BUTTON_C) != 0;
		add( &now.ship.yaw, x );
		add( &now.ship.pitch, y );
		if( z ) add( &now.ship.forward, 1.0f );
		else if( c ) add( &now.ship.forward, -1.0f );
		now.ship.turbo |= z && c;
		if( held & WPAD_BUTTON_RIGHT ) add( &now.ship.right, 1.0f );
		if( held & WPAD_BUTTON_LEFT ) add( &now.ship.right, -1.0f );
		if( held & WPAD_BUTTON_UP ) add( &now.ship.up, 1.0f );
		if( held & WPAD_BUTTON_DOWN ) add( &now.ship.up, -1.0f );
		if( (held & WPAD_BUTTON_1) && (held & WPAD_BUTTON_2) ) now.ship.fire_mine = 1;
		else if( held & WPAD_BUTTON_1 ) add( &now.ship.roll, 1.0f );
		else if( held & WPAD_BUTTON_2 ) add( &now.ship.roll, -1.0f );
		now.ship.fire_primary |= (held & WPAD_BUTTON_A) != 0;
		now.ship.fire_secondary |= (held & WPAD_BUTTON_B) != 0;
		now.nav[NAV_UP] |= (held & WPAD_BUTTON_UP) || y > 0.4f;
		now.nav[NAV_DOWN] |= (held & WPAD_BUTTON_DOWN) || y < -0.4f;
		now.nav[NAV_LEFT] |= (held & WPAD_BUTTON_LEFT) || x < -0.4f;
		now.nav[NAV_RIGHT] |= (held & WPAD_BUTTON_RIGHT) || x > 0.4f;
	}
	else
	{
		// The Remote alone, held sideways with the D-pad under the left thumb.
		const bool up = (held & WPAD_BUTTON_RIGHT) != 0, down = (held & WPAD_BUTTON_LEFT) != 0;
		const bool left = (held & WPAD_BUTTON_UP) != 0, right = (held & WPAD_BUTTON_DOWN) != 0;
		const bool shift = (held & WPAD_BUTTON_A) != 0;
		// Ease in, so that a tap makes a small turn.
		static float ease;
		ease = up || down || left || right ? fminf( 1.0f, ease + 0.08f ) : 0.25f;
		add( shift ? &now.ship.right : &now.ship.yaw, (right - left) * (shift ? 1.0f : ease) );
		add( shift ? &now.ship.up : &now.ship.pitch, (up - down) * (shift ? 1.0f : ease) );
		if( held & WPAD_BUTTON_2 ) add( &now.ship.forward, shift ? -1.0f : 1.0f );
		if( held & WPAD_BUTTON_1 )
		{
			if( shift ) now.ship.fire_mine = 1;
			else now.ship.fire_primary = 1;
		}
		now.ship.fire_secondary |= (held & WPAD_BUTTON_B) != 0;
		now.nav[NAV_UP] |= up;
		now.nav[NAV_DOWN] |= down;
		now.nav[NAV_LEFT] |= left;
		now.nav[NAV_RIGHT] |= right;
	}
	now.next_primary |= (held & WPAD_BUTTON_MINUS) != 0;
	now.next_secondary |= (held & WPAD_BUTTON_PLUS) != 0;
	now.accept |= (held & (WPAD_BUTTON_A | WPAD_BUTTON_2)) != 0;
	now.back |= (held & (WPAD_BUTTON_B | WPAD_BUTTON_1)) != 0;
	now.menu |= (held & WPAD_BUTTON_HOME) != 0;
}

static void read_cube( void )
{
	const u32 held = PAD_ButtonsHeld( 0 );
	const float x = axis( PAD_StickX( 0 ) / 80.0f ), y = axis( PAD_StickY( 0 ) / 80.0f );
	add( &now.ship.right, x );
	add( &now.ship.up, y );
	add( &now.ship.yaw, axis( PAD_SubStickX( 0 ) / 70.0f ) );
	add( &now.ship.pitch, axis( PAD_SubStickY( 0 ) / 70.0f ) );
	add( &now.ship.forward, axis( PAD_TriggerR( 0 ) / 200.0f ) - axis( PAD_TriggerL( 0 ) / 200.0f ) );
	if( (held & PAD_BUTTON_X) && (held & PAD_BUTTON_Y) ) now.ship.fire_mine = 1;
	else if( held & PAD_BUTTON_X ) add( &now.ship.roll, -1.0f );
	else if( held & PAD_BUTTON_Y ) add( &now.ship.roll, 1.0f );
	now.ship.fire_primary |= (held & PAD_BUTTON_A) != 0;
	now.ship.fire_secondary |= (held & PAD_BUTTON_B) != 0;
	now.ship.turbo |= (held & PAD_TRIGGER_Z) != 0;
	now.next_primary |= (held & PAD_BUTTON_RIGHT) != 0;
	now.prev_primary |= (held & PAD_BUTTON_LEFT) != 0;
	now.next_secondary |= (held & PAD_BUTTON_DOWN) != 0;
	now.prev_secondary |= (held & PAD_BUTTON_UP) != 0;
	now.nav[NAV_UP] |= (held & PAD_BUTTON_UP) || y > 0.4f;
	now.nav[NAV_DOWN] |= (held & PAD_BUTTON_DOWN) || y < -0.4f;
	now.nav[NAV_LEFT] |= (held & PAD_BUTTON_LEFT) || x < -0.4f;
	now.nav[NAV_RIGHT] |= (held & PAD_BUTTON_RIGHT) || x > 0.4f;
	now.accept |= (held & PAD_BUTTON_A) != 0;
	now.back |= (held & PAD_BUTTON_B) != 0;
	now.menu |= (held & PAD_BUTTON_START) != 0;
}

static void tour( void );

static void read_script( void )
{
	char c;
	if( !script[script_at] )
		return;
	if( ++script_wait >= 30 )
	{
		script_wait = 0;
		script_at++;
	}
	c = script[script_at];
	if( c == '@' )
	{
		tour_from = atoi( script + script_at + 1 );
		script_wait = 0;
		tour();
		return;
	}
	// Taps for the menu, holds for the ship.
	if( script_wait < 5 )
	{
		now.nav[NAV_UP] |= c == 'u';
		now.nav[NAV_DOWN] |= c == 'd';
		now.nav[NAV_LEFT] |= c == 'l';
		now.nav[NAV_RIGHT] |= c == 'r';
		now.accept |= c == 'a';
		now.back |= c == 'b';
		now.menu |= c == 'm';
	}
	if( c == 'F' ) add( &now.ship.forward, 1.0f );
	if( c == 'L' ) add( &now.ship.yaw, -0.6f );
	if( c == 'R' ) add( &now.ship.yaw, 0.6f );
	if( c == 'U' ) add( &now.ship.pitch, 0.6f );
	if( c == 'D' ) add( &now.ship.pitch, -0.6f );
	if( c == '1' ) now.ship.fire_primary = 1;
	if( c == '2' ) now.ship.fire_secondary = 1;
	if( c == 'K' && script_wait == 0 )
	{
		Ships[WhoIAm].Object.Mode = DEATH_MODE;
		Ships[WhoIAm].Timer = 0.0F;
	}
}

static void tour( void )
{
	extern BYTE MyGameStatus;
	extern int16_t LevelNum, NumLevels;
	static int t, frames, seen = -1;
	frames++;
	if( MyGameStatus != STATUS_SinglePlayer )
	{
		t = 0;
		now.accept |= frames % 60 < 5;
		return;
	}
	if( CurrentMenu )
		now.back |= frames % 60 < 5;
	if( seen != LevelNum )
	{
		seen = LevelNum;
		DebugPrintf( "[TOUR] level %d %s, free: MEM1 %u KB, MEM2 %u KB, heap used %u KB\n", LevelNum, ShortLevelNames[LevelNum],
			SYS_GetArena1Size() / 1024, SYS_GetArena2Size() / 1024, (unsigned) mallinfo().uordblks / 1024 );
#ifdef LEAKS
		wii_leaks();
#endif
	}
	if( LevelNum < tour_from )
	{
		NewLevelNum = tour_from;
		return;
	}
	t++;
	now.ship.forward = 1.0f;
	now.ship.yaw = sinf( t * 0.013f );
	now.ship.pitch = 0.5f * sinf( t * 0.021f );
	now.ship.fire_primary = t % 120 < 60;
	now.ship.fire_secondary = t % 200 < 5;
	if( t == tour_frames && NewLevelNum == LevelNum && NewLevelNum + 1 < NumLevels )
		NewLevelNum++;
}

static void send( int code )
{
	if( input_buffer_count < MAX_INPUT_BUFFER )
		input_buffer[input_buffer_count++] = code;
}

void input_buffer_reset( void ) { input_buffer_count = 0; }

int input_buffer_find( int code )
{
	int i;
	for( i = 0; i < input_buffer_count; i++ )
		if( input_buffer[i] == code )
			return 1;
	return 0;
}

bool handle_events( void )
{
	static const int keys[NAV_COUNT] = { SDLK_UP, SDLK_DOWN, SDLK_LEFT, SDLK_RIGHT };
	static int held[NAV_COUNT];
	int i;

	mouse_state.wheel = 0;
	input_buffer_reset();
#ifdef LEAKS
	wii_guards( "frame" );
#endif
	WPAD_ScanPads();
	PAD_ScanPads();
	before = now;
	memset( &now, 0, sizeof(now) );
	read_remote();
	read_cube();
	read_script();

#ifdef CONTROLS_PICTURE
	if( ControlsScreenOpen() )
	{
		if( (now.accept && !before.accept) || (now.back && !before.back) || (now.menu && !before.menu) )
			ControlsScreenClose();
		return true;
	}
	if( Config.invert_pitch )
		now.ship.pitch = -now.ship.pitch;
#endif
	if( CurrentMenu )
		menu_buttons = true;
	else if( !now.ship.fire_primary && !now.ship.fire_secondary )
		menu_buttons = false;

	// "Press any button to continue" after dying waits for a key to be let go. F15 does nothing else in the game.
	key_states[SDLK_F15] = !menu_buttons && (now.accept || now.back || now.ship.fire_primary || now.ship.fire_secondary);

	for( i = 0; i < NAV_COUNT; i++ )
	{
		held[i] = now.nav[i] ? held[i] + 1 : 0;
		if( CurrentMenu && (held[i] == 1 || (held[i] > 24 && held[i] % 6 == 0)) )
			send( keys[i] );
	}
	if( CurrentMenu && now.accept && !before.accept )
		send( SDLK_RETURN );
	if( (now.menu && !before.menu) || (CurrentMenu && now.back && !before.back) )
		send( SDLK_ESCAPE );

	if( quitting )
	{
		quitting = false;
		CleanUpAndPostQuit();
	}
	return true;
}

void console_pad_ship( SHIPCONTROL *ctrl )
{
	extern float framelag;
	INPUT_INTENT in = now.ship;
	in.select_next_primary = now.next_primary && !before.next_primary;
	in.select_prev_primary = now.prev_primary && !before.prev_primary;
	in.select_next_secondary = now.next_secondary && !before.next_secondary;
	in.select_prev_secondary = now.prev_secondary && !before.prev_secondary;
	in.fire_mine = now.ship.fire_mine && !before.ship.fire_mine;
	if( menu_buttons )
		in.fire_primary = in.fire_secondary = in.fire_mine = 0;
	apply_intent( ctrl, &in, framelag );
}

void input_grab( bool grab ) { input_grabbed = grab; }

mouse_state_t *read_mouse( void )
{
	static mouse_state_t still;
	return &still;
}

bool joysticks_init( void )
{
	FILE *f;
	WPAD_Init();
	WPAD_SetDataFormat( 0, WPAD_FMT_BTNS );
	PAD_Init();
	ZERO_STACK_MEM( JoystickInfo );
	f = fopen( "input_test.txt", "r" );
	if( f )
	{
		if( !fgets( script, sizeof(script), f ) )
			script[0] = 0;
		script[strcspn( script, "\r\n" )] = 0;
		fclose( f );
		DebugPrintf( "input test: %s\n", script );
	}
	return true;
}
bool joysticks_cleanup( void ) { return true; }
