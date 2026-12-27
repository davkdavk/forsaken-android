// The game's sounds, mixed here for the Xbox 360's audio at 48 kHz.
//
// The game's thread changes the sources; a thread of its own on another core mixes them. One lock guards both,
// and is held for one frame of 256 samples at most.

#include "main.h"
#include "sound.h"
#include "util.h"
#include "file.h"
#include "x360.h"

#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <xsdk/audio.h>
#include <xsdk/log.h>
#include <xsdk/thread.h>

struct sound_buffer_t
{
	int16_t *data;		// every sound as 16 bit
	uint32_t frames;
	uint32_t rate;
	int channels;
	int sources;
	bool released;
};

struct sound_source_t
{
	sound_buffer_t *buffer;
	struct sound_source_t *next;
	bool playing, looping, placed;
	float pitch, gain, pan;
	float x, y, z, near, far;
	double at;
	float left, right;		// as last mixed: moved to the new ones over a frame, so there are no clicks
};

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static sound_source_t *sources;
static float ear[3], right[3] = {1, 0, 0};
static bool running;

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

static void mix( float *l, float *r )
{
	sound_source_t *s;
	int i;
	for( s = sources; s; s = s->next )
	{
		const sound_buffer_t *b = s->buffer;
		const double step = (double) b->rate * s->pitch / XSDK_AUDIO_RATE_HZ;
		float to_l, to_r, dl, dr;
		if( !s->playing )
			continue;
		levels( s, &to_l, &to_r );
		if( to_l + to_r + s->left + s->right < 0.002f )
		{
			// Too far to hear, but it goes on.
			s->at += step * XSDK_AUDIO_FRAME_SAMPLES;
			if( s->at >= b->frames )
			{
				if( s->looping ) s->at = fmod( s->at, b->frames );
				else s->playing = false;
			}
			continue;
		}
		dl = (to_l - s->left) / XSDK_AUDIO_FRAME_SAMPLES;
		dr = (to_r - s->right) / XSDK_AUDIO_FRAME_SAMPLES;
		for( i = 0; i < XSDK_AUDIO_FRAME_SAMPLES; i++ )
		{
			uint32_t a = (uint32_t) s->at, z = a + 1;
			const float part = (float) (s->at - a);
			float vl, vr;
			if( z >= b->frames ) z = s->looping ? 0 : a;
			if( b->channels == 1 )
				vl = vr = b->data[a] + (b->data[z] - b->data[a]) * part;
			else
			{
				vl = b->data[a * 2] + (b->data[z * 2] - b->data[a * 2]) * part;
				vr = b->data[a * 2 + 1] + (b->data[z * 2 + 1] - b->data[a * 2 + 1]) * part;
			}
			s->left += dl;
			s->right += dr;
			l[i] += vl * s->left * (1.0f / 32768.0f);
			r[i] += vr * s->right * (1.0f / 32768.0f);
			s->at += step;
			if( s->at >= b->frames )
			{
				if( !s->looping )
				{
					s->playing = false;
					break;
				}
				s->at -= b->frames;
			}
		}
		s->left = to_l;
		s->right = to_r;
	}
}

// Straight up to 0.7, then bends, so many sounds at once do not crackle.
static float soft( float v )
{
	const float a = fabsf( v );
	float out;
	if( a <= 0.7f )
		return v;
	out = 0.7f + 0.3f * (1.0f - 1.0f / (1.0f + (a - 0.7f) / 0.3f));
	return v < 0.0f ? -out : out;
}

static pthread_t thread;

static void *play_all( void *nothing )
{
	static float l[XSDK_AUDIO_FRAME_SAMPLES], r[XSDK_AUDIO_FRAME_SAMPLES];
	while( running )
	{
		float *frame;
		int i;
		const NTSTATUS status = xsdk_audio_next_frame( 100, &frame );
		if( status == STATUS_IO_TIMEOUT )
			continue;
		if( !NT_SUCCESS( status ) )
			break;
		memset( l, 0, sizeof(l) );
		memset( r, 0, sizeof(r) );
		pthread_mutex_lock( &lock );
		mix( l, r );
		pthread_mutex_unlock( &lock );
		memset( frame, 0, XSDK_AUDIO_FRAME_FLOATS * sizeof(float) );
		for( i = 0; i < XSDK_AUDIO_FRAME_SAMPLES; i++ )
		{
			frame[XSDK_AUDIO_FRONT_LEFT * XSDK_AUDIO_FRAME_SAMPLES + i] = soft( l[i] );
			frame[XSDK_AUDIO_FRONT_RIGHT * XSDK_AUDIO_FRAME_SAMPLES + i] = soft( r[i] );
		}
		xsdk_audio_queue_frame();
	}
	return NULL;
}

bool sound_init( void )
{
	NTSTATUS status;
	if( running )
		return true;
	sound_minimum_volume = -10000 / 3;
	status = xsdk_audio_open( 0 );
	if( !NT_SUCCESS( status ) )
	{
		xsdk_log_write( "sound: could not open it, 0x%08X", (unsigned) status );
		return false;
	}
	running = true;
	if( pthread_create( &thread, NULL, play_all, NULL ) )
	{
		running = false;
		xsdk_audio_close();
		return false;
	}
	xsdk_thread_place( xsdk_pthread_handle( thread ), 4 );
	return true;
}

void sound_destroy( void )
{
	if( !running )
		return;
	running = false;
	xsdk_audio_close();
	pthread_join( thread, NULL );
}

bool sound_listener_position( float x, float y, float z )
{
	pthread_mutex_lock( &lock );
	ear[0] = x; ear[1] = y; ear[2] = z;
	pthread_mutex_unlock( &lock );
	return true;
}
bool sound_listener_velocity( float x, float y, float z ) { return true; }
bool sound_listener_orientation( float fx, float fy, float fz, float ux, float uy, float uz )
{
	pthread_mutex_lock( &lock );
	// Left handed: right is up x forward.
	right[0] = uy * fz - uz * fy;
	right[1] = uz * fx - ux * fz;
	right[2] = ux * fy - uy * fx;
	pthread_mutex_unlock( &lock );
	return true;
}

static uint32_t le32( const uint8_t *p ) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t) p[3] << 24; }

sound_buffer_t *sound_load( char *name )
{
	uint8_t head[12], chunk[8], fmt[16], *raw;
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
			const uint32_t size = le32( chunk + 4 );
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
				uint32_t i, got, samples;
				if( size < 8 || size > 32 * 1024 * 1024 || channels < 1 || channels > 2 || (bits != 8 && bits != 16) || !(raw = malloc( size )) )
					break;
				got = fread( raw, 1, size, f );
				samples = got / (bits / 8);
				b = calloc( 1, sizeof(*b) );
				b->data = malloc( samples * 2 + 4 );
				if( !b->data || samples < 4 )
				{
					free( b->data );
					free( b );
					free( raw );
					b = NULL;
					break;
				}
				for( i = 0; i < samples; i++ )
					b->data[i] = bits == 8 ? (raw[i] - 128) * 256 : (int16_t) (raw[i * 2] | raw[i * 2 + 1] << 8);
				free( raw );
				b->rate = rate;
				b->channels = channels;
				b->frames = samples / channels;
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

static void free_buffer( sound_buffer_t *b )
{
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
	s->pitch = s->gain = 1.0f;
	b->sources++;
	pthread_mutex_lock( &lock );
	s->next = sources;
	sources = s;
	pthread_mutex_unlock( &lock );
	return s;
}

void sound_release_source( sound_source_t *s )
{
	sound_source_t **p;
	if( !s )
		return;
	pthread_mutex_lock( &lock );
	for( p = &sources; *p; p = &(*p)->next )
		if( *p == s )
		{
			*p = s->next;
			break;
		}
	pthread_mutex_unlock( &lock );
	if( --s->buffer->sources == 0 && s->buffer->released )
		free_buffer( s->buffer );
	free( s );
}

void sound_position( sound_source_t *s, float x, float y, float z, float near, float far )
{
	pthread_mutex_lock( &lock );
	s->x = x; s->y = y; s->z = z;
	s->near = near; s->far = far;
	s->placed = Sound3D;
	pthread_mutex_unlock( &lock );
}

void sound_set_pitch( sound_source_t *s, float pitch ) { s->pitch = pitch < 0.02f ? 1.0f : pitch > 8.0f ? 8.0f : pitch; }
void sound_volume( sound_source_t *s, long millibels ) { s->gain = millibels >= 0 ? 1.0f : powf( 10.0f, millibels / 2000.0f ); }
void sound_pan( sound_source_t *s, long pan ) { s->pan = pan / 10000.0f; s->placed = false; }

static void play( sound_source_t *s, bool looping )
{
	pthread_mutex_lock( &lock );
	s->at = 0.0;
	s->looping = looping;
	levels( s, &s->left, &s->right );
	s->playing = true;
	pthread_mutex_unlock( &lock );
}
void sound_play( sound_source_t *s ) { play( s, false ); }
void sound_play_looping( sound_source_t *s ) { play( s, true ); }
void sound_stop( sound_source_t *s )
{
	pthread_mutex_lock( &lock );
	s->playing = false;
	pthread_mutex_unlock( &lock );
}
bool sound_is_playing( sound_source_t *s ) { return s->playing; }
