/*****************************************************************************************************************
  Jackdaw | https://jackdaw-audio.net/ | a free, keyboard-focused DAW | built on SDL (https://libsdl.org/)
******************************************************************************************************************

  Copyright (C) 2023-2026 Charlie Volow
  
  Jackdaw is licensed under the GNU General Public License.

*****************************************************************************************************************/

/*****************************************************************************************************************
    tempo.h

    * ClickTracks, metronomes, time signatures
 *****************************************************************************************************************/

#ifndef JDAW_TEMPO_H
#define JDAW_TEMPO_H

#include <stdint.h>
#include "api.h"
#include "components.h"
#include "endpoint.h"
#include "rwlock.h"
#include "layout.h"
#include "textbox.h"
#include "timeview.h"

#define MAX_BEATS_PER_BAR 13
#define MAX_CLICK_TRACKS 16
#define CLICK_POS_STR_LEN 32
#define BARS_FOR_NOTHING 2

#define BPM_STRLEN 16

/* typedef enum beat_prominence { */
/*     BP_SEGMENT=0, */
/*     BP_MEASURE=1, */
/*     BP_BEAT=2, */
/*     BP_SUBDIV=3, */
/*     BP_SUBDIV2=4, */
/*     BP_NONE=5 */
/* } BeatProminence; */

typedef enum beat_prominence {
    BP_SEGMENT,
    BP_MEASURE,
    BP_BEAT,
    BP_SD,
    BP_SSD,
    BP_SSSD,
    BP_NONE
} BeatProminence;

typedef struct measure_config {
    float bpm;
    int32_t dur_sframes;
    uint8_t num_beats;
    uint8_t beat_len_atoms[MAX_BEATS_PER_BAR];
    uint8_t num_atoms;
    int32_t atom_dur_approx; /* Not to be used for precise calculations */
} MeasureConfig;

typedef struct click_track ClickTrack;
typedef struct click_segment ClickSegment;
typedef struct click_segment {
    ClickTrack *track;
    int32_t start_pos;
    /* int32_t end_pos; */
    int16_t first_measure_index;
    int32_t num_measures;
    ClickTrack *click_track;
    MeasureConfig cfg;

    ClickSegment *next;
    ClickSegment *prev;

    int32_t start_pos_internal;
    Endpoint start_pos_ep;
    Endpoint bpm_ep;

    Label *bpm_label;
} ClickSegment;

typedef struct timeline Timeline;

typedef struct click_track_pos {
    ClickSegment *seg;
    int measure;
    int beat; /* (e.g. quarter) */
    int sd; /* subdiv (e.g. eighth) */
    int ssd; /* sub-subdiv (e.g. sixteenth) */
    int sssd; /* sub-sub-subdiv (e.g. thirty-second) */
    double remainder; /* as a fraction of sd len */
} ClickTrackPos;

typedef struct metronome_buffer {
    const char *filepath;
    const char *name;
    float *buf;
    int32_t buf_len;
    int used_in; /* Reference counter */
} MetronomeBuffer;

typedef struct metronome_config {
    MetronomeBuffer *bp_measure_buf;
    MetronomeBuffer *bp_beat_buf;
    MetronomeBuffer *bp_offbeat_buf;
    MetronomeBuffer *bp_subdiv_buf;
    float vol;
    Endpoint vol_ep;
} MetronomeConfig;


enum ts_end_bound_behavior {
    SEGMENT_FIXED_END_POS=0,
    SEGMENT_FIXED_NUM_MEASURES=1
};
typedef struct click_track {

    UsrRWLock lock;
    
    char name[255];
    ClickSegment *segments;
    uint8_t index;
    /* uint8_t num_segments; */
    uint8_t current_segment;
    char bpm_str[BPM_STRLEN];

    /* Metronome *metronome; */
    MetronomeConfig metronome;
    float *metronome_buf;
    int32_t metronome_buf_len;
    /* Button *metronome_button; */
    Textbox *metronome_button;
    Textbox *edit_button;
    Slider *metronome_vol_slider;
    /* float *metronome_buffers[2]; */
    /* uint16_t metronome_buffer_lens[2]; */
    /* bool metronome_offbeats; */
    /* float metronome_volume; */
    Timeline *tl;

    char pos_str[CLICK_POS_STR_LEN];
    Textbox *readout;

    Layout *layout;
    SDL_Rect *colorbar_rect;
    SDL_Rect *console_rect;
    SDL_Rect *right_console_rect;
    SDL_Rect *right_colorbar_rect;

    _Atomic bool muted;
    enum ts_end_bound_behavior end_bound_behavior;

    /* Settings GUI objs */
    char num_beats_str[3];
    char tempo_str[BPM_STRLEN];
    char subdiv_len_strs[MAX_BEATS_PER_BAR][2];

    /* API */
    APINode api_node;
    Endpoint end_bound_behavior_ep;
    
} ClickTrack;

/* Public utils */
void click_track_pos_fprint(FILE *f, ClickTrackPos pos);
ClickTrackPos click_track_pos_round(ClickTrackPos in, BeatProminence bp);
ClickTrackPos click_track_get_pos(ClickTrack *ct, int32_t tl_pos);
int32_t click_track_pos_to_tl_pos(const ClickTrackPos *ctp);
ClickTrackPos click_track_pos_do_increment(ClickTrackPos ctp, BeatProminence bp);
ClickTrackPos click_track_pos_do_decrement(ClickTrackPos ctp, BeatProminence bp);

/* Timeline interface */
ClickTrack *timeline_add_click_track(Timeline *tl);
void timeline_cut_click_track_at_cursor(Timeline *tl);
void timeline_increment_tempo_at_cursor(Timeline *tl, int inc_by);
void click_track_goto_prox_beat(ClickTrack *tt, int direction, BeatProminence bp);
void click_track_get_prox_beats(ClickTrack *ct, int32_t pos, BeatProminence bp, int32_t *next_pos_dst, int32_t *prev_pos_dst);
/* void timeline_goto_prox_beat(Timeline *tl, int direction, BeatProminence bp); */
void timeline_click_track_set_tempo_at_cursor(Timeline *tl);
void timeline_click_track_edit(Timeline *tl);
void click_track_edit(ClickTrack *ct);
bool timeline_click_track_delete(Timeline *tl);
void click_track_delete(ClickTrack *ct);

ClickTrack *click_track_active_at_cursor(Timeline *tl);
ClickSegment *click_segment_active_at_cursor(Timeline *tl);

/* Reset the on-screen bar.beat.subdiv:sample indicator */
void click_track_set_readout(ClickTrack *ct, int32_t tl_pos);

/* Required in settings.c */
ClickSegment *click_track_get_segment_at_pos(ClickTrack *t, int32_t pos);
void click_segment_set_config(ClickSegment *s, int num_measures, float bpm, uint8_t num_beats, uint8_t *subdivs, enum ts_end_bound_behavior ebb);
void click_segment_destroy(ClickSegment *s);


/* For piano roll and JLily */
void click_segment_get_durs_at(ClickTrack *ct, int32_t at, int32_t *measure_dur, int32_t *beat_dur, int32_t *subdiv_dur);

void click_segment_fprint(FILE *f, ClickSegment *s);

/* int32_t click_track_bar_beat_subdiv(ClickTrack *tt, int32_t pos, int *bar_p, int *beat_p, int *subdiv_p, ClickSegment **segment_p, bool set_readout); */
void click_track_draw_segments(ClickTrack *tt, TimeView *tv, SDL_Rect draw_rect);
void click_track_draw(ClickTrack *tt);

typedef struct project Project;
void click_track_destroy(ClickTrack *tt);

void click_track_mute_unmute(ClickTrack *t);
void click_track_increment_vol(ClickTrack *tt);
void click_track_decrement_vol(ClickTrack *tt);
void click_track_delete_segment_at_cursor(ClickTrack *ct);
/* void project_init_metronomes(Project *proj); */
void session_init_metronomes(Session *session);
void session_destroy_metronomes(Session *session);
void click_track_mix_metronome(ClickTrack *tt, float *mixdown_buf, int32_t mixdown_buf_len, int32_t tl_start_pos_sframes, int32_t tl_end_pos_sframes, float step, int channel);
bool click_track_triage_click(uint8_t button, ClickTrack *t);


void click_track_fprint(FILE *f, ClickTrack *tt);
void click_segment_at_cursor_fprint(FILE *f, Timeline *tl);

ClickSegment *click_track_add_segment(ClickTrack *t, int32_t start_pos, int16_t num_measures, float bpm, uint8_t num_beats, uint8_t *subdiv_lens);

/* Required in MIDI file reads */
ClickSegment *click_track_cut_at(ClickTrack *tt, int32_t at);

#endif
