// The game's sounds on ASND's 16 voices.
//
// The game may have many more sounds going than that, most of them far away. Every playing sound is
// followed here; the loudest get a voice, and a looping one gets its voice back when it is near again.

#include "main.h"
#include "sound.h"
#include "util.h"
#include "file.h"
#include "wii.h"

#include <asndlib.h>
#include <gccore.h>
#include <malloc.h>
#include <math.h>
#include <ogc/lwp_watchdog.h>
#include <stdio.h>

#define VOICES 16

struct sound_buffer_t
{
	void *data;
	u32 size;
	u32 rate;
	int format;
	float seconds;
	int sources;
	bool released;
};

struct sound_source_t
{
	sound_buffer_t *buffer;
	struct sound_source_t *next;
	bool playing, looping, placed;
	int voice;
	float pitch, gain, pan;
	float x, y, z, near, far;
	u64 ends;
	float loud;
};

static sound_source_t *sources;
static sound_source_t *voices[VOICES];
static float ear[3], right[3] = {1, 0, 0};
static u32 memory;

bool sound_init( void )
{
	static bool ready;
	if( ready )
		return true;
	ready = true;
	ASND_Init();
	ASND_Pause( 0 );
	sound_minimum_volume = -10000 / 3;
	return true;
}

void sound_destroy( void ) { ASND_End(); }

bool sound_listener_position( float x, float y, float z ) { ear[0] = x; ear[1] = y; ear[2] = z; return true; }
bool sound_listener_velocity( float x, float y, float z ) { return true; }
bool sound_listener_orientation( float fx, float fy, float fz, float ux, float uy, float uz )
{
	// Left handed: right is up x forward.
	right[0] = uy * fz - uz * fy;
	right[1] = uz * fx - ux * fz;
	right[2] = ux * fy - uy * fx;
	return true;
}

static u32 le32( const u8 *p ) { return p[0] | p[1] << 8 | p[2] << 16 | (u32) p[3] << 24; }

sound_buffer_t *sound_load( char *name )
{
	u8 head[12], chunk[8], fmt[16];
	sound_buffer_t *b = NULL;
	int channels = 1, bits = 8, rate = 22050;
	FILE *f = file_open( name, "rb" );
	if( !f )
	{
		DebugPrintf( "sound not found: %s\n", name );
		return NULL;
	}
	if( fread( head, 1, 12, f ) == 12 && !memcmp( head, "RIFF", 4 ) )
		while( fread( chunk, 1, 8, f ) == 8 )
		{
			const u32 size = le32( chunk + 4 );
			if( !memcmp( chunk, "fmt ", 4 ) && size >= 16 )
			{
				fread( fmt, 1, 16, f );
				channels = fmt[2];
				rate = le32( fmt + 4 );
				bits = fmt[14];
				fseek( f, size - 16 + (size & 1), SEEK_CUR );
			}
			else if( !memcmp( chunk, "data", 4 ) )
			{
				const u32 whole = size & ~31u;
				u32 i, got;
				if( whole < 64 || whole > 4 * 1024 * 1024 )
					break;
				b = calloc( 1, sizeof(*b) );
				b->data = memalign( 32, whole );
				if( !b->data )
				{
					free( b );
					b = NULL;
					break;
				}
				got = fread( b->data, 1, whole, f );
				memset( (u8 *) b->data + got, 0, whole - got );
				if( bits == 8 )
					for( i = 0; i < got; i++ ) ((u8 *) b->data)[i] ^= 0x80;
				else
					for( i = 0; i < got / 2; i++ ) ((u16 *) b->data)[i] = __builtin_bswap16( ((u16 *) b->data)[i] );
				DCFlushRange( b->data, whole );
				b->size = whole;
				b->rate = rate;
				b->format = bits == 8 ? (channels == 1 ? VOICE_MONO_8BIT : VOICE_STEREO_8BIT) : (channels == 1 ? VOICE_MONO_16BIT : VOICE_STEREO_16BIT);
				b->seconds = (float) whole / (rate * channels * (bits / 8));
				memory += whole;
				break;
			}
			else
				fseek( f, size + (size & 1), SEEK_CUR );
		}
	fclose( f );
	if( !b )
		DebugPrintf( "sound failed: %s\n", name );
	return b;
}

static void quiet( sound_source_t *s )
{
	if( s->voice >= 0 )
	{
		ASND_StopVoice( s->voice );
		voices[s->voice] = NULL;
		s->voice = -1;
	}
}

static void free_buffer( sound_buffer_t *b )
{
	// The mixer may still be on its last block of it.
	VIDEO_WaitVSync();
	memory -= b->size;
	free( b->data );
	free( b );
}

void sound_release_buffer( sound_buffer_t *b )
{
	if( !b )
		return;
	b->released = true;
	if( !b->sources )
		free_buffer( b );
}

sound_source_t *sound_source( sound_buffer_t *b )
{
	sound_source_t *s;
	if( !b )
		return NULL;
	s = calloc( 1, sizeof(*s) );
	s->buffer = b;
	s->voice = -1;
	s->pitch = s->gain = 1.0f;
	s->next = sources;
	sources = s;
	b->sources++;
	return s;
}

void sound_release_source( sound_source_t *s )
{
	sound_source_t **p;
	if( !s )
		return;
	quiet( s );
	for( p = &sources; *p; p = &(*p)->next )
		if( *p == s )
		{
			*p = s->next;
			break;
		}
	if( --s->buffer->sources == 0 && s->buffer->released )
		free_buffer( s->buffer );
	free( s );
}

void sound_position( sound_source_t *s, float x, float y, float z, float near, float far )
{
	s->x = x; s->y = y; s->z = z;
	s->near = near; s->far = far;
	s->placed = Sound3D;
}

void sound_set_pitch( sound_source_t *s, float pitch ) { s->pitch = pitch ? pitch : 1.0f; }
void sound_volume( sound_source_t *s, long millibels ) { s->gain = millibels >= 0 ? 1.0f : powf( 10.0f, millibels / 2000.0f ); }
void sound_pan( sound_source_t *s, long pan ) { s->pan = pan / 10000.0f; s->placed = false; }

static void levels( const sound_source_t *s, float *l, float *r )
{
	float gain = s->gain, pan = s->pan;
	if( s->placed )
	{
		const float dx = s->x - ear[0], dy = s->y - ear[1], dz = s->z - ear[2];
		float d = sqrtf( dx * dx + dy * dy + dz * dz );
		pan = d > 1.0f ? (dx * right[0] + dy * right[1] + dz * right[2]) / d : 0.0f;
		if( d > s->far && s->far > s->near )
			d = s->far;
		if( d > s->near && s->near > 0.0f )
			gain *= s->near / d;
	}
	gain *= 0.5f;
	*l = gain * (pan > 0.0f ? 1.0f - 0.8f * pan : 1.0f);
	*r = gain * (pan < 0.0f ? 1.0f + 0.8f * pan : 1.0f);
}

static void give_voice( sound_source_t *s, int v )
{
	float l, r;
	int pitch = s->buffer->rate * s->pitch;
	levels( s, &l, &r );
	if( pitch > 96000 ) pitch = 96000;
	if( pitch < 1000 ) pitch = 1000;
	voices[v] = s;
	s->voice = v;
	if( s->looping )
		ASND_SetInfiniteVoice( v, s->buffer->format, pitch, 0, s->buffer->data, s->buffer->size, l * 255, r * 255 );
	else
		ASND_SetVoice( v, s->buffer->format, pitch, 0, s->buffer->data, s->buffer->size, l * 255, r * 255, NULL );
}

static float loudness( const sound_source_t *s )
{
	float l, r;
	levels( s, &l, &r );
	return l + r;
}

static void find_voice( sound_source_t *s )
{
	int v, worst = -1;
	float least = loudness( s );
	if( least < 0.01f )
		return;
	for( v = 0; v < VOICES; v++ )
	{
		if( !voices[v] )
		{
			give_voice( s, v );
			return;
		}
		if( voices[v]->loud < least )
		{
			least = voices[v]->loud;
			worst = v;
		}
	}
	if( worst >= 0 )
	{
		quiet( voices[worst] );
		give_voice( s, worst );
	}
}

static void play( sound_source_t *s, bool looping )
{
	quiet( s );
	s->playing = true;
	s->looping = looping;
	s->ends = gettime() + millisecs_to_ticks( (u64) (s->buffer->seconds * 1000.0f / s->pitch) + 40 );
	s->loud = loudness( s );
	find_voice( s );
}
void sound_play( sound_source_t *s ) { play( s, false ); }
void sound_play_looping( sound_source_t *s ) { play( s, true ); }
void sound_stop( sound_source_t *s ) { quiet( s ); s->playing = false; }

bool sound_is_playing( sound_source_t *s )
{
	if( s->playing && !s->looping && gettime() > s->ends )
		sound_stop( s );
	return s->playing;
}

void wii_sound_update( void )
{
	sound_source_t *s;
	for( s = sources; s; s = s->next )
	{
		float l, r;
		int pitch;
		if( !sound_is_playing( s ) )
			continue;
		levels( s, &l, &r );
		s->loud = l + r;
		if( s->voice < 0 )
			continue;
		pitch = s->buffer->rate * s->pitch;
		ASND_ChangePitchVoice( s->voice, pitch > 96000 ? 96000 : pitch < 1000 ? 1000 : pitch );
		ASND_ChangeVolumeVoice( s->voice, l * 255, r * 255 );
	}
	for( s = sources; s; s = s->next )
		if( s->playing && s->looping && s->voice < 0 && s->loud > 0.02f )
			find_voice( s );
}
