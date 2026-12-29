/*****************************************************************************************************************
  Jackdaw | https://jackdaw-audio.net/ | a free, keyboard-focused DAW | built on SDL (https://libsdl.org/)
******************************************************************************************************************

  Copyright (C) 2023-2026 Charlie Volow
  
  Jackdaw is licensed under the GNU General Public License.

*****************************************************************************************************************/

#include "assets.h"
#include "audio_connection.h"
#include "color.h"
#include "consts.h"
#include "endpoint.h"
#include "endpoint_callbacks.h"
#include "init_panels.h"
#include "label.h"
#include "layout.h"
#include "layout_xml.h"
#include "log.h"
#include "instrument_monitor.h"
#include "session.h"
#include "session_endpoint_ops.h"
#include "spsc_lfqueue.h"
#include "thread_safety.h"
#include "timeline.h"
#include "transport.h"
#include "user_event.h"
/* #include "window.h" */

#define STATUS_BAR_H (14 * main_win->dpi_scale_factor)
#define STATUS_BAR_H_PAD (10 * main_win->dpi_scale_factor);

static Session *session = NULL;
extern Window *main_win;

extern struct colors colors;

Session *session_get()
{
    return session;
}

static void session_init_hamburger(Session *session);
static void session_init_status_bar(Session *session);
static void session_init_source_mode(Session *session);

void latency_from_raw(float raw,int *x_lfqueue_len, float *x_ms) {
    int chunk_len = session->proj_initialized ?
        session->proj.chunk_size_sframes :
        DEFAULT_AUDIO_CHUNK_LEN_SFRAMES;
    int sample_rate = session_get_sample_rate();
    
    float ms_approx = INSTRUMENT_MIN_LATENCY_MS +
        (INSTRUMENT_MAX_LATENCY_MS - INSTRUMENT_MIN_LATENCY_MS)
        * powf(raw, INSTRUMENT_LATENCY_CURVATURE);
    float chunk_ms = 1000.0f * ((float)chunk_len / sample_rate);
    float chunks_approx = ms_approx / chunk_ms;
    float chunks_actual = round(chunks_approx);
    float ms_actual = chunks_actual * chunk_ms;
    /* fprintf(stderr, "\nMS approx: %f\nChunk ms: %f\nchunks_approx: %f\nchunks_actual: %f\nms_actual %f\n", */
    /*         ms_approx, chunk_ms, chunks_approx, chunks_actual, ms_actual); */
    if (x_ms)
        *x_ms = ms_actual;
    if (x_lfqueue_len)
        *x_lfqueue_len = 2 * chunks_actual * chunk_len;
}

static float latency_raw_from_ms(float ms)
{
    float curved = (ms - INSTRUMENT_MIN_LATENCY_MS) / (INSTRUMENT_MAX_LATENCY_MS - INSTRUMENT_MIN_LATENCY_MS);
    return powf(curved, 1.0f / INSTRUMENT_LATENCY_CURVATURE);
}

static void instrument_monitor_latency_labelfn(char *dst, size_t dstsize, Value val, ValType t)
{
    float f = val.float_v;
    float ms;
    latency_from_raw(f, NULL, &ms);
    label_msec(dst, dstsize, (Value){.float_v = ms}, t);
}
    

static void instrument_monitor_latency_cb(Endpoint *ep)
{
    float raw = endpoint_read(ep, NULL).float_v;
    int lfqueue_len;
    float ms;
    latency_from_raw(raw, &lfqueue_len, &ms);
    Session *session = session_get();
    lfqueue_set_len(&session->playback.instrument_monitor_lfqueue, lfqueue_len);
}

Session *session_create()
{
    session = calloc(1, sizeof(Session));

    session->sys.cores = SDL_GetCPUCount();
    log_tmp(LOG_INFO, "System has %d cores\n", session->sys.cores);
    
    window_set_layout(main_win, layout_create_from_window(main_win));
    layout_read_xml_to_lt(main_win->layout, MAIN_LT_PATH);

    session->gui.layout = main_win->layout;
    session->gui.timeline_lt = layout_get_child_by_name_recursive(session->gui.layout, "timeline");
    session->gui.audio_rect = &(layout_get_child_by_name_recursive(session->gui.layout, "audio_rect")->rect);
    session->gui.console_column_rect = &(layout_get_child_by_name_recursive(session->gui.layout, "console_column")->rect);

    Layout *control_bar_layout = layout_get_child_by_name_recursive(session->gui.layout, "control_bar");

    static const SDL_Color timeline_label_txt_color = {0, 200, 100, 255};
    /* sessionect_init_quickref(session, control_bar_layout); */
    session->gui.control_bar_rect = &control_bar_layout->rect;
    session->gui.ruler_rect = &(layout_get_child_by_name_recursive(session->gui.timeline_lt, "ruler")->rect);
    Layout *timeline_label_lt = layout_get_child_by_name_recursive(session->gui.layout, "timeline_label");
    /* strcpy(session->gui.timeline_label_str, "Timeline 1: \"Main\""); */
    session->gui.timeline_label = textbox_create_from_str(
	session->gui.timeline_label_str,
	timeline_label_lt,
	main_win->bold_font,
	12,
	main_win
	);
    /* session->gui.timecode_tb = textbox_create_from_str( */
    /* 	NULL, */
    /* 	tc_lt, */
    /* 	main_win->mono_bold_font, */
    /* 	16, */
    /* 	main_win); */

    textbox_set_text_color(session->gui.timeline_label, &timeline_label_txt_color);
    textbox_set_background_color(session->gui.timeline_label, &colors.clear);
    textbox_set_align(session->gui.timeline_label, CENTER_LEFT);

    session->gui.right_arrow_texture = txt_create_texture("→", colors.white, main_win->mono_bold_font, 12, NULL, NULL);
    session->gui.left_arrow_texture = txt_create_texture("←", colors.white, main_win->mono_bold_font, 12, NULL, NULL);

    session_init_source_mode(session);
    session_init_audio_conns(session);
    session_init_midi(session);
    session_init_metronomes(session);
    
    /* Init panels after proj initialized ! */
    /* session_init_panels(session); */

    session_init_hamburger(session);

    /* int err; */

    /* if ((err = pthread_mutex_init(&session->queued_ops.queued_audio_buf_lock, NULL)) != 0) { */
    /*     fprintf(stderr, "Error initializing queued audio buf mutex: %s\n", strerror(err)); */
    /*     exit(1); */
    /* } */

    /* Initialize endpoint-related lfqueues */
    for (enum jdaw_thread t=0; t<NUM_JDAW_THREADS; t++) {
        for (enum jdaw_thread w=0; w<NUM_EP_WRITER_THREADS; w++) {
            int ret = lfqueue_init(
                &session->queued_ops.queued_callbacks_v2[t][w],
                sizeof(struct queued_cb),
                MAX_CBS_PER_QUEUE);
            if (ret <= 0) {
                log_tmp(LOG_ERROR, "Error initializing endpoint callback lfqueue\n");
            }
        }
    }

    /* Initialize queued user events */
    for (enum jdaw_thread t=0; t<NUM_JDAW_THREADS; t++) {
        int ret = lfqueue_init(
            &session->queued_ops.queued_user_events[t],
            sizeof(struct queued_user_event),
            MAX_CBS_PER_QUEUE);
        if (ret <= 0) {
            log_tmp(LOG_ERROR, "Error initializing user event lfqueue\n");
        }
    }

    /* Initialize "threading" */
    for (int t=0; t<NUM_JDAW_THREADS; t++) {
        lfqueue_init(
            &session->threading.queued_scheduled_frees[t],
            sizeof(struct scheduled_free),
            MAX_QUEUED_SCHEDULED_FREES);
    }
    session->threading.sfs_alloc_len = 8;
    session->threading.sfs = malloc(8 * sizeof(struct scheduled_free));

    /* Endpoints */
    endpoint_init(
	&session->playback.play_speed_ep,
	&session->playback.play_speed,
	JDAW_FLOAT,
	"play_speed",
	"Play speed",
	JDAW_THREAD_MAIN,
	play_speed_gui_cb, NULL, NULL,
	NULL, NULL, NULL, NULL);
    
    api_endpoint_register(&session->playback.play_speed_ep, &session->server.api_root);

    session->playback.output_vol = 1.0f;
    endpoint_init(
	&session->playback.output_vol_ep,
	&session->playback.output_vol,
	JDAW_FLOAT,
	"output_vol",
	"Output vol",
	JDAW_THREAD_PLAYBACK,
	component_gui_cb, NULL, NULL, /* page el args initialized in panel */
	NULL, NULL, NULL, NULL);
    endpoint_set_allowed_range(&session->playback.output_vol_ep, (Value){.float_v = 0.0f}, (Value){.float_v = 1.0f});
    endpoint_set_default_value(&session->playback.output_vol_ep, (Value){.float_v = 1.0f});
    endpoint_set_label_fn(&session->playback.output_vol_ep, label_amp_to_dbstr);
    api_endpoint_register(&session->playback.output_vol_ep, &session->server.api_root);
    session_init_status_bar(session);

    int lfqueue_len;
    latency_from_raw(1.0, &lfqueue_len, NULL);
    lfqueue_init(&session->playback.instrument_monitor_lfqueue, sizeof(float), lfqueue_len);
    
    lfqueue_len = session->proj_initialized ?
        2 * session->proj.fourier_len_sframes * RING_BUF_LEN_FFT_CHUNKS
        : 2 * DEFAULT_FOURIER_LEN_SFRAMES * RING_BUF_LEN_FFT_CHUNKS;
    lfqueue_init(&session->playback.playback_lfqueue, sizeof(float), lfqueue_len);

    endpoint_init(
        &session->playback.instrument_monitor_latency_ep,
        &session->playback.instrument_monitor_latency_raw,
        JDAW_FLOAT,
        "instrument_monitor_latency",
        "Instrument monitor latency",
        JDAW_THREAD_MAIN,
        component_gui_cb, NULL, NULL,
        NULL, NULL, NULL, NULL);
    endpoint_set_allowed_range(
        &session->playback.instrument_monitor_latency_ep,
        (Value){.float_v = 0.0f},
        (Value){.float_v = 1.0f});
    endpoint_set_default_value(
        &session->playback.instrument_monitor_latency_ep,
        (Value){.float_v = latency_raw_from_ms(INSTRUMENT_LATENCY_DEFAULT_MS)});
    endpoint_register_callback(
        &session->playback.instrument_monitor_latency_ep,
        JDAW_THREAD_MAIN,
        instrument_monitor_latency_cb);
    endpoint_set_label_fn(
        &session->playback.instrument_monitor_latency_ep,
        instrument_monitor_latency_labelfn);
    endpoint_write_default(&session->playback.instrument_monitor_latency_ep);
    return session;
}

static void session_init_source_mode(Session *session)
{
    session->source_mode.timeview.play_pos = &session->source_mode.src_play_pos_sframes;
    session->source_mode.timeview.in_mark = &session->source_mode.src_in_sframes;
    session->source_mode.timeview.out_mark = &session->source_mode.src_out_sframes;
}

static void session_init_hamburger(Session *session)
{
    Layout *hamburger_lt = layout_get_child_by_name_recursive(session->gui.layout, "hamburger");

    session->gui.hamburger = &hamburger_lt->rect;
    session->gui.bun_patty_bun[0] = &hamburger_lt->children[0]->children[0]->rect;
    session->gui.bun_patty_bun[1] = &hamburger_lt->children[1]->children[0]->rect;
    session->gui.bun_patty_bun[2] = &hamburger_lt->children[2]->children[0]->rect;
}


static void session_init_status_bar(Session *session)
{

    pthread_mutex_init(&session->status_bar.errstr_lock, NULL);
    Layout *status_bar_lt = layout_get_child_by_name_recursive(session->gui.layout, "status_bar");
    Layout *draglt = layout_add_child(status_bar_lt);
    Layout *calllt = layout_add_child(status_bar_lt);
    Layout *errlt = layout_add_child(status_bar_lt);
    session->status_bar.layout = status_bar_lt;

    draglt->h.type = SCALE;
    draglt->h.value = 1.0f;
    draglt->y.value = 0.0f;
    draglt->x.type = REL;
    draglt->x.value = STATUS_BAR_H_PAD;
    draglt->w.value = 0.0f;

    calllt->h.type = SCALE;
    calllt->h.value = 1.0f;
    calllt->y.value = 0.0f;
    calllt->x.type = STACK;
    calllt->x.value = STATUS_BAR_H_PAD;
    calllt->w.value = 500.0f;


    errlt->h.type = SCALE;
    errlt->h.value = 1.0f;
    errlt->y.value = 0.0f;
    errlt->x.type = REVREL;
    errlt->x.value = STATUS_BAR_H_PAD;
    errlt->w.value = 500.0f;

    session->status_bar.call = textbox_create_from_str(session->status_bar.callstr, calllt, main_win->mono_bold_font, 14, main_win);
    textbox_set_trunc(session->status_bar.call, false);
    textbox_set_text_color(session->status_bar.call, &colors.light_grey);
    textbox_set_background_color(session->status_bar.call, &colors.control_bar_bckgrnd);
    textbox_set_align(session->status_bar.call, CENTER_LEFT);

    session->status_bar.dragstat = textbox_create_from_str(session->status_bar.dragstr, draglt, main_win->mono_bold_font, 14, main_win);
    textbox_set_trunc(session->status_bar.dragstat, false);
    textbox_set_text_color(session->status_bar.dragstat, &colors.green);
    textbox_set_background_color(session->status_bar.dragstat, &colors.control_bar_bckgrnd);
    textbox_set_align(session->status_bar.dragstat, CENTER_LEFT);
    
    session->status_bar.error = textbox_create_from_str(session->status_bar.errstr, errlt, main_win->mono_bold_font, 14, main_win);
    textbox_set_trunc(session->status_bar.error, false);
    textbox_set_text_color(session->status_bar.error, &colors.red);
    textbox_set_background_color(session->status_bar.error, &colors.control_bar_bckgrnd);
    textbox_set_align(session->status_bar.error, CENTER_LEFT);
    /* textbox_size_to_fit(session->status_bar.call, 0, 0); */
    /* textbox_size_to_fit(session->status_bar.error, 0, 0); */
    textbox_reset_full(session->status_bar.error);
    textbox_reset_full(session->status_bar.dragstat);
    textbox_reset_full(session->status_bar.call);

}

static void session_deinit_status_bar(Session *session)
{
    pthread_mutex_destroy(&session->status_bar.errstr_lock);
    if (session->status_bar.call) textbox_destroy(session->status_bar.call);
    if (session->status_bar.dragstat) textbox_destroy(session->status_bar.dragstat);
    if (session->status_bar.error) textbox_destroy(session->status_bar.error);

}

void session_destroy()
{
    if (!session) {
	fprintf(stderr, "Error: no session to destroy\n");
	return;
    }
    user_event_history_clear(&session->history);
    window_clear_higher_modes(main_win, MODE_GLOBAL);
    if (session->playback.recording) {
	transport_stop_recording();
    } else {
	transport_stop_playback();
    }

    /* api_quit(proj); */

    for (int i=0; i<session->audio_io.num_record_conns; i++) {
	audioconn_destroy(session->audio_io.record_conns[i]);
    }
    for (int i=0; i<session->audio_io.num_playback_conns; i++) {
	audioconn_destroy(session->audio_io.playback_conns[i]);
    }
    for (int i=0; i<session->audio_io.num_record_devices; i++) {
	audio_device_destroy(session->audio_io.record_devices[i]);
    }
    for (int i=0; i<session->audio_io.num_playback_devices; i++) {
	audio_device_destroy(session->audio_io.playback_devices[i]);
    }    


    textbox_destroy(session->gui.timeline_label);
    textbox_destroy(session->gui.timecode_tb);
    textbox_destroy(session->gui.loop_play_lemniscate);

    SDL_DestroyTexture(session->gui.right_arrow_texture);
    SDL_DestroyTexture(session->gui.left_arrow_texture);
    
    session_deinit_panels(session);
    session_deinit_status_bar(session);

    session_destroy_animations(session);
    session_destroy_metronomes(session);
    session_loading_screen_deinit();
    session_deinit_midi(session);

    /* user_event_history_clear(&session->history); */
    if (session->proj_initialized) {
	project_deinit(&session->proj);
    }

    /* Free queued callback lfqueues */
    for (enum jdaw_thread t=0; t<NUM_JDAW_THREADS; t++) {
        for (enum jdaw_thread w=0; w<NUM_EP_WRITER_THREADS; w++) {
            lfqueue_deinit(&session->queued_ops.queued_callbacks_v2[t][w]);
        }
    }

    /* Free queued user events lfqueues */
    for (enum jdaw_thread t = 0; t < NUM_JDAW_THREADS; t++) {
        lfqueue_deinit(&session->queued_ops.queued_user_events[t]);
    }

    /* Free audio playback lfqueue */
    lfqueue_deinit(&session->playback.playback_lfqueue);

    /* Free instrument monitor lfqueue */
    lfqueue_deinit(&session->playback.instrument_monitor_lfqueue);

    /* Deinit 'threading' */
    for (int t=0; t<NUM_JDAW_THREADS; t++) {
        lfqueue_deinit(&session->threading.queued_scheduled_frees[t]);
    }
    free(session->threading.sfs);


    free(session);
    session = NULL;

}

void session_set_proj(Session *session, Project *new_proj)
{
    if (session->playback.recording) {
	transport_stop_recording();
    } else {
	transport_stop_playback();
    }
    bool reopen_playback_conn;
    if (session->audio_io.playback_conn->open) {
	audioconn_close(session->audio_io.playback_conn);
	reopen_playback_conn = true;
    }

    if (session->midi_io.monitoring) {
        instrument_monitor_stop();
    }

    session_clear_all_queues();
    
    /* Call must occur before de-init project */
    user_event_history_clear(&session->history);
    
    project_deinit(&session->proj);
    session_deinit_panels(session);
    memcpy(&session->proj, new_proj, sizeof(Project));
    for (int i=0; i<session->proj.num_timelines; i++) {
	Timeline *tl = session->proj.timelines[i];
	tl->proj = &session->proj;
	for (int i=0; i<tl->num_tracks; i++) {
	    tl->tracks[i]->effect_chain.proj = &session->proj;
	    if (tl->tracks[i]->synth) {
		tl->tracks[i]->synth->effect_chain.proj = &session->proj;
	    }
	}
    }
    session_init_panels(session);
    layout_force_reset(session->gui.layout);
    timeline_switch(0);
    timeline_play_speed_set(0.0);
    timeline_reset_full(session->proj.timelines[0]);
    if (reopen_playback_conn) {
	audioconn_open(session, session->audio_io.playback_conn);
    }
    session_set_proj_save_point();
    
}

uint32_t session_get_sample_rate()
{
    if (!session) {
	log_tmp(LOG_WARN, "Do not call session_get_sample_rate() before session initialized\n");
	return 96000;
    }
    uint32_t ret;
    if (session->proj_reading) {
	ret =  session->proj_reading->sample_rate;
    } else if (session->proj_initialized) {
	ret = session->proj.sample_rate;
    } else {
	#ifdef TESTBUILD
	fprintf(stderr, "ERROR: falling back to default sample rate\n");
	breakfn();
	#endif
	ret = DEFAULT_SAMPLE_RATE;
    }
    if (ret <= 0) {
	fprintf(stderr, "ERROR: sample rate is %d\n", ret);
	breakfn();
    }
    return ret;
}

/* Call from any thread to queue audio data for immediate or delayed playback */
DEPRECATED void session_queue_audio(int channels, float *c1, float *c2, int32_t len, int32_t delay, bool free_when_done)
{
/*     int err; */
/*     if ((err = pthread_mutex_lock(&session->queued_ops.queued_audio_buf_lock)) != 0) { */
/* 	fprintf(stderr, "Error locking queued audio buf lock (in session_queue_audio): %s\n", strerror(err)); */
/*     } */

/*     Session *session = session_get(); */
/*     if (session->queued_ops.num_queued_audio_bufs == MAX_QUEUED_BUFS) goto unlock_and_exit; */
    
/*     QueuedBuf *qb = session->queued_ops.queued_audio_bufs + session->queued_ops.num_queued_audio_bufs; */
/*     qb->channels = channels; */
/*     qb->buf[0] = c1; */
/*     qb->buf[1] = c2; */
/*     qb->len_sframes = len; */
/*     qb->play_index = 0; */
/*     qb->play_after_sframes = delay; */
/*     qb->free_when_done = free_when_done; */
/*     session->queued_ops.num_queued_audio_bufs++; */
/*     if (!session->audio_io.playback_conn->playing) { */
/* 	audioconn_start_playback(session->audio_io.playback_conn); */
/*     } */
/* unlock_and_exit: */
/*     if ((err = pthread_mutex_unlock(&session->queued_ops.queued_audio_buf_lock)) != 0) { */
/* 	fprintf(stderr, "Error unlocking queued audio buf lock (in session_queue_audio): %s\n", strerror(err)); */
/*     } */

}

/* #define check_queued_ops_lock(name) \ */
/*     if ((err = pthread_mutex_lock(&session->queued_ops.name))) {	\ */
/* 	fprintf(stderr, "Error locking " #name " (in session_clear_all_queues)\n");\ */
/*     } \ */

/* #define check_queued_ops_unlock(name) \ */
/*     if ((err = pthread_mutex_unlock(&session->queued_ops.name))) {	\ */
/* 	fprintf(stderr, "Error locking " #name " (in session_clear_all_queues)\n");\ */
/*     } \ */


void session_clear_all_queues()
{
    /* Clear audio bufs */
    /* int err; */
    /* check_queued_ops_lock(queued_audio_buf_lock); */
    /* for (int i=0; i<session->queued_ops.num_queued_audio_bufs; i++) { */
    /*     QueuedBuf *qb = session->queued_ops.queued_audio_bufs + i; */
    /*     if (qb->free_when_done) { */
    /*         free(qb->buf[0]); */
    /*         if (qb->channels > 1) free(qb->buf[1]); */
    /*     } */
    /* } */
    /* session->queued_ops.num_queued_audio_bufs = 0; */
    /* check_queued_ops_unlock(queued_audio_buf_lock); */


    session_clear_all_queued_callbacks();
    session_clear_all_ongoing_changes();
}

bool session_proj_has_unsaved_changes()
{
    return user_event_proj_has_unsaved_changes(&session->history);
}

void session_set_proj_save_point()
{
    user_event_proj_save_checkpoint(&session->history);
}

void session_reset_window_title(bool unsaved_changes)
{
    snprintf(session->gui.window_title, MAX_WINDOW_TITLE_LEN, "Jackdaw    |    %s    %s", session->proj.name, unsaved_changes ? "|    * unsaved changes * ":"");
    SDL_SetWindowTitle(main_win->win, session->gui.window_title);    
}

void session_check_reset_window_title()
{
    static bool title_uninit = true;
    static bool unsaved_changes = false;
    bool new_unsaved_changes = session_proj_has_unsaved_changes();
    if (session->proj_title_reset || title_uninit || new_unsaved_changes != unsaved_changes) {
        unsaved_changes = new_unsaved_changes;
        session_reset_window_title(unsaved_changes);
        /* snprintf(session->gui.window_title, MAX_WINDOW_TITLE_LEN, "Jackdaw    |    %s    %s", session->proj.name, unsaved_changes ? "|    * unsaved changes * ":""); */
        /* SDL_SetWindowTitle(main_win->win, session->gui.window_title); */
        title_uninit = false;
        session->proj_title_reset = false;
    }   
}

void session_set_proj_path(const char *path)
{
    snprintf(session->proj_path, PATH_MAX, "%s", path);
    session->proj_path_set = true;
}

void session_set_proj_name(const char *name)
{
    snprintf(session->proj.name, MAX_NAMELENGTH, "%s", name);
    session->proj_title_reset = true;
    session_check_reset_window_title();
}

/* copy data from args */
void session_schedule_free_with_epochs(
    void *obj_to_free,
    const enum jdaw_thread *const threads,
    const uint32_t *const epochs,
    const int num_thread_epochs,
    void (*destroy_fn)(void *))
{
    /* Outside of main thread, queue for main thread */
    if (!on_thread(JDAW_THREAD_MAIN)) {
        struct scheduled_free oe;
        oe.obj = obj_to_free;
        memcpy(&oe.threads, threads, num_thread_epochs * sizeof(enum jdaw_thread));
        memcpy(&oe.epochs, epochs, num_thread_epochs * sizeof(enum jdaw_thread));
        oe.num_thread_epochs = num_thread_epochs;
        oe.destroy_fn = destroy_fn;
        int ret = lfqueue_try_enqueue(&session->threading.queued_scheduled_frees[current_thread()], &oe, 1);
        if (ret != LFQUEUE_SUCCESS) {
            log_tmp(LOG_ERROR, "Unable to enqueue scheduled free: %s\n", lfqueue_get_errstr(ret));
        }
        return;            
    }

    /* On main: add to list */
    if (session->threading.sfs_len == session->threading.sfs_alloc_len) {
        session->threading.sfs_alloc_len *= 2;
        session->threading.sfs = realloc(session->threading.sfs, session->threading.sfs_alloc_len * sizeof(struct scheduled_free));
    }
    struct scheduled_free *sf = session->threading.sfs + session->threading.sfs_len;
    sf->obj = obj_to_free;
    memcpy(&sf->threads, threads, num_thread_epochs * sizeof(enum jdaw_thread));
    memcpy(&sf->epochs, epochs, num_thread_epochs * sizeof(uint32_t));
    sf->num_thread_epochs = num_thread_epochs;
    sf->destroy_fn = destroy_fn;
    session->threading.sfs_len++;
}

void session_schedule_free(
    void *obj_to_free,
    const enum jdaw_thread *const threads,
    const int num_threads,
    void (*destroy_fn)(void *))
{
    uint32_t epochs[num_threads];
    for (int i=0; i<num_threads; i++) {
        epochs[i] = thread_epoch(threads[i]);
    }
    session_schedule_free_with_epochs(obj_to_free, threads, epochs, num_threads, destroy_fn);
}


void session_do_scheduled_frees()
{
    MAIN_THREAD_ONLY(session_do_scheduled_free);

    /* Dequeue sfs from other threads and add them to main thread's list */
    struct scheduled_free dequeued_sfs[MAX_QUEUED_SCHEDULED_FREES * NUM_JDAW_THREADS];
    int num_dequeued_sfs = 0;
    for (int t=0; t<NUM_JDAW_THREADS; t++) {
        while (lfqueue_try_dequeue(
                   &session->threading.queued_scheduled_frees[t],
                   dequeued_sfs + num_dequeued_sfs,
                   1) == LFQUEUE_SUCCESS) {
            num_dequeued_sfs++;
        }
    }
    while (session->threading.sfs_len + num_dequeued_sfs > session->threading.sfs_alloc_len) {
        session->threading.sfs_alloc_len *= 2;
        session->threading.sfs = realloc(session->threading.sfs, session->threading.sfs_alloc_len * sizeof(struct scheduled_free));
    }
    memcpy(session->threading.sfs + session->threading.sfs_len, dequeued_sfs, num_dequeued_sfs * sizeof(struct scheduled_free));
    session->threading.sfs_len += num_dequeued_sfs;
    

    /* Handle list */
    int num_freed = 0;
    for (int i=0; i<session->threading.sfs_len; i++) {
        struct scheduled_free *sf = session->threading.sfs + i;
        bool conditions_met = true;
        for (int i=0; i<sf->num_thread_epochs; i++) {
            enum jdaw_thread t = sf->threads[i];
            if (!thread_is_active(t)) {
                /* condition met for this thread,
                   regardless of epoch */
                continue;
            }
            uint32_t epoch = sf->epochs[i];
            if (thread_epoch(t) <= epoch) {
                conditions_met = false;
                break;
            }
        }
        if (conditions_met) {
            /* value of 'i' records the fact that this was done */
            if (sf->destroy_fn) {
                sf->destroy_fn(sf->obj);
            } else {
                free(sf->obj);
            }
            num_freed++;
        } else {
            break;
            /* save rest for later */
        }
    }
    if (num_freed > 0) {
        memmove(
            session->threading.sfs,
            session->threading.sfs + num_freed,
            (session->threading.sfs_len - num_freed) * sizeof(struct scheduled_free));
        session->threading.sfs_len -= num_freed;
    }            

}

