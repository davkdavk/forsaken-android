// Everything render.h asks for, drawn with the Wii's GX.
//
// The game keeps vertices as float position, packed colour, float texture coordinate, and has its own
// lighting, so GX only has to transform them, multiply by the texture and blend.

#include "main.h"
#include "render.h"
#include "new3d.h"
#include "util.h"
#include "file.h"
#include "wii.h"
#include "controls_screen.h"

#include <gccore.h>
#include <malloc.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <ogc/lwp_watchdog.h>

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

/////////////////////////////////////////////////////////////////////////////
// The screen: one picture on the TV, one waiting for it, one being filled.

static GXRModeObj *mode;
static void *pictures[3];
static vs32 shown = 0, waiting = -1;
static vu32 retraces = 0;

static void on_retrace( u32 count )
{
	retraces = retraces + 1;
	if( waiting >= 0 )
	{
		shown = waiting;
		waiting = -1;
	}
}

static void set_state( void );

void wii_video_init( void )
{
	int i;
	void *fifo;
	f32 yscale;
	const u32 fifo_size = 512 * 1024;
	static const GXColor black = {0, 0, 0, 255};

	if( mode )
		return;
	VIDEO_Init();
	mode = VIDEO_GetPreferredMode( NULL );
	// 60 Hz also on a console set to 50 Hz.
	if( (mode->viTVMode >> 2) == VI_PAL )
		mode = VIDEO_HaveComponentCable() && CONF_GetProgressiveScan() > 0 ? &TVEurgb60Hz480Prog : &TVEurgb60Hz480IntDf;
	if( CONF_GetAspectRatio() == CONF_ASPECT_16_9 )
	{
		mode->viWidth = 704;
		mode->viXOrigin = (VI_MAX_WIDTH_NTSC - 704) / 2;
	}
	for( i = 0; i < 3; i++ )
	{
		pictures[i] = MEM_K0_TO_K1( SYS_AllocateFramebuffer( mode ) );
		VIDEO_ClearFrameBuffer( mode, pictures[i], COLOR_BLACK );
	}
	VIDEO_Configure( mode );
	VIDEO_SetNextFramebuffer( pictures[0] );
	VIDEO_SetPostRetraceCallback( on_retrace );
	VIDEO_SetBlack( false );
	VIDEO_Flush();
	VIDEO_WaitVSync();

	fifo = MEM_K0_TO_K1( memalign( 32, fifo_size ) );
	memset( fifo, 0, fifo_size );
	GX_Init( fifo, fifo_size );
	GX_SetCopyClear( black, 0x00FFFFFF );
	yscale = GX_GetYScaleFactor( mode->efbHeight, mode->xfbHeight );
	GX_SetDispCopyYScale( yscale );
	GX_SetScissor( 0, 0, mode->fbWidth, mode->efbHeight );
	GX_SetDispCopySrc( 0, 0, mode->fbWidth, mode->efbHeight );
	GX_SetDispCopyDst( mode->fbWidth, mode->xfbHeight );
	GX_SetCopyFilter( mode->aa, mode->sample_pattern, GX_TRUE, mode->vfilter );
	GX_SetFieldMode( mode->field_rendering, mode->viHeight == 2 * mode->xfbHeight ? GX_ENABLE : GX_DISABLE );
	GX_SetPixelFmt( GX_PF_RGB8_Z24, GX_ZC_LINEAR );
	GX_SetDispCopyGamma( GX_GM_1_0 );
	GX_SetNumChans( 1 );
	GX_SetNumTexGens( 1 );
	GX_SetNumTevStages( 1 );
	GX_SetTexCoordGen( GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY );
	GX_SetChanCtrl( GX_COLOR0A0, GX_DISABLE, GX_SRC_VTX, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE );
	// The game packs colours as A, R, G, B in memory where GX reads R, G, B, A.
	GX_SetTevSwapModeTable( GX_TEV_SWAP0, GX_CH_RED, GX_CH_GREEN, GX_CH_BLUE, GX_CH_ALPHA );
	GX_SetTevSwapModeTable( GX_TEV_SWAP1, GX_CH_GREEN, GX_CH_BLUE, GX_CH_ALPHA, GX_CH_RED );
	GX_SetTevSwapMode( GX_TEVSTAGE0, GX_TEV_SWAP1, GX_TEV_SWAP0 );
	GX_SetVtxAttrFmt( GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0 );
	GX_SetVtxAttrFmt( GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0 );
	GX_SetVtxAttrFmt( GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0 );
	GX_InvVtxCache();
	GX_InvalidateTexAll();
	set_state();
}

void wii_frame_times( u32 *cpu, u32 *all, u32 *late );

void sdl_render_present( render_info_t *info )
{
	static u64 start;
	static u32 frames, late, last, cpu_max, all_max;
	static u64 cpu_sum, all_sum;
	int next = 0;
	u32 level;
	const u64 cpu_done = gettime();
	u64 all_done;

#ifdef CONTROLS_PICTURE
	ControlsScreenDraw();
#endif
	GX_DrawDone();
	all_done = gettime();
	while( next == shown || next == waiting )
		next++;
	GX_SetZMode( GX_TRUE, GX_LEQUAL, GX_TRUE );
	GX_SetColorUpdate( GX_TRUE );
	GX_CopyDisp( pictures[next], GX_TRUE );
	GX_DrawDone();
	while( waiting >= 0 )
		VIDEO_WaitVSync();
	level = IRQ_Disable();
	VIDEO_SetNextFramebuffer( pictures[next] );
	VIDEO_Flush();
	waiting = next;
	IRQ_Restore( level );
	set_state();

	if( start )
	{
		const u32 cpu = ticks_to_microsecs( cpu_done - start ), all = ticks_to_microsecs( all_done - start );
		cpu_sum += cpu;
		all_sum += all;
		if( cpu > cpu_max ) cpu_max = cpu;
		if( all > all_max ) all_max = all;
		if( retraces - last > 1 ) late++;
	}
	last = retraces;
	if( ++frames == 600 )
	{
		DebugPrintf( "[TIME] per frame, us of 16683: CPU %u, longest %u; with drawing %u, longest %u; %u of 600 late\n",
			(unsigned) (cpu_sum / 600), (unsigned) cpu_max, (unsigned) (all_sum / 600), (unsigned) all_max, (unsigned) late );
		frames = late = cpu_max = all_max = 0;
		cpu_sum = all_sum = 0;
	}
	wii_sound_update();
	start = gettime();
}

bool render_flip( render_info_t *info )
{
	sdl_render_present( info );
	return true;
}

static render_display_mode_t modes[1] = { {640, 480} };

bool sdl_init_video( void )
{
	wii_video_init();
	render_info.Mode = modes;
	render_info.NumModes = 1;
	render_info.CurrMode = 0;
	render_info.ThisMode = render_info.WindowsDisplay = render_info.default_mode = modes[0];
	render_info.window_size.cx = 640;
	render_info.window_size.cy = 480;
	render_info.fullscreen = true;
	render_info.aspect_ratio = CONF_GetAspectRatio() == CONF_ASPECT_16_9 ? 16.0f / 9.0f : 4.0f / 3.0f;
	return render_init( &render_info );
}

bool render_init( render_info_t *info )
{
	render_viewport_t view = {0, 0, 640, 480, 0.0f, 1.0f, 0.0f, 0.0f};
	build_gamma_table( 1.0 );
	reset_cull();
	set_normal_states();
	FSSetViewPort( &view );
	info->ok_to_render = true;
	return true;
}

void render_cleanup( render_info_t *info ) { info->ok_to_render = false; }
bool render_mode_select( render_info_t *info ) { return sdl_init_video(); }
bool render_reset( render_info_t *info ) { return false; }
const char *render_error_description( int error ) { return NULL; }
void render_mode_wireframe( void ) {}
void render_mode_points( void ) {}
void render_mode_fill( void ) {}
void build_gamma_table( double gamma ) {}
bool FSBeginScene( void ) { return true; }
bool FSEndScene( void ) { return true; }

/////////////////////////////////////////////////////////////////////////////
// States

static struct
{
	bool depth_test, depth_write, blend;
	u8 source, dest;
	u8 cull;
	u8 colours;
} state = { true, true, false, GX_BL_ONE, GX_BL_ZERO, GX_CULL_NONE, 1 };

static void set_depth( void )
{
	GX_SetZMode( state.depth_test ? GX_TRUE : GX_FALSE, GX_LESS, state.depth_test && state.depth_write ? GX_TRUE : GX_FALSE );
}

static void set_blend( void )
{
	GX_SetBlendMode( state.blend ? GX_BM_BLEND : GX_BM_NONE, state.source, state.dest, GX_LO_CLEAR );
}

static void set_state( void )
{
	set_depth();
	set_blend();
	GX_SetCullMode( state.cull );
	GX_SetColorUpdate( state.colours );
	GX_SetAlphaUpdate( GX_FALSE );
}

void reset_zbuff( void ) { state.depth_test = state.depth_write = true; set_depth(); }
void disable_zbuff_write( void ) { state.depth_write = false; set_depth(); }
void disable_zbuff( void ) { state.depth_test = false; set_depth(); }
void cull_none( void ) { state.cull = GX_CULL_NONE; GX_SetCullMode( state.cull ); }
void cull_cw( void ) { state.cull = GX_CULL_FRONT; GX_SetCullMode( state.cull ); }
void reset_cull( void ) { state.cull = GX_CULL_BACK; GX_SetCullMode( state.cull ); }
void reset_trans( void ) { state.blend = false; state.source = GX_BL_ONE; state.dest = GX_BL_ZERO; set_blend(); }
void reset_filtering( void ) {}
void set_normal_states( void ) { reset_zbuff(); reset_trans(); }

static void add_light( void )
{
	disable_zbuff_write();
	state.blend = true;
	state.source = GX_BL_SRCALPHA;
	state.dest = GX_BL_ONE;
	set_blend();
}
void set_alpha_states( void ) { add_light(); }
void set_alpha_fx_states( void ) { add_light(); }
void set_whiteout_state( void ) { add_light(); }

void render_set_filter( bool red, bool green, bool blue )
{
	// GX has one switch for the three; only the red and blue glasses mode would need more.
	state.colours = red || green || blue ? GX_TRUE : GX_FALSE;
	GX_SetColorUpdate( state.colours );
}

/////////////////////////////////////////////////////////////////////////////
// Matrices. The game is left handed with z into the screen; GX looks along -z.

static RENDERMATRIX world, view, projection;
static bool matrix_changed = true, projection_changed = true;
static render_viewport_t viewport;

bool FSSetWorld( RENDERMATRIX *m ) { world = *m; matrix_changed = true; return true; }
bool FSGetWorld( RENDERMATRIX *m ) { *m = world; return true; }
bool FSSetView( RENDERMATRIX *m ) { view = *m; matrix_changed = true; return true; }
bool FSSetProjection( RENDERMATRIX *m ) { projection = *m; projection_changed = true; return true; }

bool FSGetViewPort( render_viewport_t *v ) { *v = viewport; return true; }
static void load_viewport( void )
{
	const u32 x = viewport.X > 639 ? 0 : viewport.X, y = viewport.Y > 479 ? 0 : viewport.Y;
	GX_SetViewport( x, y, viewport.Width, viewport.Height, 0.0f, 1.0f );
	GX_SetScissor( x, y, viewport.Width > 640 - x ? 640 - x : viewport.Width, viewport.Height > 480 - y ? 480 - y : viewport.Height );
}
bool FSSetViewPort( render_viewport_t *v ) { viewport = *v; load_viewport(); return true; }

static void load_matrices( void )
{
	if( matrix_changed )
	{
		Mtx out;
		int r, c;
		// Row vectors in the game, column vectors in GX.
		for( r = 0; r < 3; r++ )
			for( c = 0; c < 4; c++ )
			{
				const float *w = world.m[c];
				const float v = w[0] * view.m[0][r] + w[1] * view.m[1][r] + w[2] * view.m[2][r] + w[3] * view.m[3][r];
				out[r][c] = r == 2 ? -v : v;
			}
		GX_LoadPosMtxImm( out, GX_PNMTX0 );
	}
	if( projection_changed )
	{
		Mtx44 p;
		memset( p, 0, sizeof(p) );
		// Depth is 0 to 1 in the game and -1 to 0 in GX.
		p[0][0] = projection._11;
		p[0][2] = -projection._31;
		p[1][1] = projection._22;
		p[1][2] = -projection._32;
		p[2][2] = -(projection._33 - 1.0f);
		p[2][3] = projection._43;
		p[3][2] = -1.0f;
		GX_LoadProjectionMtx( p, GX_PERSPECTIVE );
	}
	matrix_changed = projection_changed = false;
}

static void load_flat_matrices( void )
{
	Mtx44 p;
	Mtx m;
	guOrtho( p, 0.0f, 480.0f, 0.0f, 640.0f, 0.0f, 1.0f );
	GX_LoadProjectionMtx( p, GX_ORTHOGRAPHIC );
	guMtxIdentity( m );
	GX_LoadPosMtxImm( m, GX_PNMTX0 );
	matrix_changed = projection_changed = true;
}

/////////////////////////////////////////////////////////////////////////////
// Clearing part of the picture is a rectangle at the far end.

static void clear( XYRECT *rect, bool colour )
{
	Mtx44 p;
	Mtx m;
	const f32 x1 = rect ? rect->x1 : 0, y1 = rect ? rect->y1 : 0, x2 = rect ? rect->x2 : 640, y2 = rect ? rect->y2 : 480;
	GX_SetViewport( 0, 0, 640, 480, 0.0f, 1.0f );
	GX_SetScissor( 0, 0, 640, 480 );
	guOrtho( p, 0.0f, 480.0f, 0.0f, 640.0f, 0.0f, 1.0f );
	GX_LoadProjectionMtx( p, GX_ORTHOGRAPHIC );
	guMtxIdentity( m );
	GX_LoadPosMtxImm( m, GX_PNMTX0 );
	matrix_changed = projection_changed = true;
	GX_SetZMode( GX_TRUE, GX_ALWAYS, GX_TRUE );
	GX_SetBlendMode( GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR );
	GX_SetCullMode( GX_CULL_NONE );
	GX_SetColorUpdate( colour ? GX_TRUE : GX_FALSE );
	GX_SetAlphaCompare( GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0 );
	GX_SetTevOrder( GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0 );
	GX_SetTevOp( GX_TEVSTAGE0, GX_PASSCLR );
	GX_ClearVtxDesc();
	GX_SetVtxDesc( GX_VA_POS, GX_DIRECT );
	GX_SetVtxDesc( GX_VA_CLR0, GX_DIRECT );
	GX_Begin( GX_QUADS, GX_VTXFMT0, 4 );
	GX_Position3f32( x1, y1, -1.0f ); GX_Color1u32( 0xFF000000 );
	GX_Position3f32( x2, y1, -1.0f ); GX_Color1u32( 0xFF000000 );
	GX_Position3f32( x2, y2, -1.0f ); GX_Color1u32( 0xFF000000 );
	GX_Position3f32( x1, y2, -1.0f ); GX_Color1u32( 0xFF000000 );
	GX_End();
	set_state();
	load_viewport();
}

bool FSClear( XYRECT *rect ) { clear( rect, true ); return true; }
bool FSClearDepth( XYRECT *rect ) { clear( rect, false ); return true; }
bool FSClearBlack( void ) { clear( NULL, true ); return true; }

/////////////////////////////////////////////////////////////////////////////
// Textures, made by tools/wii_data.py: a 32 byte header, then GX texels with all sizes.

typedef struct
{
	char magic[4];		// "GXT1"
	u16 width, height;	// of the original, for the game's own sums
	u16 real_width, real_height;
	u8 format, levels, colourkey, spare;
	u32 size;
	u8 pad[12];
} texture_header_t;

typedef struct
{
	GXTexObj object;
	void *texels;
	u8 format;
} gx_texture_t;

static u32 texture_memory;

static bool load_texture( gx_texture_t *t, const char *name, u_int16_t *width, u_int16_t *height, bool *colourkey )
{
	char path[256];
	texture_header_t head;
	void *texels = NULL;
	FILE *f;

	Change_Ext( name, path, ".GXT" );
	f = file_open( path, "rb" );
	if( !f )
	{
		DebugPrintf( "texture not found: %s\n", path );
		return false;
	}
	if( fread( &head, 1, sizeof(head), f ) == sizeof(head) && !memcmp( head.magic, "GXT1", 4 ) && head.size < 4 * 1024 * 1024 )
	{
		texels = memalign( 32, head.size );
		if( texels && fread( texels, 1, head.size, f ) != head.size )
		{
			free( texels );
			texels = NULL;
		}
	}
	fclose( f );
	if( !texels )
	{
		DebugPrintf( "texture failed: %s\n", path );
		return false;
	}
	DCFlushRange( texels, head.size );
	if( t->texels )
	{
		GX_DrawDone();
		texture_memory -= malloc_usable_size( t->texels );
		free( t->texels );
	}
	t->texels = texels;
	t->format = head.format;
	texture_memory += malloc_usable_size( texels );
	GX_InitTexObj( &t->object, texels, head.real_width, head.real_height, head.format, GX_REPEAT, GX_REPEAT, head.levels > 1 );
	GX_InitTexObjLOD( &t->object, head.levels > 1 ? GX_LIN_MIP_NEAR : GX_LINEAR, GX_LINEAR, 0.0f, head.levels - 1, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1 );
	GX_InvalidateTexAll();
	*width = head.width;
	*height = head.height;
	*colourkey = head.colourkey != 0;
	DebugPrintf( "texture %s %ux%u, %u KB in all\n", path, head.real_width, head.real_height, (unsigned) (texture_memory / 1024) );
	return true;
}

bool FSCreateTexture( LPTEXTURE *texture, const char *name, u_int16_t *width, u_int16_t *height, int mips, bool *colourkey )
{
	gx_texture_t *t = *texture;
	if( !t )
		t = memalign( 32, sizeof(*t) ), memset( t, 0, sizeof(*t) );
	// As with the other renderers, a missing picture is not an error.
	if( !load_texture( t, name, width, height, colourkey ) && !t->texels )
	{
		free( t );
		return true;
	}
	*texture = t;
	return true;
}

bool update_texture_from_file( LPTEXTURE texture, const char *name, u_int16_t *width, u_int16_t *height, int mips, bool *colourkey )
{
	if( texture )
		load_texture( texture, name, width, height, colourkey );
	return true;
}

void release_texture( LPTEXTURE texture )
{
	gx_texture_t *t = texture;
	if( !t )
		return;
	GX_DrawDone();
	texture_memory -= malloc_usable_size( t->texels );
	free( t->texels );
	free( t );
}

/////////////////////////////////////////////////////////////////////////////
// Buffers. Those that stay the same are read by GX where they are. "Dynamic" ones are often filled
// again before GX has got to them, so their vertices are sent with the drawing.

typedef struct
{
	u32 size;
	bool dynamic;
	bool changed;
	u8 pad[24];
} buffer_t;

static void *make_buffer( u32 size, bool dynamic )
{
	buffer_t *b = memalign( 32, sizeof(buffer_t) + ((size + 31) & ~31) );
	if( !b )
	{
		DebugPrintf( "no memory for a buffer of %u\n", (unsigned) size );
		return NULL;
	}
	b->size = size;
	b->dynamic = dynamic;
	b->changed = true;
	return b + 1;
}
#define HEAD( P ) ((buffer_t *) (P) - 1)

bool FSCreateVertexBuffer( RENDEROBJECT *o, int n ) { return (o->lpVertexBuffer = make_buffer( n * sizeof(LVERTEX), false )) != NULL; }
bool FSCreateDynamicVertexBuffer( RENDEROBJECT *o, int n ) { return (o->lpVertexBuffer = make_buffer( n * sizeof(LVERTEX), true )) != NULL; }
bool FSCreateDynamic2dVertexBuffer( RENDEROBJECT *o, int n ) { return (o->lpVertexBuffer = make_buffer( n * sizeof(TLVERTEX), true )) != NULL; }
bool FSCreateNormalBuffer( RENDEROBJECT *o, int n ) { return (o->lpNormalBuffer = make_buffer( n * sizeof(NORMAL), false )) != NULL; }
bool FSCreateDynamicNormalBuffer( RENDEROBJECT *o, int n ) { return FSCreateNormalBuffer( o, n ); }
bool FSCreateIndexBuffer( RENDEROBJECT *o, int n ) { return (o->lpIndexBuffer = make_buffer( n * 3 * sizeof(WORD), false )) != NULL; }
bool FSCreateDynamicIndexBuffer( RENDEROBJECT *o, int n ) { return FSCreateIndexBuffer( o, n ); }
bool FSLockIndexBuffer( RENDEROBJECT *o, WORD **p ) { *p = o->lpIndexBuffer; return true; }
bool FSUnlockIndexBuffer( RENDEROBJECT *o ) { return true; }
bool FSLockNormalBuffer( RENDEROBJECT *o, NORMAL **p ) { *p = o->lpNormalBuffer; return true; }
bool FSUnlockNormalBuffer( RENDEROBJECT *o ) { return true; }
bool FSLockPretransformedVertexBuffer( RENDEROBJECT *o, TLVERTEX **p ) { *p = o->lpVertexBuffer; return true; }
bool FSLockVertexBuffer( RENDEROBJECT *o, LVERTEX **p )
{
	*p = o->lpVertexBuffer;
	if( *p )
		HEAD( *p )->changed = true;
	return true;
}
bool FSUnlockVertexBuffer( RENDEROBJECT *o ) { return true; }

void FSReleaseRenderObject( RENDEROBJECT *o )
{
	int i;
	if( o->lpVertexBuffer || o->lpNormalBuffer || o->lpIndexBuffer )
		GX_DrawDone();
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

static bool draw( RENDEROBJECT *o, u8 primitive, bool flat )
{
	const int step = primitive == GX_LINES ? 2 : 3;
	const u32 stride = flat ? sizeof(TLVERTEX) : sizeof(LVERTEX);
	const WORD *indices = o->lpIndexBuffer;
	u8 *verts = o->lpVertexBuffer;
	bool direct;
	int g;

	if( !verts || !o->numTextureGroups )
		return true;
	direct = flat || HEAD( verts )->dynamic;
	if( !direct && HEAD( verts )->changed )
	{
		DCFlushRange( verts, HEAD( verts )->size );
		HEAD( verts )->changed = false;
		GX_InvVtxCache();
	}
	if( flat )
		load_flat_matrices();
	else
		load_matrices();

	GX_ClearVtxDesc();
	GX_SetVtxDesc( GX_VA_POS, direct ? GX_DIRECT : GX_INDEX16 );
	GX_SetVtxDesc( GX_VA_CLR0, direct ? GX_DIRECT : GX_INDEX16 );
	GX_SetVtxDesc( GX_VA_TEX0, direct ? GX_DIRECT : GX_INDEX16 );

	for( g = 0; g < o->numTextureGroups; g++ )
	{
		const TEXTUREGROUP *group = &o->textureGroups[g];
		const gx_texture_t *t = group->texture;
		const int first = indices ? group->startIndex : 0;
		int left = indices ? group->numTriangles * 3 : group->numVerts - group->startVert, at = first;
		u8 *base = verts + group->startVert * stride;

		if( left < step )
			continue;
		if( t )
		{
			GX_LoadTexObj( (GXTexObj *) &t->object, GX_TEXMAP0 );
			GX_SetTevOrder( GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0 );
			GX_SetTevOp( GX_TEVSTAGE0, GX_MODULATE );
		}
		else
		{
			GX_SetTevOrder( GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0 );
			GX_SetTevOp( GX_TEVSTAGE0, GX_PASSCLR );
		}
		if( group->colourkey )
		{
			GX_SetZCompLoc( GX_FALSE );
			GX_SetAlphaCompare( GX_GREATER, 100, GX_AOP_AND, GX_ALWAYS, 0 );
		}
		else
		{
			GX_SetZCompLoc( GX_TRUE );
			GX_SetAlphaCompare( GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0 );
		}
		if( !direct )
		{
			GX_SetArray( GX_VA_POS, base + offsetof( LVERTEX, x ), stride );
			GX_SetArray( GX_VA_CLR0, base + offsetof( LVERTEX, color ), stride );
			GX_SetArray( GX_VA_TEX0, base + offsetof( LVERTEX, tu ), stride );
		}
		while( left >= step )
		{
			int n = left > 65532 ? 65532 : left, i;
			n -= n % step;
			GX_Begin( primitive, GX_VTXFMT0, n );
			if( !direct )
				for( i = 0; i < n; i++, at++ )
				{
					const u16 v = indices ? indices[at] : at;
					GX_Position1x16( v );
					GX_Color1x16( v );
					GX_TexCoord1x16( v );
				}
			else if( flat )
				for( i = 0; i < n; i++, at++ )
				{
					const TLVERTEX *v = (const TLVERTEX *) base + (indices ? indices[at] : at);
					GX_Position3f32( v->x, v->y, 0.0f );
					GX_Color1u32( v->color );
					GX_TexCoord2f32( v->tu, v->tv );
				}
			else
				for( i = 0; i < n; i++, at++ )
				{
					const LVERTEX *v = (const LVERTEX *) base + (indices ? indices[at] : at);
					GX_Position3f32( v->x, v->y, v->z );
					GX_Color1u32( v->color );
					GX_TexCoord2f32( v->tu, v->tv );
				}
			GX_End();
			left -= n;
		}
	}
	return true;
}

bool draw_object( RENDEROBJECT *o ) { return draw( o, GX_TRIANGLES, false ); }
bool draw_2d_object( RENDEROBJECT *o ) { return draw( o, GX_TRIANGLES, true ); }
bool draw_line_object( RENDEROBJECT *o ) { return draw( o, GX_LINES, false ); }
bool draw_render_object( RENDEROBJECT *o, int primitive, bool flat ) { return draw( o, primitive, flat ); }
