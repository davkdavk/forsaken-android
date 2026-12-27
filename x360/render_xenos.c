// Everything render.h asks for, drawn with the Xbox 360's Xenos through xsdk.
//
// The game keeps its vertices and indices in ordinary memory and writes to them whenever it likes. What a
// frame draws is copied to GPU memory as it is drawn, so the GPU never reads anything the game is changing.

#include "main.h"
#include "render.h"
#include "new3d.h"
#include "util.h"
#include "file.h"
#include "title.h"
#include "controls_screen.h"
#include "x360.h"

#include "forsaken_shaders.h"
#include <xsdk/gpu.h>
#include <xsdk/log.h>
#include <xsdk/present.h>
#include <xsdk/shader.h>
#include <xsdk/splash.h>
#include <xsdk/texture.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

bool bSquareOnly = true;
extern render_info_t render_info;

// Lighting switches of the GL1 renderer's own per vertex lighting, which is not used.
int render_color_blend_red, render_color_blend_green, render_color_blend_blue;
int render_lighting_enabled, render_lighting_point_lights_only = 1;
int render_lighting_use_only_light_color, render_lighting_use_only_light_color_and_blend;
int render_light_ambience, render_light_ambience_alpha = 255;
int render_lighting_env_water, render_lighting_env_water_level;
float render_lighting_env_water_red, render_lighting_env_water_green, render_lighting_env_water_blue;
int render_lighting_env_whiteout;
void render_reset_lighting_variables( void ) {}

static uint64_t now_us( void )
{
	struct timespec t;
	clock_gettime( CLOCK_MONOTONIC, &t );
	return (uint64_t) t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

/////////////////////////////////////////////////////////////////////////////
// Memory that the GPU reads during a frame

#define FRAMES 3
#define FRAME_BYTES (16 * 1024 * 1024)

static struct
{
	volatile uint32_t *memory;
	uint32_t address, used, fence;
} frames[FRAMES], *frame = frames;
static uint32_t frame_number = 1;

extern SLIDER TextScaleSlider;
bool SetTextScale( SLIDER *slider );

// 1920x1080 with depth does not fit in the memory that the GPU draws in, nor does 1280x720 with 2 or 4 samples a pixel.
// Such a frame is recorded, and the GPU runs the recording once for each band of the picture: 2 at 1080 lines, 4 with
// 2 samples there, 7 with 4. One that fits is a single band, so that there is one way to draw.
#define COMMAND_WORDS (1023 * 1024)	// the most one takes
extern int Antialiasing;	// title.c
static XsdkCommandBuffer commands[FRAMES];
static uint32_t samples;
static uint32_t most_used, most_words;

static uint32_t frame_copy( const void *from, uint32_t bytes )
{
	const uint32_t at = (frame->used + 127) & ~127u, size = (bytes + 3) & ~3u;
	if( at + size > FRAME_BYTES )
		return 0;
	memcpy( (void *) (frame->memory + at / 4), from, size );
	frame->used = at + size;
	return xsdk_gpu_address( frame->memory ) + at;
}

/////////////////////////////////////////////////////////////////////////////
// States

typedef struct { bool on; uint32_t source, dest; } blend_t;

static struct
{
	bool depth_test, depth_write, colours;
	blend_t blend;
	uint32_t cull;
} state = { true, true, true, { false, XSDK_BLEND_ONE, XSDK_BLEND_ZERO }, XSDK_CULL_NONE };
static bool state_changed = true;

static void send_state( void )
{
	XsdkDepthStencil depth = { .depth_test = state.depth_test, .depth_write = state.depth_test && state.depth_write, .depth_compare = XSDK_COMPARE_LESS };
	XsdkBlend blend = {
		.color_source = state.blend.on ? state.blend.source : XSDK_BLEND_ONE, .color_dest = state.blend.on ? state.blend.dest : XSDK_BLEND_ZERO,
		.color_op = XSDK_BLEND_OP_ADD, .alpha_source = XSDK_BLEND_ONE, .alpha_dest = XSDK_BLEND_ZERO, .alpha_op = XSDK_BLEND_OP_ADD,
		.write_mask = state.colours ? XSDK_WRITE_ALL : 0 };
	XsdkRaster raster = { .cull = state.cull, .front_clockwise = true, .fill = XSDK_FILL_SOLID };
	XsdkDepthStencilState d;
	XsdkBlendState b;
	XsdkRasterState r;
	xsdk_gpu_depth_stencil_state( &d, &depth );
	xsdk_gpu_set_depth_stencil( &d );
	xsdk_gpu_blend_state( &b, &blend );
	xsdk_gpu_set_blend( &b );
	xsdk_gpu_raster_state( &r, &raster );
	xsdk_gpu_set_raster( &r );
	state_changed = false;
}

void reset_zbuff( void ) { state.depth_test = state.depth_write = true; state_changed = true; }
void disable_zbuff_write( void ) { state.depth_write = false; state_changed = true; }
void disable_zbuff( void ) { state.depth_test = false; state_changed = true; }
void cull_none( void ) { state.cull = XSDK_CULL_NONE; state_changed = true; }
void cull_cw( void ) { state.cull = XSDK_CULL_FRONT; state_changed = true; }
void reset_cull( void ) { state.cull = XSDK_CULL_BACK; state_changed = true; }
void reset_trans( void ) { state.blend = (blend_t) { false, XSDK_BLEND_ONE, XSDK_BLEND_ZERO }; state_changed = true; }
void reset_filtering( void ) {}
void set_normal_states( void ) { reset_zbuff(); reset_trans(); }

static void add_light( void )
{
	disable_zbuff_write();
	state.blend = (blend_t) { true, XSDK_BLEND_SRC_ALPHA, XSDK_BLEND_ONE };
}
void set_alpha_states( void ) { add_light(); }
void set_alpha_fx_states( void ) { add_light(); }
void set_whiteout_state( void ) { add_light(); }

void render_set_filter( bool red, bool green, bool blue ) { state.colours = red || green || blue; state_changed = true; }

/////////////////////////////////////////////////////////////////////////////
// The screen

static XsdkShader vertex_shaders[2];	// for LVERTEX, and for TLVERTEX, which has one more number
static struct { XsdkShader shader; const XsdkBuiltShader *built; } pixel_shaders[3];
enum { PLAIN, PICTURE, CUTOUT };
static uint32_t width = 1280, height = 720, screen_address;
static bool video_open, frame_open;
static void video_stop( void );
static render_viewport_t viewport;
static bool viewport_changed = true, matrix_changed = true;
static int shader_now = -1;

static bool load_shaders( void )
{
#define LAYOUT( TYPE ) { \
		{ .usage = XSDK_USAGE_POSITION, .format = XSDK_VERTEX_FLOAT3, .offset_bytes = offsetof( TYPE, x ) }, \
		{ .usage = XSDK_USAGE_COLOR, .format = XSDK_VERTEX_UBYTE4N, .offset_bytes = offsetof( TYPE, color ) }, \
		{ .usage = XSDK_USAGE_TEXCOORD, .format = XSDK_VERTEX_FLOAT2, .offset_bytes = offsetof( TYPE, tu ) } }
	static const XsdkVertexElement layouts[2][3] = { LAYOUT( LVERTEX ), LAYOUT( TLVERTEX ) };
	static const uint32_t strides[2] = { sizeof(LVERTEX), sizeof(TLVERTEX) };
	int i;
	pixel_shaders[PLAIN].built = &plain_frag;
	pixel_shaders[PICTURE].built = &picture_frag;
	pixel_shaders[CUTOUT].built = &cutout_frag;
	for( i = 0; i < 2; i++ )
		if( !NT_SUCCESS( xsdk_shader_load( &vertex_shaders[i], game_vert.container, game_vert.container_bytes ) ) ||
			!NT_SUCCESS( xsdk_shader_set_vertex_layout( &vertex_shaders[i], layouts[i], 3, &strides[i] ) ) )
			return false;
	for( i = 0; i < 3; i++ )
		if( !NT_SUCCESS( xsdk_shader_load( &pixel_shaders[i].shader, pixel_shaders[i].built->container, pixel_shaders[i].built->container_bytes ) ) )
			return false;
	return true;
}

static uint32_t texture_memory;
#define DEAD 512
static struct { XsdkTexture texture; uint32_t frame; } dead[DEAD];
static int dead_count;

static void bury( void )
{
	int i, kept = 0;
	for( i = 0; i < dead_count; i++ )
		if( frame_number - dead[i].frame > FRAMES )
			xsdk_texture_free( &dead[i].texture );
		else
			dead[kept++] = dead[i];
	dead_count = kept;
}

static void start_frame( void )
{
	NTSTATUS status;
	if( !video_open || frame_open )
		return;
	status = xsdk_present_begin( &screen_address, 5000 );
	if( !NT_SUCCESS( status ) )
	{
		xsdk_log_write( "video: no picture came free, 0x%08X", (unsigned) status );
		x360_log_flush();
		exit( 1 );
	}
	frame_number++;
	frame = &frames[frame_number % FRAMES];
	if( frame->fence )
		xsdk_gpu_wait( frame->fence, 5000 );
	frame->used = 0;
	xsdk_gpu_invalidate( xsdk_gpu_address( frame->memory ), FRAME_BYTES );
	bury();
	samples = 1 << Antialiasing;
	const XsdkTiling both = { .width = width, .height = height, .samples = samples, .targets = { { XSDK_TARGET_8_8_8_8, 0 } }, .count = 1, .depth = true };
	status = xsdk_gpu_begin_tiles( &both, &commands[frame_number % FRAMES] );
	if( !NT_SUCCESS( status ) )
	{
		xsdk_log_write( "video: the frame could not be started, 0x%08X", (unsigned) status );
		exit( 1 );
	}
	state_changed = viewport_changed = matrix_changed = true;
	shader_now = -1;
	frame_open = true;
}

bool x360_video_init( void )
{
	NTSTATUS status;
	int i;
	if( video_open )
		return true;
	status = xsdk_splash_show( 1500 );	// xsdk's logo, as its makers ask
	if( !NT_SUCCESS( status ) )
		xsdk_log_write( "video: no logo, 0x%08X", (unsigned) status );
	status = xsdk_gpu_open();
	if( NT_SUCCESS( status ) )
	{
		// The same program under a name with 1080 in it tries the larger picture.
		const char *name = xsdk_log_path();
		status = xsdk_present_open( name && strstr( name, "1080" ) ? XSDK_DISPLAY_1080P : XSDK_DISPLAY_720P, 3, 1, &width, &height );
	}
	if( !NT_SUCCESS( status ) )
	{
		xsdk_log_write( "video: could not open the display, 0x%08X", (unsigned) status );
		return false;
	}
	for( i = 0; i < FRAMES; i++ )
		if( !(frames[i].memory = xsdk_gpu_alloc( FRAME_BYTES )) )
		{
			xsdk_log_write( "video: no memory for frame %d", i );
			return false;
		}
	for( i = 0; i < FRAMES; i++ )
		if( !NT_SUCCESS( xsdk_gpu_command_buffer_create( &commands[i], COMMAND_WORDS ) ) )
		{
			xsdk_log_write( "video: no memory for commands" );
			return false;
		}
	if( !load_shaders() )
	{
		xsdk_log_write( "video: the shaders did not load" );
		return false;
	}
	xsdk_log_write( "video: %ux%u", (unsigned) width, (unsigned) height );
	video_open = true;
	atexit( video_stop );
	start_frame();
	return true;
}

static void end_frame( void )
{
	XsdkTexture screen;
	XsdkTileResolve copy = { .target = 0, .texture = &screen, .clear_rgba = { 0.0f, 0.0f, 0.0f, 1.0f } };
	NTSTATUS status;
	xsdk_texture_init( &screen, XSDK_FORMAT_B8G8R8A8, width, height, 1, true );	// as the display reads it
	xsdk_texture_attach( &screen, xsdk_present_pixels( screen_address ) );
	status = xsdk_gpu_end_tiles( &copy, 1 );
	if( !NT_SUCCESS( status ) )
		xsdk_log_write( "video: a frame was dropped, 0x%08X", (unsigned) status );
	if( commands[frame_number % FRAMES].count > most_words )
		most_words = commands[frame_number % FRAMES].count;
	frame->fence = xsdk_gpu_fence();
	xsdk_present_end();
	frame_open = false;
}

// The GPU must not be left with half a frame when the program ends: xsdk can't give it back to the dashboard then.
static void video_stop( void )
{
	if( !video_open )
		return;
	if( frame_open )
		end_frame();
	video_open = false;
}

void sdl_render_present( render_info_t *info )
{
	static uint64_t start;
	static uint32_t count, late, longest, last_missed;
	static uint64_t sum;
	XsdkPresentStats stats;
	const uint64_t before = now_us();

	if( !video_open )
		return;
	start_frame();
#ifdef CONTROLS_PICTURE
	ControlsScreenDraw();
#endif
	if( frame->used > most_used )
		most_used = frame->used;
	end_frame();

	if( start )
	{
		const uint32_t took = before - start;
		sum += took;
		if( took > longest ) longest = took;
	}
	if( ++count == 600 )
	{
		xsdk_present_stats( &stats );
		late = stats.missed - last_missed;
		last_missed = stats.missed;
		DebugPrintf( "[TIME] per frame, us of 16667: CPU %u, longest %u; %u of 600 late; %u KB drawn from, %u KB of commands, %u samples\n",
			(unsigned) (sum / 600), (unsigned) longest, (unsigned) late, (unsigned) (most_used / 1024), (unsigned) (most_words / 256), (unsigned) samples );
		count = longest = most_used = most_words = 0;
		sum = 0;
	}
	start_frame();
	start = now_us();
}

bool render_flip( render_info_t *info )
{
	sdl_render_present( info );
	return true;
}

static render_display_mode_t modes[1];

bool sdl_init_video( void )
{
	if( !x360_video_init() )
		return false;
	modes[0].w = width;
	modes[0].h = height;
	render_info.Mode = modes;
	render_info.NumModes = 1;
	render_info.CurrMode = 0;
	render_info.ThisMode = render_info.WindowsDisplay = render_info.default_mode = modes[0];
	render_info.window_size.cx = width;
	render_info.window_size.cy = height;
	SetTextScale( &TextScaleSlider );
	render_info.fullscreen = true;
	render_info.aspect_ratio = 16.0f / 9.0f;	// xsdk puts black bars on a 4:3 screen
	return render_init( &render_info );
}

bool render_init( render_info_t *info )
{
	render_viewport_t view = {0, 0, width, height, 0.0f, 1.0f, 0.0f, 0.0f};
	reset_cull();
	set_normal_states();
	FSSetViewPort( &view );
	info->ok_to_render = true;
	return true;
}

void render_cleanup( render_info_t *info )
{
	video_stop();
	info->ok_to_render = false;
}
bool render_mode_select( render_info_t *info ) { return sdl_init_video(); }
bool render_reset( render_info_t *info ) { return false; }
const char *render_error_description( int error ) { return NULL; }
void render_mode_wireframe( void ) {}
void render_mode_points( void ) {}
void render_mode_fill( void ) {}
void build_gamma_table( double gamma ) {}
bool FSBeginScene( void ) { start_frame(); return true; }
bool FSEndScene( void ) { return true; }

/////////////////////////////////////////////////////////////////////////////
// Matrices. Row vectors in the game: its rows go in as the shader's columns, which is the same sum.

static RENDERMATRIX world, view, projection;

bool FSSetWorld( RENDERMATRIX *m ) { world = *m; matrix_changed = true; return true; }
bool FSGetWorld( RENDERMATRIX *m ) { *m = world; return true; }
bool FSSetView( RENDERMATRIX *m ) { view = *m; matrix_changed = true; return true; }
bool FSSetProjection( RENDERMATRIX *m ) { projection = *m; matrix_changed = true; return true; }
bool FSGetViewPort( render_viewport_t *v ) { *v = viewport; return true; }
bool FSSetViewPort( render_viewport_t *v ) { viewport = *v; viewport_changed = true; return true; }

static void multiply( float out[4][4], float a[4][4], float b[4][4] )
{
	int r, c;
	for( r = 0; r < 4; r++ )
		for( c = 0; c < 4; c++ )
			out[r][c] = a[r][0] * b[0][c] + a[r][1] * b[1][c] + a[r][2] * b[2][c] + a[r][3] * b[3][c];
}

static void send_matrix( void )
{
	float half[4][4], all[4][4];
	multiply( half, world.m, view.m );
	multiply( all, half, projection.m );
	xsdk_gpu_set_vertex_constants( GAME_VERT_PUSH, &all[0][0], 4 );
	matrix_changed = false;
}

static void send_flat_matrix( void )
{
	// Pixels to -1 to 1, half a pixel up and left as pixels' centres are where Direct3D 9 has them.
	const float m[4][4] = { { 2.0f / width, 0, 0, 0 }, { 0, -2.0f / height, 0, 0 }, { 0, 0, 1, 0 }, { -1.0f - 1.0f / width, 1.0f + 1.0f / height, 0, 1 } };
	xsdk_gpu_set_vertex_constants( GAME_VERT_PUSH, &m[0][0], 4 );
	matrix_changed = true;
}

static void clip_to( uint32_t x, uint32_t y, uint32_t w, uint32_t h )
{
	if( x >= width || y >= height )
		x = y = 0;
	if( w > width - x ) w = width - x;
	if( h > height - y ) h = height - y;
	xsdk_gpu_set_scissor( x, y, w, h );
}

static void send_viewport( bool flat )
{
	if( flat )
		xsdk_gpu_set_viewport( 0, 0, width, height, 0.0f, 1.0f );
	else
		xsdk_gpu_set_viewport( viewport.X, viewport.Y, viewport.Width, viewport.Height, 0.0f, 1.0f );
	clip_to( viewport.X, viewport.Y, viewport.Width, viewport.Height );
	viewport_changed = flat;
}

static void use_shader( int which, bool flat )
{
	if( shader_now == which * 2 + flat )
		return;
	shader_now = which * 2 + flat;
	xsdk_gpu_set_shaders( &vertex_shaders[flat], &pixel_shaders[which].shader );
	xsdk_built_shader_set_literals( &game_vert );
	xsdk_built_shader_set_literals( pixel_shaders[which].built );
}

/////////////////////////////////////////////////////////////////////////////
// Clearing part of the picture is a rectangle at the far end.

static void clear( XYRECT *rect, bool colour )
{
	const float x1 = rect ? rect->x1 : 0, y1 = rect ? rect->y1 : 0, x2 = rect ? rect->x2 : (long) width, y2 = rect ? rect->y2 : (long) height;
	const float corners[4][2] = { { x1, y1 }, { x2, y1 }, { x1, y2 }, { x2, y2 } };
	const XsdkDepthStencil depth = { .depth_test = true, .depth_write = true, .depth_compare = XSDK_COMPARE_ALWAYS };
	const XsdkBlend blend = { .color_source = XSDK_BLEND_ONE, .alpha_source = XSDK_BLEND_ONE, .write_mask = colour ? XSDK_WRITE_ALL : 0 };
	const XsdkRaster raster = { .cull = XSDK_CULL_NONE, .front_clockwise = true };
	XsdkDepthStencilState d;
	XsdkBlendState b;
	XsdkRasterState r;
	TLVERTEX v[4];
	uint32_t address;
	int i;

	start_frame();
	memset( v, 0, sizeof(v) );
	for( i = 0; i < 4; i++ )
	{
		v[i].x = corners[i][0];
		v[i].y = corners[i][1];
		v[i].z = 1.0f;
		v[i].color = 0xFF000000;
	}
	address = frame_copy( v, sizeof(v) );
	if( !address )
		return;
	xsdk_gpu_depth_stencil_state( &d, &depth );
	xsdk_gpu_set_depth_stencil( &d );
	xsdk_gpu_blend_state( &b, &blend );
	xsdk_gpu_set_blend( &b );
	xsdk_gpu_raster_state( &r, &raster );
	xsdk_gpu_set_raster( &r );
	xsdk_gpu_set_viewport( 0, 0, width, height, 0.0f, 1.0f );
	xsdk_gpu_set_scissor( 0, 0, width, height );
	use_shader( PLAIN, true );
	send_flat_matrix();
	xsdk_gpu_set_vertices( 0, address, sizeof(v) );
	xsdk_gpu_draw( XSDK_PRIMITIVE_TRIANGLE_STRIP, 4 );
	state_changed = viewport_changed = true;
}

bool FSClear( XYRECT *rect ) { clear( rect, true ); return true; }
bool FSClearDepth( XYRECT *rect ) { clear( rect, false ); return true; }
bool FSClearBlack( void ) { clear( NULL, true ); return true; }

/////////////////////////////////////////////////////////////////////////////
// Textures, made by tools/x360_data.py: a 32 byte header, then every size from the largest down.

typedef struct
{
	char magic[4];		// "XTX1"
	uint16_t width, height;	// of the original, for the game's own sums
	uint16_t real_width, real_height;
	uint8_t format, levels, colourkey, spare;	// format: 0 whole colours, 1 DXT1, 2 DXT5
	uint32_t size;
	uint8_t pad[12];
} texture_header_t;

typedef struct
{
	XsdkTexture texture;
	XsdkSamplerState sampler;
	bool ready;
} picture_t;

// Frames already queued may still read a texture, so it is freed some frames later.
static void throw_away( XsdkTexture *texture )
{
	texture_memory -= texture->size_bytes;
	if( dead_count == DEAD )
	{
		xsdk_log_write( "video: too many textures freed at once" );	// and one is lost
		return;
	}
	dead[dead_count].texture = *texture;
	dead[dead_count++].frame = frame_number;
}

static bool load_texture( picture_t *t, const char *name, u_int16_t *w, u_int16_t *h, bool *colourkey )
{
	static const uint32_t formats[3] = { XSDK_FORMAT_A8R8G8B8, XSDK_FORMAT_DXT1, XSDK_FORMAT_DXT5 };
	const XsdkSampler sampler = { .mag_filter = XSDK_FILTER_LINEAR, .min_filter = XSDK_FILTER_LINEAR, .mip_filter = XSDK_FILTER_LINEAR,
		.address_u = XSDK_ADDRESS_WRAP, .address_v = XSDK_ADDRESS_WRAP, .max_anisotropy = 4 };
	char path[256];
	texture_header_t head;
	XsdkTexture made;
	uint8_t *data = NULL, *at;
	uint32_t level, lw, lh;
	FILE *f;

	Change_Ext( name, path, ".XTX" );
	f = file_open( path, "rb" );
	if( !f )
	{
		DebugPrintf( "texture not found: %s\n", path );
		return false;
	}
	if( fread( &head, 1, sizeof(head), f ) == sizeof(head) && !memcmp( head.magic, "XTX1", 4 ) && head.format < 3 && head.size < 32 * 1024 * 1024 )
	{
		data = malloc( head.size );
		if( data && fread( data, 1, head.size, f ) != head.size )
		{
			free( data );
			data = NULL;
		}
	}
	fclose( f );
	if( !data || !NT_SUCCESS( xsdk_texture_create( &made, formats[head.format], head.real_width, head.real_height, head.levels, true ) ) )
	{
		free( data );
		DebugPrintf( "texture failed: %s\n", path );
		return false;
	}
	for( level = 0, at = data, lw = head.real_width, lh = head.real_height; level < head.levels; level++ )
	{
		const uint32_t blocks_x = head.format ? (lw + 3) / 4 : lw, blocks_y = head.format ? (lh + 3) / 4 : lh;
		const uint32_t row = blocks_x * (head.format == 0 ? 4 : head.format == 1 ? 8 : 16);
		xsdk_texture_upload( &made, level, at, row );
		at += row * blocks_y;
		if( lw > 1 ) lw /= 2;
		if( lh > 1 ) lh /= 2;
	}
	free( data );
	if( t->ready )
		throw_away( &t->texture );
	t->texture = made;
	t->ready = true;
	texture_memory += made.size_bytes;
	xsdk_texture_sampler_state( &t->sampler, &sampler );
	xsdk_gpu_invalidate( made.address, made.size_bytes );
	*w = head.width;
	*h = head.height;
	*colourkey = head.colourkey != 0;
	DebugPrintf( "texture %s %ux%u, %u KB in all\n", path, head.real_width, head.real_height, (unsigned) (texture_memory / 1024) );
	return true;
}

bool FSCreateTexture( LPTEXTURE *texture, const char *name, u_int16_t *w, u_int16_t *h, int mips, bool *colourkey )
{
	picture_t *t = *texture;
	if( !t )
		t = calloc( 1, sizeof(*t) );
	// As with the other renderers, a missing picture is not an error.
	if( !load_texture( t, name, w, h, colourkey ) && !t->ready )
	{
		free( t );
		return true;
	}
	*texture = t;
	return true;
}

bool update_texture_from_file( LPTEXTURE texture, const char *name, u_int16_t *w, u_int16_t *h, int mips, bool *colourkey )
{
	if( texture )
		load_texture( texture, name, w, h, colourkey );
	return true;
}

void release_texture( LPTEXTURE texture )
{
	picture_t *t = texture;
	if( !t )
		return;
	if( t->ready )
		throw_away( &t->texture );
	free( t );
}

/////////////////////////////////////////////////////////////////////////////
// Buffers, in ordinary memory

typedef struct
{
	uint32_t size;
	uint32_t frame;		// the frame it was last copied for, whole
	uint32_t address;	// where that copy is
	bool dynamic;
	uint8_t pad[3];
} buffer_t;
#define HEAD( P ) ((buffer_t *) (P) - 1)

static void *make_buffer( uint32_t size, bool dynamic )
{
	buffer_t *b = calloc( 1, sizeof(buffer_t) + size + 4 );
	if( !b )
	{
		DebugPrintf( "no memory for a buffer of %u\n", (unsigned) size );
		return NULL;
	}
	b->size = size;
	b->dynamic = dynamic;
	return b + 1;
}

bool FSCreateVertexBuffer( RENDEROBJECT *o, int n ) { return (o->lpVertexBuffer = make_buffer( n * sizeof(LVERTEX), false )) != NULL; }
bool FSCreateDynamicVertexBuffer( RENDEROBJECT *o, int n ) { return (o->lpVertexBuffer = make_buffer( n * sizeof(LVERTEX), true )) != NULL; }
bool FSCreateDynamic2dVertexBuffer( RENDEROBJECT *o, int n ) { return (o->lpVertexBuffer = make_buffer( n * sizeof(TLVERTEX), true )) != NULL; }
bool FSCreateNormalBuffer( RENDEROBJECT *o, int n ) { return (o->lpNormalBuffer = make_buffer( n * sizeof(NORMAL), false )) != NULL; }
bool FSCreateDynamicNormalBuffer( RENDEROBJECT *o, int n ) { return FSCreateNormalBuffer( o, n ); }
bool FSCreateIndexBuffer( RENDEROBJECT *o, int n ) { return (o->lpIndexBuffer = make_buffer( n * 3 * sizeof(WORD), false )) != NULL; }
bool FSCreateDynamicIndexBuffer( RENDEROBJECT *o, int n ) { return (o->lpIndexBuffer = make_buffer( n * 3 * sizeof(WORD), true )) != NULL; }
bool FSLockIndexBuffer( RENDEROBJECT *o, WORD **p ) { *p = o->lpIndexBuffer; return true; }
bool FSUnlockIndexBuffer( RENDEROBJECT *o ) { return true; }
bool FSLockNormalBuffer( RENDEROBJECT *o, NORMAL **p ) { *p = o->lpNormalBuffer; return true; }
bool FSUnlockNormalBuffer( RENDEROBJECT *o ) { return true; }
bool FSLockPretransformedVertexBuffer( RENDEROBJECT *o, TLVERTEX **p ) { *p = o->lpVertexBuffer; return true; }
bool FSLockVertexBuffer( RENDEROBJECT *o, LVERTEX **p )
{
	*p = o->lpVertexBuffer;
	if( *p )
		HEAD( *p )->frame = 0;	// it will change
	return true;
}
bool FSUnlockVertexBuffer( RENDEROBJECT *o ) { return true; }

void FSReleaseRenderObject( RENDEROBJECT *o )
{
	int i;
	if( o->lpVertexBuffer ) free( HEAD( o->lpVertexBuffer ) );
	if( o->lpNormalBuffer ) free( HEAD( o->lpNormalBuffer ) );
	if( o->lpIndexBuffer ) free( HEAD( o->lpIndexBuffer ) );
	o->lpVertexBuffer = o->lpNormalBuffer = o->lpIndexBuffer = NULL;
	for( i = 0; i < o->numTextureGroups; i++ )
	{
		o->textureGroups[i].numVerts = o->textureGroups[i].startVert = 0;
		o->textureGroups[i].texture = NULL;
	}
	o->numTextureGroups = 0;
}

/////////////////////////////////////////////////////////////////////////////
// Drawing

static bool draw( RENDEROBJECT *o, uint32_t primitive, bool flat )
{
	const uint32_t step = primitive == XSDK_PRIMITIVE_LINE_LIST ? 2 : 3, stride = flat ? sizeof(TLVERTEX) : sizeof(LVERTEX);
	const WORD *indices = o->lpIndexBuffer;
	const uint8_t *verts = o->lpVertexBuffer;
	buffer_t *head;
	uint32_t whole = 0;
	int g;

	if( !verts || !o->numTextureGroups )
		return true;
	start_frame();
	if( state_changed )
		send_state();
	if( viewport_changed || flat )
		send_viewport( flat );
	if( flat )
		send_flat_matrix();
	else if( matrix_changed )
		send_matrix();

	head = HEAD( verts );
	if( !head->dynamic )
	{
		if( head->frame != frame_number )
		{
			head->address = frame_copy( verts, head->size );
			head->frame = frame_number;
		}
		whole = head->address;
		if( !whole )
			return true;
	}

	for( g = 0; g < o->numTextureGroups; g++ )
	{
		const TEXTUREGROUP *group = &o->textureGroups[g];
		picture_t *t = group->texture;
		const uint32_t start = group->startVert * stride;
		uint32_t count = indices ? group->numTriangles * 3 : group->numVerts - group->startVert, at = 0;

		if( (int) (indices ? group->numTriangles * 3 : group->numVerts - group->startVert) < (int) step || start >= head->size )
			continue;
		use_shader( !t || !t->ready ? PLAIN : group->colourkey ? CUTOUT : PICTURE, flat );
		if( t && t->ready )
			xsdk_gpu_set_texture( PICTURE_FRAG_SAMPLER_0_0, &t->texture, &t->sampler );
		while( count >= step )
		{
			uint32_t n = count > 65532 ? 65532 : count, i, top = 0, address, bytes;
			n -= n % step;
			if( indices )
			{
				const WORD *first = indices + group->startIndex + at;
				uint32_t list;
				for( i = 0; i < n; i++ )
					if( first[i] > top ) top = first[i];
				bytes = (top + 1) * stride;
				if( start + bytes > head->size )
					break;
				address = whole ? whole + start : frame_copy( verts + start, bytes );
				list = frame_copy( first, n * sizeof(WORD) );
				if( !address || !list )
					return true;
				xsdk_gpu_set_vertices( 0, address, bytes );
				xsdk_gpu_draw_indexed( primitive, list, n, false );
			}
			else
			{
				// A vertex stream holds at most 65535 words.
				if( n > 6 * 1360 ) n = 6 * 1360;
				bytes = n * stride;
				if( start + at * stride + bytes > head->size )
					break;
				address = whole ? whole + start + at * stride : frame_copy( verts + start + at * stride, bytes );
				if( !address )
					return true;
				xsdk_gpu_set_vertices( 0, address, bytes );
				xsdk_gpu_draw( primitive, n );
			}
			at += n;
			count -= n;
		}
	}
	return true;
}

bool draw_object( RENDEROBJECT *o ) { return draw( o, XSDK_PRIMITIVE_TRIANGLE_LIST, false ); }
bool draw_2d_object( RENDEROBJECT *o ) { return draw( o, XSDK_PRIMITIVE_TRIANGLE_LIST, true ); }
bool draw_line_object( RENDEROBJECT *o ) { return draw( o, XSDK_PRIMITIVE_LINE_LIST, false ); }
bool draw_render_object( RENDEROBJECT *o, int primitive, bool flat ) { return draw( o, primitive, flat ); }
