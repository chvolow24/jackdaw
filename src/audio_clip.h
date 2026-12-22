/*****************************************************************************************************************
  Jackdaw | https://jackdaw-audio.net/ | a free, keyboard-focused DAW | built on SDL (https://libsdl.org/)
******************************************************************************************************************

  Copyright (C) 2023-2026 Charlie Volow
  
  Jackdaw is licensed under the GNU General Public License.

*****************************************************************************************************************/

/*****************************************************************************************************************
    audio_clip.h

    * container for all persistent linear PCM audio data
    * referenced on timeline as ClipRef (see clipref.h)
    * can be recorded directly from a audio device (audio_conn.h)
    * MIDI counterpart in midi_clip.h
*****************************************************************************************************************/

#ifndef JDAW_AUDIO_CLIP_H
#define JDAW_AUDIO_CLIP_H

#include <pthread.h>
#include <stdatomic.h>
#include "textbox.h"

typedef struct clip_ref ClipRef;
typedef struct track Track;
typedef struct audio_conn AudioConn;
typedef struct clip Clip;

typedef struct waveform_chunk {
    float min;
    float max;
} WaveformChunk;

typedef struct waveform_data {
    int32_t init_len;
    Clip *clip;
    int num_channels;
    int32_t num_ck64;
    WaveformChunk *ck64[2];
    WaveformChunk *ck512[2];
    pthread_mutex_t lock;
} WaveformData;


typedef struct clip {
    char name[MAX_NAMELENGTH];
    bool deleted;
    uint8_t channels;
    _Atomic uint32_t len_sframes;
    /* ClipRef *refs[MAX_CLIP_REFS]; */
    /* uint16_t num_refs; */
    
    ClipRef **refs;
    uint16_t num_refs;
    uint16_t refs_alloc_len;

    pthread_mutex_t buf_realloc_lock;
    float *L;
    int32_t L_alloc_len;
    float *R;
    int32_t R_alloc_len;
    uint32_t write_bufpos_sframes;
    /* Recording in */
    Track *target;
    bool recording;
    AudioConn *recorded_from;
    WaveformData waveform;

    char *flac_stream_filepath_L;
    uint8_t *flac_stream_mmap_L;
    size_t flac_stream_size_L;
    char *flac_stream_filepath_R;
    uint8_t *flac_stream_mmap_R;
    size_t flac_stream_size_R;
    float flac_stream_gain_L;
    float flac_stream_gain_R;
} Clip;



/* mandatory after alloc */
void clip_init(Clip *clip);

/* Higher-level than alloc->init */
Clip *clip_create(AudioConn *dev, Track *target);

void clip_destroy(Clip *clip);
void clip_destroy_no_displace(Clip *clip);
void clip_split_stereo_to_mono(Clip *to_split, Clip **new_L, Clip **new_R);
/* void clip_initialize_waveform(Clip *clip); */

void clip_init_or_update_waveform(Clip *clip);

/* Create a memory-mapped temporary encoding clip data as FLAC */
int clip_create_or_update_mmap(Clip *clip, void *resample_ctx_maybe);
/* FLAC stream already exists, just need to create file and copy */
int clip_create_or_update_mmap_from_data(Clip *clip, int channel, uint8_t *data, size_t data_size, float gain);

#endif
