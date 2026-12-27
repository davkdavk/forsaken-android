#ifdef CONTROLS_PICTURE

#include "main.h"
#include "render.h"
#include "new3d.h"
#include "title.h"
#include "controls_screen.h"

extern render_info_t render_info;

static bool open;
static RENDEROBJECT picture;

bool ControlsScreenOpen( void ) { return open; }
void ControlsScreenShow( MENUITEM *Item ) { open = true; }

void ControlsScreenClose( void )
{
	LPTEXTURE texture = picture.numTextureGroups ? picture.textureGroups[0].texture : NULL;
	open = false;
	// It is a big picture, and rarely looked at.
	FSReleaseRenderObject( &picture );
	if( texture )
		release_texture( texture );
}

static bool load( void )
{
	const float w = render_info.window_size.cx, h = render_info.window_size.cy;
	u_int16_t tw, th;
	bool colourkey = false;
	LPTEXTURE texture = NULL;
	TLVERTEX *v;
	WORD *n;
	int i;

	if( !FSCreateTexture( &texture, "data\\textures\\controls.png", &tw, &th, 1, &colourkey ) || !texture )
		return false;
	if( !FSCreateDynamic2dVertexBuffer( &picture, 4 ) || !FSCreateDynamicIndexBuffer( &picture, 2 ) )
	{
		release_texture( texture );
		FSReleaseRenderObject( &picture );
		return false;
	}
	FSLockPretransformedVertexBuffer( &picture, &v );
	for( i = 0; i < 4; i++ )
	{
		memset( &v[i], 0, sizeof(v[i]) );
		v[i].x = i & 1 ? w : 0.0f;
		v[i].y = i & 2 ? h : 0.0f;
		v[i].rhw = 1.0f;
		v[i].color = RGBA_MAKE( 255, 255, 255, 255 );
		v[i].tu = i & 1 ? 1.0f : 0.0f;
		v[i].tv = i & 2 ? 1.0f : 0.0f;
	}
	FSUnlockVertexBuffer( &picture );
	FSLockIndexBuffer( &picture, &n );
	n[0] = 0; n[1] = 1; n[2] = 2; n[3] = 2; n[4] = 1; n[5] = 3;
	FSUnlockIndexBuffer( &picture );
	picture.numTextureGroups = 1;
	picture.textureGroups[0].numVerts = 4;
	picture.textureGroups[0].startVert = picture.textureGroups[0].startIndex = 0;
	picture.textureGroups[0].numTriangles = 2;
	picture.textureGroups[0].colourkey = false;
	picture.textureGroups[0].texture = texture;
	return true;
}

void ControlsScreenDraw( void )
{
	render_viewport_t old, all = {0, 0, 0, 0, 0.0f, 1.0f, 0.0f, 0.0f};
	if( !open )
		return;
	if( !picture.numTextureGroups && !load() )
	{
		open = false;
		return;
	}
	FSGetViewPort( &old );
	all.Width = render_info.window_size.cx;
	all.Height = render_info.window_size.cy;
	FSSetViewPort( &all );
	reset_trans();
	cull_none();
	disable_zbuff();
	draw_2d_object( &picture );
	reset_zbuff();
	reset_cull();
	FSSetViewPort( &old );
}

#endif
