/*****************************************************************************************************************
  Jackdaw | https://jackdaw-audio.net/ | a free, keyboard-focused DAW | built on SDL (https://libsdl.org/)
******************************************************************************************************************

  Copyright (C) 2023-2026 Charlie Volow
  
  Jackdaw is licensed under the GNU General Public License.

*****************************************************************************************************************/


/*****************************************************************************************************************
    session.h

    * dumping ground for "global" program state
    * contains a single active Project
    * session_get() must be called by all functions that access or modify the global state
    * (successor to global Project *proj, deprecated after v0.6.0)
 *****************************************************************************************************************/

#ifndef JDAW_SESSION_H
#define JDAW_SESSION_H

#include "audio_connection.h"
#include "clipref.h"
#include "loading.h"
#include "midi_io.h"
#include "panel.h"
#include "project.h"
#include "schedule.h"
#include "status.h"
/* #include "synth.h" */
#include "tempo.h"
#include "timeview.h"
#include "transport.h"
#include "user_event.h"

#define MAX_SESSION_AUDIO_CONNS 32
#define MAX_SESSION_AUDIO_DEVICES 32
#define SESSION_MAX_METRONOME_BUFFERS 16
#define MAX_QUEUED_OPS 255
#define MAX_QUEUED_SCHEDULED_FREES 16

#define DRAG_COLOR_PULSE_PHASE_MAX 30

#define MAX_WINDOW_TITLE_LEN 255

struct audio_io {
    
    /* Devices are actual audio devices reported by SDL */
    int num_playback_devices;
    AudioDevice *playback_devices[MAX_SESSION_AUDIO_DEVICES];
    int num_record_devices;
    AudioDevice *record_devices[MAX_SESSION_AUDIO_DEVICES];

    /* Conns are abstractions over devices, accounting for
       special types (e.g. 'Jackdaw out' resampler) and channel
       configuration (e.g. 4-channel interface split between
       2 conns) */
    int num_playback_conns;
    AudioConn *playback_conns[MAX_SESSION_AUDIO_CONNS];
    int num_record_conns;
    AudioConn *record_conns[MAX_SESSION_AUDIO_CONNS];

    /* System default devices as reported by SDL */
    int default_playback_conn_index;
    int default_record_conn_index;

    /* Currently, only one global output set for playback */
    AudioConn *playback_conn;
    
    /* Special conn types, references in the above lists,
     but memory stored here */
    PdConn pd_conn;
    JDAWConn jdaw_conn;
    
};

struct session_gui {
    char timeline_label_str[MAX_NAMELENGTH];
    Textbox *timeline_label;

    struct freq_plot *freq_domain_plot;
    Layout *layout;
    Layout *timeline_lt;
    SDL_Rect *audio_rect;
    SDL_Rect *control_bar_rect;
    SDL_Rect *ruler_rect;
    SDL_Rect *console_column_rect;
    SDL_Rect *hamburger;
    SDL_Rect *bun_patty_bun[3];
    Textbox *source_name_tb;

    Textbox *timecode_tb;
    Textbox *loop_play_lemniscate;

    bool panels_initialized;
    PanelArea *panels;

    SDL_Texture *left_arrow_texture;
    SDL_Texture *right_arrow_texture;

    char window_title[MAX_WINDOW_TITLE_LEN];

    Layout *focus_lt; /* Used by context_menu.c */
};

struct playhead_scroll {
    float playhead_frame_incr;
    bool playhead_do_incr;
};


/* for sample mode */
struct drop_save {
    Clip *clip;
    int32_t in;
    int32_t out;
};


struct status_bar {
    pthread_mutex_t errstr_lock;
    Layout *layout;
    char errstr[MAX_STATUS_STRLEN];
    char callstr[MAX_STATUS_STRLEN];
    char dragstr[MAX_STATUS_STRLEN];
    Textbox *error;
    Textbox *call;
    Textbox *dragstat;
    int stat_timer;
    int call_timer;
    int err_timer;
    bool draw_call;
    bool draw_err;
};

#define MAX_QUEUED_BUFS 64

struct queued_cb {
    EndptCb cb;
    Endpoint *ep;
};

struct queued_user_event {
    EventFn undo_fn;
    EventFn redo_fn;
    EventFn dispose_fn;
    EventFn dispose_forward_fn;
    void *obj1;
    void *obj2;
    Value undo_val1;
    Value undo_val2;
    Value redo_val1;
    Value redo_val2;
    ValType type1;
    ValType type2;
    bool free_obj1;
    bool free_obj2;
};

struct queued_ops {
    Endpoint *ongoing_changes[NUM_JDAW_THREADS][MAX_QUEUED_OPS];
    int num_ongoing_changes[NUM_JDAW_THREADS];

    /* Endpoint callbacks */
    LFQueue queued_callbacks_v2[NUM_JDAW_THREADS][NUM_EP_WRITER_THREADS];

    /* user_event_push can only be called on the Main thread;
     each ep writer thread can queue user events (e.g. when
     an endpoint continuous change is terminated) */
    LFQueue queued_user_events[NUM_JDAW_THREADS];


    /* Basic functions to be scheduled in realtime (approx)
       Used for, e.g., scheduling note-offs from piano roll
     */
    ScheduledFn *main_thread_scheduled[MAX_SCHEDULED_FNS]; 
    int num_scheduled_fns;
};

struct source_mode {    
    _Atomic bool source_mode;
    ClipType src_clip_type;
    void *src_clip;
    _Atomic int32_t src_play_pos_sframes;
    _Atomic int32_t src_in_sframes;
    _Atomic int32_t src_out_sframes;
    /* SharedValue src_play_speed; */
    SharedFloat src_play_speed;
    /* float src_play_speed; */

    TimeView timeview;

    struct drop_save saved_drops[5];
    uint8_t num_dropped;
};

struct playback {
    float play_speed;
    Endpoint play_speed_ep;
    _Atomic bool loop_play;
    bool dragging;
    _Atomic bool recording;
    bool new_cliprefs_repositioned;
    _Atomic bool playing;
    _Atomic bool lock_view_to_playhead;
    float output_vol;
    Endpoint output_vol_ep;

    LFQueue instrument_monitor_lfqueue;
    float instrument_monitor_latency_raw;
    Endpoint instrument_monitor_latency_ep;

    LFQueue playback_lfqueue;
};

/* struct audio_settings { */
/*     uint8_t channels; */
/*     uint32_t sample_rate; //samples per second */
/*     SDL_AudioFormat fmt; */
/*     uint16_t chunk_size_sframes; //sample_frames */
/*     uint16_t fourier_len_sframes; */
/* }; */

struct system {
    int cores;
};

struct scheduled_free {
    void *obj;    
    enum jdaw_thread threads[NUM_JDAW_THREADS];
    uint32_t epochs[NUM_JDAW_THREADS];
    int num_thread_epochs;
    void (*destroy_fn)(void *);
};

struct threading {
    LFQueue queued_scheduled_frees[NUM_JDAW_THREADS];
    struct scheduled_free *sfs;
    int sfs_alloc_len;
    int sfs_len;
};

/* All persistent "global" data not related to a Project or Window */
typedef struct session {
    struct system sys;
    struct audio_io audio_io;
    struct midi_io midi_io;
    struct threading threading;
    /* pthread_t main_thread; */
    /* pthread_t dsp_thread; */
    /* pthread_t playback_thread; */
    UserEventHistory history;
    struct playhead_scroll playhead_scroll;
    int quit_count;
    MetronomeBuffer metronome_buffers[SESSION_MAX_METRONOME_BUFFERS];
    int num_metronome_buffers;
    /* Metronome metronomes[SESSION_NUM_METRONOMES]; */
    struct status_bar status_bar;
    LoadingScreen loading_screen;
    Animation *animations;
    struct api_server server;
    struct queued_ops queued_ops;
    _Atomic bool midi_qwerty; // if true, midi qwerty mode is active (local state in midi_qwerty.c)
    _Atomic bool piano_roll; // if true, piano roll visible (local state in piano_roll.c)
    bool do_tests;
    Draggable dragged_component;
    _Atomic bool dragging;
    int drag_color_pulse_phase;
    double drag_color_pulse_prop;
    struct source_mode source_mode;
    Automation *automation_recording;
    struct session_gui gui;
    struct playback playback;

    bool proj_initialized;
    Project *proj_reading;
    Project proj;
    char proj_path[PATH_MAX];
    bool proj_path_set;
    bool proj_title_reset;
    
    bool init_complete; /* set in main before entering main loop */
} Session;


Session *session_create();
Session *session_get();
void session_destroy();
void session_set_proj(Session *session, Project *new_proj);
uint32_t session_get_sample_rate();
void session_queue_audio(int channels, float *c1, float *c2, int32_t len, int32_t delay, bool free_when_done);

/* Call when de-initing project */
void session_clear_all_queues();

bool session_proj_has_unsaved_changes();
void session_set_proj_save_point();

void session_reset_window_title(bool unsaved_changes);
void session_check_reset_window_title();
void session_set_proj_path(const char *path);

void session_set_proj_name(const char *name);


/* Thread-safe.
   copies data from args */
void session_schedule_free(
    void *obj_to_free,
    const enum jdaw_thread *const threads,
    const int num_threads,
    void (*destroy_fn)(void *));


/* Same as session_schedule_free, but pass thread epochs explicitly */
void session_schedule_free_with_epochs(
    void *obj_to_free,
    const enum jdaw_thread *const threads,
    const uint32_t *const epochs,
    const int num_thread_epochs,
    void (*destroy_fn)(void *));


/* Ok */
void session_do_scheduled_frees();

#endif
