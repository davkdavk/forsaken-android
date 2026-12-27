// The Xbox 360 controller.
//
// Menus get the keys that a keyboard would send. The ship gets an INPUT_INTENT.
// The picture that the Controls screen shows (controls/draw_pad.py) says the same as play() here.

#include "main.h"
#include "config.h"
#include "controls_screen.h"
#include "input.h"
#include "input_intent.h"
#include "networking.h"
#include "oct2.h"
#include "title.h"
#include "util.h"
#include "x360.h"

#include <malloc.h>
#include <math.h>
#include <stdio.h>
#include <xsdk/kernel.h>

JOYSTICKINFO JoystickInfo[MAX_JOYSTICKS];
int Num_Joysticks = 0;

extern bool quitting;
extern USERCONFIG Config;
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

// Tests can press buttons through input_test.txt beside default.xex: one letter each half second.
// u d l r a b m: menus; F forward, L R U D turn, 1 2 fire, K die, G die with no lives left, W flat or 3D walls, . nothing.
// @ visits every level in turn for the rest of the run, flying and firing; @5 starts at level 5.
static char script[1024];
static size_t script_at;
static int script_wait, tour_from;
static const int tour_frames = 420;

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

static void add( float *to, float v )
{
	*to += v;
	if( *to > 1.0f ) *to = 1.0f;
	if( *to < -1.0f ) *to = -1.0f;
}

// A stick, with a round dead zone: fine near the middle, full at the edge.
static void stick( int x, int y, float *out_x, float *out_y )
{
	const float dead = 0.24f, fx = x / 32767.0f, fy = y / 32767.0f, length = sqrtf( fx * fx + fy * fy );
	float reach;
	*out_x = *out_y = 0.0f;
	if( length <= dead )
		return;
	reach = (length - dead) / (0.96f - dead);
	if( reach > 1.0f )
		reach = 1.0f;
	reach *= 0.4f + 0.6f * reach;
	*out_x = fx / length * reach;
	*out_y = fy / length * reach;
}

static void play( const INPUT_GAMEPAD *pad )
{
	const uint32_t held = pad->buttons;
	float x, y;

	stick( pad->thumb_rx, pad->thumb_ry, &x, &y );
	add( &now.ship.yaw, x );
	add( &now.ship.pitch, Config.invert_pitch ? -y : y );
	stick( pad->thumb_lx, pad->thumb_ly, &x, &y );
	add( &now.ship.right, x );
	add( &now.ship.forward, y );
	if( held & INPUT_GAMEPAD_X ) add( &now.ship.forward, 1.0f );
	if( held & INPUT_GAMEPAD_A ) add( &now.ship.forward, -1.0f );
	if( held & INPUT_GAMEPAD_RIGHT_SHOULDER )
	{
		// Nitro pushes forward by itself.
		now.ship.turbo = 1;
		add( &now.ship.forward, 1.0f );
	}
	if( held & INPUT_GAMEPAD_Y ) add( &now.ship.roll, 1.0f );
	if( held & INPUT_GAMEPAD_B ) add( &now.ship.roll, -1.0f );
	now.ship.fire_primary |= pad->right_trigger > 60;
	now.ship.fire_secondary |= pad->left_trigger > 60;
	now.ship.fire_mine |= (held & INPUT_GAMEPAD_LEFT_SHOULDER) != 0;
	now.next_primary |= (held & INPUT_GAMEPAD_DPAD_RIGHT) != 0;
	now.prev_primary |= (held & INPUT_GAMEPAD_DPAD_LEFT) != 0;
	now.next_secondary |= (held & INPUT_GAMEPAD_DPAD_DOWN) != 0;
	now.prev_secondary |= (held & INPUT_GAMEPAD_DPAD_UP) != 0;

	now.nav[NAV_UP] |= (held & INPUT_GAMEPAD_DPAD_UP) || y > 0.4f;
	now.nav[NAV_DOWN] |= (held & INPUT_GAMEPAD_DPAD_DOWN) || y < -0.4f;
	now.nav[NAV_LEFT] |= (held & INPUT_GAMEPAD_DPAD_LEFT) || x < -0.4f;
	now.nav[NAV_RIGHT] |= (held & INPUT_GAMEPAD_DPAD_RIGHT) || x > 0.4f;
	now.accept |= (held & INPUT_GAMEPAD_A) != 0;
	now.back |= (held & INPUT_GAMEPAD_B) != 0;
	now.menu |= (held & INPUT_GAMEPAD_START) != 0;
}

static void read_pads( void )
{
	int i;
	for( i = 0; i < 4; i++ )
	{
		INPUT_STATE pad;
		memset( &pad, 0, sizeof(pad) );
		if( XamInputGetState( i, 0, &pad ) == ERROR_SUCCESS )
			play( &pad.gamepad );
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
		DebugPrintf( "[TOUR] level %d %s, heap used %u KB\n", LevelNum, ShortLevelNames[LevelNum], (unsigned) mallinfo().uordblks / 1024 );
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
	if( c == 'W' && script_wait == 0 )
	{
		extern int Relief;
		Relief = !Relief;
	}
	if( (c == 'K' || c == 'G') && script_wait == 0 )
	{
		extern int16_t Lives;
		Ships[WhoIAm].Object.Mode = DEATH_MODE;
		Ships[WhoIAm].Timer = 0.0F;
		if( c == 'G' )
			Lives = 0;
	}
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
	before = now;
	memset( &now, 0, sizeof(now) );
	read_pads();
	read_script();

	if( ControlsScreenOpen() )
	{
		if( (now.accept && !before.accept) || (now.back && !before.back) || (now.menu && !before.menu) )
			ControlsScreenClose();
		menu_buttons = true;
		return true;
	}
	if( CurrentMenu )
		menu_buttons = true;
	else if( !now.accept && !now.back && !now.ship.fire_primary && !now.ship.fire_secondary )
		menu_buttons = false;

	// "Press any button to continue" after dying waits for a key to be let go. F15 does nothing else in the game.
	key_states[SDLK_F15] = !menu_buttons && (now.accept || now.back || now.ship.fire_primary || now.ship.fire_secondary || now.ship.fire_mine);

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
	{
		// A and B close menus, and also move the ship.
		in.fire_primary = in.fire_secondary = in.fire_mine = 0;
		in.roll = in.forward = 0.0f;
	}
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
	FILE *f = fopen( "input_test.txt", "r" );
	ZERO_STACK_MEM( JoystickInfo );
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
