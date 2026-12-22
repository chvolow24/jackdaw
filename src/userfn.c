#include <stdio.h>
#include <sys/param.h>
#include "SDL_events.h"
#include "atomic.h"
#include "audio_clip.h"
#include "audio_connection.h"
#include "autocompletion.h"
#include "clipref.h"
#include "consts.h"
#include "context_menu.h"
#include "dir.h"
#include "endpoint.h"
#include "function_lookup.h"
#include "grab.h"
#include "input_mode.h"
#include "io.h"
#include "midi_clip.h"
#include "page.h"
#include "route_page.h"
#include "session_endpoint_ops.h"
#include "input.h"
/* #include "loading */
#include "jlily.h"
#include "log.h"
#include "menu.h"
#include "midi_qwerty.h"
#include "modal.h"
#include "panel.h"
#include "piano_roll.h"
#include "project.h"
#include "session.h"
#include "settings.h"
#include "status.h"
#include "synth_page.h"
#include "test.h"
#include "text.h"
#include "textbox.h"
#include "effect_pages.h"
#include "timeview.h"
#include "transport.h"
#include "timeline.h"
#include "userfn.h"
#include "waveform.h"
#include "window.h"


#define MENU_MOVE_BY 40
#define TL_DEFAULT_XSCROLL 60
#define SLOW_PLAYBACK_SPEED 0.2f
#define NO_TRACK_ERRSTR "No track. Add new with C-t"

/* #define ACTIVE_TRACK(timeline) (tl->tracks[tl->track_selector]) */
#define TABVIEW_BLOCK(str)	    \
    if (main_win->active_tabview) { \
	status_set_errstr("Cannot " #str " when tabview active"); \
	return; \
    }

extern Window *main_win;

extern Mode **modes;
extern struct colors colors;

/* extern char DIRPATH_SAVED_PROJ[MAX_PATHLEN]; */
/* extern char DIRPATH_OPEN_FILE[MAX_PATHLEN]; */
/* extern char DIRPATH_EXPORT[MAX_PATHLEN]; */

/* int quickref_button_press_callback(void *self_v, void *target) */
/* { */
/*     /\* Timeline *tl = ACTIVE_TL; *\/ */
/*     Session *session = session_get(); */
/*     Timeline *tl = ACTIVE_TL; */
/*     tl->needs_redraw = true; */
/*     return 0; */
/* } */

/* void jdaw_write_project(const char *path); */

void user_global_menu(void *nullarg)
{
    if (main_win->num_modes <= 0) {
	status_set_errstr("Error: no modes active in user_global_expose_help");
	fprintf(stderr, "Error: no modes active in user_global_expose_help\n");
	return;
    }
    Menu *new = input_create_master_menu();
    window_add_menu(main_win, new);
}

void user_global_context_menu_at_cursor(void *nullarg)
{
    context_at_cursor_create_menu();
}

static int quit_yes_action(void *self, void *xarg)
{
    window_pop_modal(main_win);
    main_win->i_state |= I_STATE_QUIT;
    return 0;
}

void user_modal_dismiss(void *nullarg);
static int quit_no_action(void *self, void *xarg)
{
    Session *session = session_get();    
    session->quit_count = 0;
    /* user_modal_dismiss(NULL); */
    if (main_win->num_modals > 0)
	window_pop_modal(main_win);
    atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);

    return 0;
}

void user_tl_activate_source_mode(void *nullarg);
    
/* Escape a confusing or illegal program state */
void user_global_escape(void *nullarg)
{
    Session *session = session_get();
    if (session->playback.recording) {
	transport_stop_recording();
    } else if (session->source_mode.source_mode) {
	user_tl_activate_source_mode(NULL);
    } else if (main_win->num_modes > 1) {
	window_clear_higher_modes(main_win, MODE_GLOBAL);
	/* window_pop_mode(main_win); */
    } else if (main_win->modes[0] != MODE_TIMELINE) {
	main_win->modes[0] = MODE_TIMELINE;
	main_win->num_modes = 1;
    }
}

void user_global_quit(void *nullarg)
{
    Session *session = session_get();
    if (session->quit_count == 0) {
	Layout *lt = layout_add_child(main_win->layout);
	layout_set_default_dims(lt);
	Modal *m = modal_create(lt);
	modal_add_header(m, "Really quit?", &colors.light_grey, 3);
	modal_add_button(m, "Yes", quit_yes_action);
	modal_add_button(m, "No", quit_no_action);
	m->x->action = quit_no_action;
	modal_reset(m);
	window_push_modal(main_win, m);
    } else if (session->quit_count > 1) {
	quit_yes_action(NULL, NULL);
    }
    session->quit_count++;

    /* exit(0); //TODO: add the i_state to window (or proj?) to quit naturally. */
}

void user_global_undo(void *nullarg)
{
    Session *session = session_get();
    user_event_do_undo(&session->history);
    timeline_reset(ACTIVE_TL, false);
}

void user_global_redo(void *nullarg)
{
    Session *session = session_get();
    user_event_do_redo(&session->history);
    timeline_reset(ACTIVE_TL, false);
}

void user_global_show_output_freq_domain(void *nullarg)
{
    /* proj->show_output_freq_domain = !proj->show_output_freq_domain; */
    Session *session = session_get();
    panel_page_refocus(session->gui.panels, "Output spectrum", 0);
}


static int submit_server_form(void *mod_v, void *target)
{
    int port = atoi((char *)((Modal *)mod_v)->stashed_obj);
    fprintf(stderr, "STARTING SERVER ON PORT: %d\n", port);
    if (api_start_server(port) == 0) {
	window_pop_modal(main_win);
atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);
	return 0;
    } else {
atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);
	status_set_errstr("Unable to start server; port may be in use");
    }
    return 0;
}

txt_int_range_completion(1023, 49152);
void user_global_start_server(void *nullarg)
{

    Layout *mod_lt = layout_add_child(main_win->layout);
    layout_set_default_dims(mod_lt);
    Modal *m = modal_create(mod_lt);
    modal_add_header(m, "Start server", &colors.light_grey, 3);
    modal_add_header(m, "Run a UDP server on port:", &colors.light_grey, 5);
    static char port[6] = {'9', '3', '0', '2'};
    modal_add_textentry(
	m,
	port,
	6,
	txt_integer_validation,
	txt_int_range_completion_1023_49152,
	NULL);
    modal_add_button(m, "Start", submit_server_form);
    m->stashed_obj = port;
    m->submit_form = submit_server_form;
    window_push_modal(main_win, m);
    modal_reset(m);
    /* fprintf(stdout, "about to call move onto\n"); */
    modal_move_onto(m);
}

int path_updir_name(char *pathname);
static int submit_save_as_form(void *mod_v, void *target)
{
    Modal *modal = (Modal *)mod_v;
    char *name;
    char *dirpath;
    ModalEl *el;
    for (uint8_t i=0; i<modal->num_els; i++) {
	switch ((el = modal->els[i])->type) {
	case MODAL_EL_TEXTENTRY:
	    name = ((TextEntry *)el->obj)->tb->text->display_value;
	    break;
	case MODAL_EL_DIRNAV: {
	    DirNav *dn = (DirNav *)el->obj;
	    /* DirPath *dir = (DirPath *)dn->lines->items[dn->current_line]->obj; */
	    dirpath = dn->current_path_tb->text->value_handle;
	    break;
	}
	default:
	    break;
	}
    }
    char buf[255];
    memset(buf, '\0', sizeof(buf));
    strcat(buf, dirpath);
    strcat(buf, "/");
    strcat(buf, name);
    IOFileType t = io_write_file(buf, IO_FILE_PROJ, false, NULL);
    if (t == IO_FILE_PROJ) {
	io_set_default_dir(IO_DIR_PROJ, dirpath);
	window_pop_modal(main_win);
    }
    atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);
    return 0;
}

static int dir_to_tline_filter_save(void *dp_v, void *dn_v)
{
    DirPath *dp = *(DirPath **)dp_v;
    if (strcmp(dp->path, ".") == 0) return 0;
    if (dp->hidden) return 0;
    if (dp->type != DT_DIR) {
	char *dotpos = strrchr(dp->path, '.');
	if (!dotpos) {
	    return 0;
	}
	char *ext = dotpos + 1;
	if (strcmp(ext, "wav") == 0 ||
	    strcmp(ext, "jdaw") == 0 ||
	    strcmp(ext, "WAV") == 0 ||
	    strcmp(ext, "JDAW") == 0) {
	    return 1;
	} else {
	    return 0;
	}

    }
    return 1;
}

static int dir_to_tline_filter_open(void *dp_v, void *dn_v)
{
    DirPath *dp = *(DirPath **)dp_v;
    if (dp->hidden) {
	return 0;
    }

    if (dp->type != DT_DIR) {
	char *dotpos = strrchr(dp->path, '.');
	if (!dotpos) {
	    return 0;
	}
	const char *file_extensions[] =
	    {
		PROJECT_FILE_EXTENSIONS,
		MIDI_FILE_EXTENSIONS,
		SYNTH_FILE_EXTENSIONS,
		AUDIO_FILE_EXTENSIONS
	    };
	int num_extensions = sizeof(file_extensions) / sizeof(char *);
	if (file_extension_in_list(dp->path, file_extensions, num_extensions)) {
	    return 1;
	}
	return 0;
    } else {
	return 1;
    }
    /* else { */
    /* 	if (strcmp(dp->path, ".") == 0) { */
    /* 	    fprintf(stderr, "(fail) dp path: %s\n", dp->path); */
    /* 	    return 1; */
    /* 	} */
    /* } */
    /* return 0; */
    
}

static int file_ext_completion_wav(Text *txt, void *obj)
{
    char *dotpos = strrchr(txt->display_value, '.');
    int retval = 0;
    /* fprintf(stdout, "COMPLETION %s\n", dotpos); */
    if (!dotpos) {
	strcat(txt->display_value, ".wav");
	txt->len = strlen(txt->display_value);
	txt->cursor_end_pos = txt->len;
	txt_reset_drawable(txt);
	retval = 0;
    } else if (strcmp(dotpos, ".wav") != 0 && (strcmp(dotpos, ".WAV") != 0)) {
	retval = 1;
    }
    if (retval == 1) {
	txt->cursor_start_pos = dotpos + 1 - txt->display_value;
	txt->cursor_end_pos = txt->len;
	status_set_errstr("Export file must have \".wav\" extension");
    }
    return retval;
}

static int file_ext_completion_jdaw(Text *txt, void *obj)
{
    char *dotpos = strrchr(txt->display_value, '.');
    int retval = 0;
    /* fprintf(stdout, "COMPLETION %s\n", dotpos); */
    if (!dotpos) {
	strcat(txt->display_value, ".jdaw");
	txt->len = strlen(txt->display_value);
	txt->cursor_end_pos = txt->len;
	txt_reset_drawable(txt);
	retval = 0;
    } else if (strcmp(dotpos, ".jdaw") != 0 && (strcmp(dotpos, ".JDAW") != 0)) {
	retval = 1;
    }
    if (retval == 1) {
	txt->cursor_start_pos = dotpos + 1 - txt->display_value;
	txt->cursor_end_pos = txt->len;
	status_set_errstr("Project file must have \".jdaw\" extension");
    }
    return retval;
}
void user_global_save_as(void *nullarg)
{
    Session *session = session_get();
    Layout *mod_lt = layout_add_child(main_win->layout);
    layout_set_default_dims(mod_lt);
    Modal *save_as = modal_create(mod_lt);
    modal_add_header(save_as, "Save as:", &colors.light_grey, 3);
    modal_add_header(save_as, "Project name:", &colors.light_grey, 5);
    modal_add_textentry(
	save_as,
	session->proj.name,
	MAX_NAMELENGTH,
	txt_name_validation,
	file_ext_completion_jdaw,
	NULL);
    modal_add_p(save_as, "\t\t|\t\t<tab>\tv\t\t|\t\t\tS-<tab>\t^\t\t|\t\tC-<ret>\tSubmit (save as)\t\t|", &colors.light_grey);
    modal_add_header(save_as, "Project location:", &colors.light_grey, 5);
    modal_add_dirnav(save_as, io_get_default_dir(IO_DIR_PROJ), dir_to_tline_filter_save);
    /* modal_add_dirnav(save_as, DIRPATH_SAVED_PROJ, dir_to_tline_filter_save); */
    modal_add_button(save_as, "Save", submit_save_as_form);
    save_as->submit_form = submit_save_as_form;
    window_push_modal(main_win, save_as);
    modal_reset(save_as);
    fprintf(stdout, "about to call move onto\n");
    modal_move_onto(save_as);
}

void user_global_save_project(void *nullarg)
{
    Session *session = session_get();
    if (session->proj_path_set) {
        /* Quick save */
        if (session_proj_has_unsaved_changes()) {
            IOFileType t = io_write_file(session->proj_path, IO_FILE_PROJ, true, NULL);
            if (t == IO_FILE_PROJ) {
                status_set_alertstr("Project saved at %s", session->proj_path);
            } else {
                status_set_errstr("Error saving project at %s", session->proj_path);
            }
        } else {
            status_set_alertstr("Project has no unsaved changes.");
        }
    } else {
        user_global_save_as(NULL);
    }
}

/* static NEW_EVENT_FN(undo_load_wav, "undo load wav") */
/*     ClipRef *cr = (ClipRef *)obj1; */
/*     clipref_delete(cr); */
/* } */

/* static NEW_EVENT_FN(redo_load_wav, "redo load wav") */
/*     ClipRef *cr = (ClipRef *)obj1; */
/*     clipref_undelete(cr); */
/* } */

/* static NEW_EVENT_FN(dispose_forward_load_wav, "") */
/*     ClipRef *cr = (ClipRef *)obj1; */
/*     clipref_destroy_no_displace(cr); */
/* } */

/* void _DEPRECATED_open_file(const char *filepath) */
/* { */
    
/*     Session *session = session_get(); */
/*     Timeline *tl = ACTIVE_TL; */
/*     char *dotpos = strrchr(filepath, '.'); */
/*     if (!dotpos) { */
/* 	status_set_errstr("Cannot open file without a .jdaw or .wav extension"); */
/* 	fprintf(stderr, "Cannot open file without a .jdaw or .wav extension\n"); */
/* 	return; */
/*     } */
/*     const char *audio_file_extensions[] = {AUDIO_FILE_EXTENSIONS}; */
/*     int num_extensions = sizeof(audio_file_extensions) / sizeof(char *); */

    
/*     char *ext = dotpos + 1; */
/*     /\* fprintf(stdout, "ext char : %c\n", *ext); *\/ */
/*     bool activate_synth_preset_tab_on_exit = false; */
/*     if (file_extension_in_list(filepath, audio_file_extensions, num_extensions)) { */
/* 	float *L, *R; */
/* 	int32_t length_sframes = av_open_file(filepath, &L, &R); */
/* 	if (length_sframes == 0) { */
/* 	    return; */
/* 	} */
/* 	Track *track = timeline_selected_track(tl); */
/* 	Clip *clip = clip_create(NULL, track); */
/* 	clip->L = L; */
/* 	clip->R = R; */
/* 	clip->channels = 2; */
/* 	clip->len_sframes = length_sframes; */
/* 	clip_init_or_update_waveform(clip); */
/* 	ClipRef *cr = clipref_create(track, tl->play_pos_sframes, CLIP_AUDIO, clip); */
/* 	timeline_reset(cr->track->tl, true); */

/*     } else if (strcmp("wav", ext) * strcmp("WAV", ext) == 0) { */
/* 	fprintf(stdout, "Wav file selected\n"); */
/* 	if (!tl) return; */
/* 	Track *track = timeline_selected_track(tl); */
/* 	if (!track) { */
/* 	    status_set_errstr("Error: at least one track must exist to load a wav file"); */
/* 	    fprintf(stderr, "Error: at least one track must exist to load a wav file\n"); */
/* 	    return; */
/* 	} */
/* 	ClipRef *cr = wav_load_to_track(track, filepath, tl->play_pos_sframes); */
/* 	if (!cr) { */
/* 	    Timeline *tl = ACTIVE_TL; */
/* atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed); *\/ */
/* 	    window_pop_modal(main_win); */
/* 	    return; */
/* 	} */
/* 	Value nullval = {.int_v = 0}; */
/* 	user_event_push( */
	    
/* 	    undo_load_wav, */
/* 	    redo_load_wav, */
/* 	    NULL, dispose_forward_load_wav, */
/* 	    (void *)cr, NULL, */
/* 	    nullval, nullval, nullval, nullval, */
/* 	    0, 0, false, false); */
	    
	
/*     } else if (strcmp("jdaw", ext) * strcmp("JDAW", ext) * strcmp("bak", ext) == 0) { */
/* 	fprintf(stdout, "Jdaw file selected\n"); */
/* 	if (session->playback.recording) transport_stop_recording(); */
/* 	else if (session->playback.playing) transport_stop_playback(); */
/* 	/\* Wait for playback callback to exit *\/ */
/* 	audioconn_close(session->audio_io.playback_conn); */
/* 	/\* api_quit(); *\/ */
/* 	api_stash_current(); */
/* 	Project new_proj; */
/* 	memset(&new_proj, '\0', sizeof(new_proj)); */
/* 	session->proj_reading = &new_proj; */
/* 	int ret = jdaw_read_file(&new_proj, filepath); */
/* 	if (ret == 0) { */
/* 	    session_set_proj(session, &new_proj); */
/* 	    api_discard_stash(); */
/* 	} else { */
/* 	    status_set_errstr("Error opening jdaw project"); */
/* 	    api_reset_from_stash_and_discard(); */
/* 	} */
/* 	session->proj_reading = NULL; */
/*     } else if (strncmp("mid", ext, 3) * strncmp("MID", ext, 3) == 0) { */
/* 	midi_file_open(filepath, false); */
/*     } else if (strncmp("jsynth", ext, 6) * strncmp("JSYNTH", ext, 6) == 0) { */
/* 	Timeline *tl = ACTIVE_TL; */
/* 	Track *t = timeline_selected_track(tl); */
/* 	if (t) { */
/* 	    if (!t->synth) { */
/* 		t->synth = synth_create(t); */
/* 	    } */
/* 	    synth_read_preset_file(filepath, t->synth); */
/* 	    activate_synth_preset_tab_on_exit = true; */
/* 	    /\* if (!main_win->active_tabview) { *\/ */
/* 	    /\* 	TabView *tv = synth_tabview_create(t); *\/ */
/* 	    /\* 	tabview_activate(tv); *\/ */
/* atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed); *\\/ *\/ */
/* 	    /\* 	timeline_check_set_midi_monitoring(); *\/ */
/* 	    /\* 	tabview_select_tab(tv, 4); *\/ */
/* 	    /\* } *\/ */

/* 	} else { */
/* 	    status_set_errstr("Error: track not selected"); */
/* 	} */
/*     } else { */
/* 	status_set_errstr("File type not supported"); */
/*     } */
/*     char *last_slash_pos = strrchr(filepath, '/'); */
/*     if (last_slash_pos) { */
/* 	*last_slash_pos = '\0'; */
/* 	char *realpath_ret; */
/* 	if (!(realpath_ret = realpath(filepath, NULL))) { */
/* 	    perror("Error in realpath"); */
/* 	} else { */
/* 	    strncpy(DIRPATH_OPEN_FILE, realpath_ret, MAX_PATHLEN); */
/* 	    free(realpath_ret); */
/* 	} */
/*     } */

/*     if (activate_synth_preset_tab_on_exit) { */
/* 	Track *track = timeline_selected_track(tl); */
/* 	TabView *tv = synth_tabview_create(track); */
/* 	tabview_activate(tv, track, track->name); */
/* atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed); *\/ */
/* 	timeline_check_set_midi_monitoring(); */
/* 	/\* tabview_select_tab(tv, 0); *\/ */
/*     } */
/* } */

static void openfile_file_select_action(DirNav *dn, DirPath *dp)
{
    Session *session = session_get();
    IOFileType t = io_open_file(dp->path, IO_FILE_TYPE_UNDETERMINED, timeline_selected_track(ACTIVE_TL), ACTIVE_TL->play_pos_sframes);
    if (IO_FILE_TYPE_OK(t)) {
        window_pop_modal(main_win);
    }
atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);
}

void user_global_open_file(void *nullarg)
{
    Layout *mod_lt = layout_add_child(main_win->layout);
    layout_set_default_dims(mod_lt);
    Modal *openfile = modal_create(mod_lt);
    modal_add_header(openfile, "Open file:", &colors.light_grey, 3);
    /* modal_add_header(openfile, "Project name:", &colors.light_grey, 5); */
    /* modal_add_textentry(openfile, proj->name); */
    /* modal_add_p(openfile, "\t\t\t^\t\tS-p (S-d)\t\t\t\tv\t\tS-n (S-d)", &colors.black); */
    /* modal_add_header(openfile, "Project location:", &colors.light_grey, 5); */
    char *saved_dir = io_get_default_dir(IO_DIR_GENERIC_OPEN);
    ModalEl *dirnav_el = modal_add_dirnav(openfile, saved_dir, dir_to_tline_filter_open);
    DirNav *dn = (DirNav *)dirnav_el->obj;
    dn->file_select_action = openfile_file_select_action;
    /* openfile->submit_form = submit_openfile_form; */
    window_push_modal(main_win, openfile);
    modal_reset(openfile);
}

void user_global_function_lookup(void *nullarg)
{
    function_lookup();
}

/* void user_global_start_or_stop_screenrecording(void *nullarg) */
/* { */
/*     main_win->screenrecording = !main_win->screenrecording; */
/* } */

#ifdef TESTBUILD
void user_global_chaotic_user_test(void *nullarg)
{
    Session *session = session_get(); 
    session->do_tests = true;
}

void toggle_transport_logging();
void user_global_debug_toggle_transport_performance_logging(void *nullarg)
{
    toggle_transport_logging();
}

void user_global_debug_write_main_layout(void *nullarg)
{
    static const char *filename = "DEBUG_MAIN_LT.xml";
    FILE *f = fopen("DEBUG_MAIN_LT.xml", "w");
    layout_write(f, main_win->layout, 0);
    fclose(f);
    fprintf(stderr, "Wrote main window layout to %s\n", filename);
}

void user_global_debug_print_threads_active(void *nullarg)
{
    debug_print_threads_active();
}

#endif

void api_node_print_all_routes(APINode *node);
void user_global_api_print_all_routes(void *nullarg)
{
    Session *session = session_get();
    api_node_print_all_routes(&session->server.api_root);
}

void user_global_dump_logs(void *nullarg)
{
    log_printall();
}

void user_global_enable_synth_parallelism(void *nullarg)
{
    synth_parallelism_enable();
}

void user_global_disable_synth_parallelism(void *nullarg)
{
    synth_parallelism_disable();
}



static void menu_nav_mode_error()
{
    log_tmp(LOG_ERROR, "In mode menu_nav, no menu on main window\n");
    breakfn();
    window_extract_mode(main_win, MODE_MENU_NAV);
    /* window_clear_higher_modes(main_win, MODE_MENU_NAV); */
    /* window_pop_mode(main_win); */
}

void user_menu_nav_next_item(void *nullarg)
{
    Menu *m = window_top_menu(main_win);
    if (!m) {
	menu_nav_mode_error();
	return;
    }
    menu_next(m);
}

void user_menu_nav_prev_item(void *nullarg)
{
    Menu *m = window_top_menu(main_win);
    if (!m) {
	menu_nav_mode_error();
	return;
    }
    menu_prev(m);
}


void user_menu_nav_next_sctn(void *nullarg)
{

}

void user_menu_nav_prev_sctn(void *nullarg)
{

}

void user_menu_nav_column_right(void *nullarg)
{
    Menu *m = window_top_menu(main_win);
    if (!m) {
	menu_nav_mode_error();
	return;
    }
    menu_right(m);
}

void user_menu_nav_column_left(void *nullarg)
{
    Menu *m = window_top_menu(main_win);
    if (!m) {
	menu_nav_mode_error();
	return;
    }
    menu_left(m);
}

void user_menu_nav_choose_item(void *nullarg)
{
    Menu *m = window_top_menu(main_win);
    if (!m) {
	menu_nav_mode_error();
	return;
    }
    menu_enter(m);
}

void user_menu_translate_up(void *nullarg)
{
    Menu *m = window_top_menu(main_win);
    if (!m) {
	fprintf(stderr, "No menu on main window\n");	
	exit(1);
    }
    menu_translate(m, 0, -1 * MENU_MOVE_BY);
    atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);
}

void user_menu_translate_down(void *nullarg)
{
    Menu *m = window_top_menu(main_win);
    if (!m) {
	fprintf(stderr, "No menu on main window\n");	
	exit(1);
    }
    menu_translate(m, 0, MENU_MOVE_BY);
    atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);

}

void user_menu_translate_left(void *nullarg)
{
    Menu *m = window_top_menu(main_win);
    if (!m) {
	fprintf(stderr, "No menu on main window\n");	
	exit(1);
    }
    menu_translate(m, -1 * MENU_MOVE_BY, 0);
    atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);
}

void user_menu_translate_right(void *nullarg)
{
    Menu *m = window_top_menu(main_win);
    if (!m) {
	fprintf(stderr, "No menu on main window\n");	
	exit(1);
    }
    menu_translate(m, MENU_MOVE_BY, 0);
    atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);
}

void user_menu_dismiss(void *nullarg)
{
    window_pop_menu(main_win);
    atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);
    /* window_pop_mode(main_win); */
}

static float playspeed_at_zoom(TimeView *tv, float input)
{
    if (tv->sample_frames_per_pixel < SFPP_THRESHOLD) {
	return input * tv->sample_frames_per_pixel / 100;
    } else {
	return input;
    }    
}

void user_tl_play(void *nullarg)
{
    Session *session = session_get();
    Timeline *tl = ACTIVE_TL;
    if (session->piano_roll && !aldr(&session->playback.playing)) {
	piano_roll_start_moving();
    } else if (session->dragging && !aldr(&session->playback.playing) && timeline_num_grabbed_clips(tl) > 0) {
	timeline_cache_grabbed_clip_positions(tl);
    }
    bool started = false;
    if (endpoint_read(&session->playback.play_speed_ep, NULL).float_v <= 0.0f) {
	/* session->playback.play_speed = 1.0f; */
	timeline_play_speed_set(playspeed_at_zoom(&ACTIVE_TL->timeview, 1.0));
	/* if (ACTIVE_TL->timeview.sample_frames_per_pixel < SFPP_THRESHOLD) { */
	/*     timeline_play_speed_set(ACTIVE_TL->timeview.sample_frames_per_pixel / 100); */
	/* } else { */
	/*     timeline_play_speed_set(1.0); */
	/* } */
    } else if (!started) {
	timeline_play_speed_mult(2.0);
	/* /\* session->playback.play_speed *= 2.0f; *\/ */
	/* status_stat_playspeed(); */
    }

    if (!aldr(&session->playback.playing)) {
	started = true;
	transport_start_playback();
    }
    /* PageEl *el = panel_area_get_el_by_id(session->gui.panels, "panel_quickref_play"); */
    /* Button *btn = (Button *)el->component; */
    /* button_press_color_change( */
    /* 	btn, */
    /* 	&colors.quickref_button_pressed, */
    /* 	&colors.quickref_button_blue, */
    /* 	quickref_button_press_callback, */
    /* 	NULL); */
}

void user_tl_halve_playspeed(void *nullarg)
{
    Session *session = session_get();
    if (aldr(&session->playback.playing)) {
	timeline_play_speed_mult(0.5);
    }    
}

/* void user_tl_halve_playspeed_rewind(void *nullarg) */
/* { */
/*     Session *session = session_get(); */
/*     if (session->playback.playing) { */
/* 	if (session->playback.play_speed < 0.0f) { */
/* 	    timeline_play_speed_adj(0.5); */
/* 	} else { */
/* 	    timeline_play_speed_adj(-0.5); */
/* 	} */
/*     }     */
/* } */

void user_tl_play_pause(void *nullarg)
{
    Session *session = session_get();
    if (aldr(&session->playback.playing)) user_tl_pause(NULL);
    else {
	user_tl_play(NULL);
	timeline_play_speed_set(1.0);
    }
}

void user_tl_pause(void *nullarg)
{
    Session *session = session_get();
    Timeline *tl = ACTIVE_TL;
    if (aldr(&session->playback.playing)) {
        timeline_play_speed_set(0.0);
	transport_stop_playback();
    } else {
	timeline_full_pause(tl);
    }
    /* PageEl *el = panel_area_get_el_by_id(session->gui.panels, "panel_quickref_pause"); */
    /* Button *btn = (Button *)el->component; */
    /* button_press_color_change( */
    /* 	btn, */
    /* 	&colors.quickref_button_pressed, */
    /* 	&colors.quickref_button_blue); */
atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);
    if (session->piano_roll) {
	piano_roll_stop_moving();
    } else if (session->dragging && timeline_num_grabbed_clips(tl) > 0) {
	timeline_push_grabbed_clip_move_event(tl);
    }
}

void user_tl_rewind(void *nullarg)
{
    Session *session = session_get();
    Timeline *tl = ACTIVE_TL;
    if (session->piano_roll && !aldr(&session->playback.playing)) {
	piano_roll_start_moving();
    } else if (session->dragging && !aldr(&session->playback.playing) && timeline_num_grabbed_clips(tl) > 0) {
	timeline_cache_grabbed_clip_positions(tl);
    }
    if (endpoint_read(&session->playback.play_speed_ep, NULL).float_v >= 0.0f) {
	timeline_play_speed_set(playspeed_at_zoom(&ACTIVE_TL->timeview, -1.0));
	/* if (ACTIVE_TL->timeview.sample_frames_per_pixel < SFPP_THRESHOLD) { */
	/*     timeline_play_speed_set(-1 * ACTIVE_TL->timeview.sample_frames_per_pixel / 100); */
	/* } else { */
	/*     timeline_play_speed_set(-1.0); */
	/* } */

	/* timeline_play_speed_set(-1.0); */
	/* session->playback.play_speed = -1.0f; */
	transport_start_playback();
    } else {
	timeline_play_speed_mult(2.0);
	/* session->playback.play_speed *= 2.0f; */
	/* status_stat_playspeed(); */
    }
    /* PageEl *el = panel_area_get_el_by_id(session->gui.panels, "panel_quickref_rewind"); */
    /* Button *btn = (Button *)el->component; */
    /* button_press_color_change( */
    /* 	btn, */
    /* 	&colors.quickref_button_pressed, */
    /* 	&colors.quickref_button_blue); */
}

void user_tl_play_slow(void *nullarg)
{
    Session *session = session_get();
    Timeline *tl = ACTIVE_TL;
    if (session->piano_roll && !aldr(&session->playback.playing)) {
	piano_roll_start_moving();
    } else if (session->dragging && !aldr(&session->playback.playing) && timeline_num_grabbed_clips(tl) > 0) {
	timeline_cache_grabbed_clip_positions(tl);
    }
    timeline_play_speed_set(playspeed_at_zoom(&ACTIVE_TL->timeview, SLOW_PLAYBACK_SPEED));
    /* if (tl->timeview.sample_frames_per_pixel < SFPP_THRESHOLD) { */
    /* 	timeline_play_speed_set(SLOW_PLAYBACK_SPEED * tl->timeview.sample_frames_per_pixel / 50); */
    /* } else { */
    /* 	timeline_play_speed_set(SLOW_PLAYBACK_SPEED); */
    /* } */
    /* session->playback.play_speed = SLOW_PLAYBACK_SPEED; */
    /* status_stat_playspeed(); */
    transport_start_playback();
}

void user_tl_rewind_slow(void *nullarg)
{
    Session *session = session_get();
    Timeline *tl = ACTIVE_TL;
    if (session->piano_roll && !aldr(&session->playback.playing)) {
	piano_roll_start_moving();
    } else if (session->dragging && !aldr(&session->playback.playing) && timeline_num_grabbed_clips(tl) > 0) {
	timeline_cache_grabbed_clip_positions(tl);
    }
    if (tl->timeview.sample_frames_per_pixel < SFPP_THRESHOLD) {
	timeline_play_speed_set(-1 * SLOW_PLAYBACK_SPEED * tl->timeview.sample_frames_per_pixel / 50);
    } else {
	timeline_play_speed_set(-1 * SLOW_PLAYBACK_SPEED);
    }

    /* timeline_play_speed_set(-1 * SLOW_PLAYBACK_SPEED); */
    /* session->playback.play_speed = -1 * SLOW_PLAYBACK_SPEED; */
    /* status_stat_playspeed(); */
    transport_start_playback();
}

static void playhead_incr(float by)
{
    Session *session = session_get();
    if (!session->playhead_scroll.playhead_do_incr) {
	session->playhead_scroll.playhead_do_incr = true;
	session->playhead_scroll.playhead_frame_incr = by;
    }
}

void user_tl_move_playhead_left(void *nullarg)
{
    playhead_incr(-3.0);
}
    

void user_tl_move_playhead_right(void *nullarg)
{
    playhead_incr(3.0);
}

void user_tl_move_playhead_left_slow(void *nullarg)
{
    playhead_incr(-0.2);
}

void user_tl_move_playhead_right_slow(void *nullarg)
{
    playhead_incr(0.2);
}

void user_tl_nudge_left(void *nullarg)
{
    Session *session = session_get();
    Timeline *tl = ACTIVE_TL;
    timeline_set_play_position(tl, tl->play_pos_sframes - 500, true);
}

void user_tl_nudge_right(void *nullarg)
{
    Session *session = session_get();
    Timeline *tl = ACTIVE_TL;
    timeline_set_play_position(tl, tl->play_pos_sframes + 500, true);
}

void user_tl_small_nudge_left(void *nullarg)
{
    Session *session = session_get();
    Timeline *tl = ACTIVE_TL;
    timeline_set_play_position(tl, tl->play_pos_sframes - 100, true);
}

void user_tl_small_nudge_right(void *nullarg)
{
    Session *session = session_get();
    Timeline *tl = ACTIVE_TL;
    timeline_set_play_position(tl, tl->play_pos_sframes + 100, true);
}

void user_tl_one_sample_left(void *nullarg)
{
    Session *session = session_get();
    Timeline *tl = ACTIVE_TL;
    timeline_set_play_position(tl, tl->play_pos_sframes - 1, true);
}

void user_tl_one_sample_right(void *nullarg)
{
    Session *session = session_get();
    Timeline *tl = ACTIVE_TL;
    timeline_set_play_position(tl, tl->play_pos_sframes + 1, true);
}

void user_tl_move_right(void *nullarg)
{
    Session *session = session_get();
    timeline_scroll_horiz(ACTIVE_TL, TL_DEFAULT_XSCROLL);
    /* PageEl *el = panel_area_get_el_by_id(session->gui.panels, "panel_quickref_right"); */
    /* Button *btn = (Button *)el->component; */
    /* button_press_color_change( */
    /* 	btn, */
    /* 	&colors.quickref_button_pressed, */
    /* 	&colors.quickref_button_blue); */
}

void user_tl_move_left(void *nullarg)
{
    Session *session = session_get();
    timeline_scroll_horiz(ACTIVE_TL, TL_DEFAULT_XSCROLL * -1);
}

void user_tl_zoom_in(void *nullarg)
{
    Session *session = session_get();
    timeline_rescale(ACTIVE_TL, 1.2, false);
}

void user_tl_zoom_out(void *nullarg)
{
    Session *session = session_get();
    timeline_rescale(ACTIVE_TL, 0.8, false);
}

static NEW_EVENT_FN(undo_redo_set_mark, "undo/redo set mark")
    _Atomic int32_t *mark = (_Atomic int32_t *)obj1;
    *mark = val1.int32_v;
    atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);
}

/* NEW_EVENT_FN(redo_set_mark) */
/* { */
/*     int32_t *mark = (int32_t *)obj1; */
/*     *mark = val1.int32_v; */
/* } */

void user_tl_set_mark_out(void *tl_opt)
{
    Timeline *tl;
    if (tl_opt) {
        tl = tl_opt;
    } else {
        Session *session = session_get();
        tl = ACTIVE_TL;
    }
    Value old_mark = {.int32_v = tl->out_mark_sframes};
    transport_set_mark(tl, false);
    Value new_mark = {.int32_v = tl->out_mark_sframes};

    user_event_push(
	undo_redo_set_mark,
	undo_redo_set_mark,
	NULL, NULL,
	(void *)&tl->out_mark_sframes,
	(void *)tl,
	old_mark,old_mark,
	new_mark,new_mark,
	0,0,false,false);
}
void user_tl_set_mark_in(void *tl_opt)
{
    Timeline *tl;
    if (tl_opt) {
        tl = tl_opt;
    } else {
        Session *session = session_get();
        tl = ACTIVE_TL;
    }

    Value old_mark = {.int32_v = tl->in_mark_sframes};
    transport_set_mark(tl, true);
    Value new_mark = {.int32_v = tl->in_mark_sframes};

    user_event_push(
	
	undo_redo_set_mark,
	undo_redo_set_mark,
	NULL, NULL,
	(void *)&tl->in_mark_sframes,
	(void *)tl,
	old_mark, old_mark,
	new_mark, new_mark,
	0, 0, false, false);
}

void user_tl_goto_mark_out(void *tl_opt)
{
    Timeline *tl;
    if (tl_opt) {
        tl = tl_opt;
    } else {
        Session *session = session_get();
        tl = ACTIVE_TL;
    }
    transport_goto_mark(tl, false);
}

void user_tl_goto_mark_in(void *tl_opt)
{
    Timeline *tl;
    if (tl_opt) {
        tl = tl_opt;
    } else {
        Session *session = session_get();
        tl = ACTIVE_TL;
    }
    transport_goto_mark(tl, true);
}

void user_tl_goto_zero(void *tl_opt)
{
    Timeline *tl;
    if (tl_opt) {
        tl = tl_opt;
    } else {
        Session *session = session_get();
        tl = ACTIVE_TL;
    }
    timeline_set_play_position(tl, 0, true);
    tl->timeview.offset_left_sframes = 0;
    timeline_reset(tl, false);
}

void user_tl_toggle_loop_playback(void *nullarg)
{
    Session *session = session_get();
    session->playback.loop_play = !session->playback.loop_play;
}

void user_tl_goto_previous_clip_boundary(void *nullarg)
{
    Session *session = session_get();
    Timeline *tl = ACTIVE_TL;
    if (timeline_selected_track(tl)) {
	ClipRef *cr = clipref_at_cursor_not_dragging();
	int32_t pos;
	if (cr) {
	    if (aldr(&cr->tl_pos) == tl->play_pos_sframes) {
		goto goto_previous_clip;
	    }
	    timeline_set_play_position(tl, aldr(&cr->tl_pos), true);
	    timeline_reset(tl, false);
	} else {
	goto_previous_clip:
	    if (clipref_before_cursor(&pos)) {
		timeline_set_play_position(tl, pos, true);
		timeline_reset(tl, false);
	    } else {
		status_set_errstr("No previous clip on selected track");
	    }	
	}
    } else {
	ClickTrack *tt = timeline_selected_click_track(tl);
	if (tt) {
	    click_track_goto_prox_beat(tt, -1, BP_BEAT);
	}
    }

}

void user_tl_goto_next_clip_boundary(void *nullarg)
{
    Session *session = session_get();
    Timeline *tl = ACTIVE_TL;
    if (timeline_selected_track(tl)) {
	ClipRef *cr = clipref_at_cursor_not_dragging();
	int32_t pos;
	if (cr) {
	    if (aldr(&cr->tl_pos) + clipref_len(cr) == tl->play_pos_sframes) {
		goto goto_next_clip;
	    }
	    timeline_set_play_position(tl, aldr(&cr->tl_pos) + clipref_len(cr), true);
	    timeline_reset(tl, false);
	} else {
	goto_next_clip:
	    if (clipref_after_cursor(&pos)) {
		timeline_set_play_position(tl, pos, true);
		timeline_reset(tl, false);
	    } else {
		status_set_errstr("No subsequent clip on selected track");
	    }
	}
    } else {
	ClickTrack *tt = timeline_selected_click_track(tl);
	if (tt) {
	    click_track_goto_prox_beat(tt, 1, BP_BEAT);
	}
    }
}

static void tl_goto_prox_click(Timeline *tl, int direction, enum beat_prominence bp)
{
    ClickTrack *ct = NULL;
    const struct sa_data ct_sd = sa_get_rdonly(&tl->click_tracks);
    for (int i=ct_sd.len - 1; i>=0; i--) {
        ClickTrack *test = *(ClickTrack **)sa_at(&ct_sd, i);
	if (test->layout->index <= tl->layout_selector) {
	    ct = test;
	    break;
	}
    }
    if (ct) {
	click_track_goto_prox_beat(ct, direction, bp);
    } else if (tl->click_track_frozen) {
        ClickTrack *frozen = *(ClickTrack **)sa_at(&ct_sd, 0);
	click_track_goto_prox_beat(frozen, direction, bp);
    }
}

void user_tl_goto_next_beat(void *nullarg)
{
    Session *session = session_get();
    tl_goto_prox_click(ACTIVE_TL, 1, BP_BEAT);
}

void user_tl_goto_prev_beat(void *nullarg)
{
    Session *session = session_get();
    tl_goto_prox_click(ACTIVE_TL,-1, BP_BEAT);
}

void user_tl_goto_next_subdiv(void *nullarg)
{
    Session *session = session_get();
    tl_goto_prox_click(ACTIVE_TL, 1, BP_SSD);
}

void user_tl_goto_prev_subdiv(void *nullarg)
{
    Session *session = session_get();
    tl_goto_prox_click(ACTIVE_TL, -1, BP_SSD);
}

void user_tl_goto_next_measure(void *nullarg)
{
    Session *session = session_get();
    tl_goto_prox_click(ACTIVE_TL, 1, BP_MEASURE);
}

void user_tl_goto_prev_measure(void *nullarg)
{
    Session *session = session_get();
    tl_goto_prox_click(ACTIVE_TL, -1, BP_MEASURE);
}

void user_tl_bring_rear_clip_to_front(void *nullarg)
{
    clipref_bring_to_front();
}

void user_tl_set_default_out(void *nullarg) {
    session_set_default_out(session_get());
}

static NEW_EVENT_FN(add_track_undo, "undo add track")
    Track *track = (Track *)obj1;
    track_delete(track);
}

static NEW_EVENT_FN(add_track_redo, "redo add track")
    Track *track = (Track *)obj1;
    track_undelete(track);
}

static NEW_EVENT_FN(add_track_dispose_forward, "")
    Track *track = (Track *)obj1;
    track_destroy(track, false);
}

void user_tl_add_track(void *tl_opt)
{
    Timeline *tl;
    if (tl_opt) {
        tl = tl_opt;
    } else {
        Session *session = session_get();
        tl = ACTIVE_TL;
    }
    Track *track = timeline_add_track(tl, tl->layout_selector + 1);
    if (!track) return;
    timeline_select_track(track);
    /* PageEl *el = panel_area_get_el_by_id(session->gui.panels, "panel_quickref_add_track"); */
    /* Button *btn = (Button *)el->component; */
    /* button_press_color_change( */
    /* 	btn, */
    /* 	&colors.quickref_button_pressed, */
    /* 	&colors.quickref_button_blue); */
atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);

    Value nullval = {.int_v = 0};
    user_event_push(
	
	add_track_undo,
	add_track_redo,
	NULL, add_track_dispose_forward,
	(void *)track,
	NULL,
	nullval, nullval, nullval, nullval,
	0,0,false,false);
	
}

static void track_select_n(int n)
{
    Session *session = session_get();
    Timeline *tl = ACTIVE_TL;
    if (tl->num_tracks <= n) return;
    Track *track = tl->tracks[n];
    bool *active = &(track->active);
    *active = !(*active);
atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);
    /* track->input->active = *active; */
    /* fprintf(stdout, "SETTING %s to %d\n", track->input->name, track->input->active); */
}

void user_tl_track_select_1(void *nullarg)
{
    track_select_n(0);

}
void user_tl_track_select_2(void *nullarg)
{
    track_select_n(1);
}

void user_tl_track_select_3(void *nullarg)
{
    track_select_n(2);
}

void user_tl_track_select_4(void *nullarg)
{
    track_select_n(3);
}

void user_tl_track_select_5(void *nullarg)
{
    track_select_n(4);
}

void user_tl_track_select_6(void *nullarg)
{
    track_select_n(5);
}


void user_tl_track_select_7(void *nullarg)
{
    track_select_n(6);
}


void user_tl_track_select_8(void *nullarg)
{
    track_select_n(7);
}

void user_tl_track_select_9(void *nullarg)
{
    track_select_n(8);
}

/* Returns true if and only if all tracks were already active */
static bool activate_all_tracks(Timeline *tl)
{
    bool ret = true;
    Track *track;
    for (uint8_t i=0; i<tl->num_tracks; i++) {
	track = tl->tracks[i];
	if (!track->active) {
	    track->active = true;
	    ret = false;
	}
    }
atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);
    return ret;
}

static void deactivate_all_tracks(Timeline *tl)
{
    for (uint8_t i=0; i<tl->num_tracks; i++) {
	tl->tracks[i]->active = false;
    }
atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);
}

void user_tl_track_activate_all(void *nullarg)
{
    Session *session = session_get();
    Timeline *tl = ACTIVE_TL;
    if (activate_all_tracks(tl)) {
	deactivate_all_tracks(tl);
    }
}

void user_tl_track_selector_up(void *nullarg)
{
    Session *session = session_get();
    Timeline *tl = ACTIVE_TL;
    Track *selected = timeline_selected_track(tl);

    if (selected) {
	int old_selection = selected->selected_automation;
	if (old_selection != track_select_prev_automation(selected)) {
	    goto button_animation_and_exit;
	}
	timeline_cache_grabbed_clip_offsets(tl);
    }
    Track *prev_selected = selected;
    if (tl->click_track_frozen && tl->layout_selector <= 0) {
	tl->layout_selector = -1; /* Select the frozen click track */
	tl->click_track_selector = -1;
atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);
	return;
    }
    else if (tl->layout_selector > 0) {
	tl->layout_selector--;
    }
    timeline_rectify_track_indices(tl);
    selected = timeline_selected_track(tl);


    if (selected) {
	if (prev_selected && selected != prev_selected) {
	    /*  Select last shown automation */
	    track_select_last_shown_automation(selected);
	}
	if (session->dragging && timeline_num_grabbed_clips(tl) > 0) {
	    timeline_cache_grabbed_clip_positions(tl);
	    bool some_clip_moved = false;
            const struct sa_data sd = sa_get_rdonly(&tl->grabbed_clips);
	    for (int i=0; i<sd.len; i++) {
		int offset = tl->grabbed_clip_info_cache[i].track_offset;
		int new_index = tl->track_selector + offset;
		if (new_index >=0 && new_index < tl->num_tracks) {
		    some_clip_moved = true;
		    ClipRef *const cr = *(ClipRef *const *)sa_at(&sd, i);
		    clipref_move_to_track(cr, tl->tracks[new_index]);
		}
		/* clipref_displace(cr, -1 + offset); */
	    }
	    if (some_clip_moved) {
		timeline_push_grabbed_clip_move_event(tl);
	    }
	}
	TabView *tv;
	if ((tv = main_win->active_tabview)) {
	    if (strncmp(tv->title, "Effects", 7) == 0) {
		if (tv->connected_obj == &prev_selected->effect_chain) {
		    settings_track_tabview_set_track(tv, selected);
		} else if (tv->connected_obj == &prev_selected->synth->effect_chain) {
		    tabview_close(tv);
		    if (selected->synth)
			effect_chain_open_tabview(&selected->synth->effect_chain);
		}
	    } else if (strcmp(tv->title, "Synth") == 0) {
		tabview_close(tv);
		if (selected->synth) {
		    TabView *tv = synth_tabview_create(selected);
		    tabview_activate(tv, selected->synth, selected->name);
		}
		/* effect_chain_open_tabview(&selected->); */

	    } else {
		tabview_close(tv);
	    }

	}
    } else {
	TabView *tv;
	if ((tv = main_win->active_tabview)) {
	    if (strcmp(tv->title, "Click track settings") == 0) {
		click_track_populate_settings_tabview(timeline_selected_click_track(tl), tv);
	    } else {
		tabview_close(tv);
	    }
	}
    }

button_animation_and_exit:
    
    if (selected) {
	timeline_refocus_track(tl, selected, false);
    } else {
	ClickTrack *ct = timeline_selected_click_track(tl);
	if (ct) {
	    timeline_refocus_click_track(tl, timeline_selected_click_track(tl), false);
	}
    }
atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);

    /* if (session->gui.panels_initialized) { */
    /* 	PageEl *el = panel_area_get_el_by_id(session->gui.panels, "panel_quickref_previous"); */
    /* 	Button *btn = (Button *)el->component; */
    /* 	button_press_color_change( */
    /* 	    btn, */
    /* 	    &colors.quickref_button_pressed, */
    /* 	    &colors.quickref_button_blue); */
    /* } */
    timeline_check_set_midi_monitoring();
}

void user_tl_track_selector_down(void *nullarg)
{
    Session *session = session_get();
    Timeline *tl = ACTIVE_TL;
    Track *selected = timeline_selected_track(tl);

    if (selected) {
	/* if (selected->selected_automation != selected->num_automations - 1) { */
	    
	int auto_sel = track_select_next_automation(selected);
	if (auto_sel >= 0) {
	    goto button_animation_and_exit;
	}
	/* } else if { */
	/*     selected->selected_automation = -1; */
	/* } */
	timeline_cache_grabbed_clip_offsets(tl);
    }
    
    Track *prev_selected = selected;
    if (tl->layout_selector < tl->track_area->num_children - 1) {
	tl->layout_selector++;
    }
    timeline_rectify_track_indices(tl);
    selected = timeline_selected_track(tl);


    if (selected) {
	if (prev_selected && selected != prev_selected) {
	    selected->selected_automation = -1;
	}
	if (session->dragging && timeline_num_grabbed_clips(tl) > 0) {
	    timeline_cache_grabbed_clip_positions(tl);
            const struct sa_data sd = sa_get_rdonly(&tl->grabbed_clips);
	    for (int i=0; i<sd.len; i++) {
		int offset = tl->grabbed_clip_info_cache[i].track_offset;
		int new_index = tl->track_selector + offset;
		if (new_index >=0 && new_index < tl->num_tracks) {
                    ClipRef *const cr = *(ClipRef *const *)sa_at(&sd, i);
		    clipref_move_to_track(cr, tl->tracks[new_index]);
		}
	    }
	    timeline_push_grabbed_clip_move_event(tl);
	}
	TabView *tv;
	if ((tv = main_win->active_tabview)) {
	    if (strncmp(tv->title, "Effects", 7) == 0) {
		if (tv->connected_obj == &prev_selected->effect_chain) {
		    settings_track_tabview_set_track(tv, selected);
		} else if (tv->connected_obj == &prev_selected->synth->effect_chain) {
		    tabview_close(tv);
		    if (selected->synth)
			effect_chain_open_tabview(&selected->synth->effect_chain);
		}
	    } else if (strcmp(tv->title, "Synth") == 0) {
		tabview_close(tv);
		if (selected->synth) {
		    TabView *tv = synth_tabview_create(selected);
		    tabview_activate(tv, selected->synth, selected->name);
		}
	    } else {
		tabview_close(tv);
	    }
	}
    } else {
	TabView *tv;
	if ((tv = main_win->active_tabview)) {
	    if (strcmp(tv->title, "Click track settings") == 0) {
		click_track_populate_settings_tabview(timeline_selected_click_track(tl), tv);
	    } else {
		tabview_close(tv);
	    }
	}
    }



button_animation_and_exit:

atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);
    if (selected) {
	timeline_refocus_track(tl, selected, true);
    } else {
	ClickTrack *ct = timeline_selected_click_track(tl);
	if (ct) {
	    timeline_refocus_click_track(tl, timeline_selected_click_track(tl), true);
	}
    }

    /* if (selected) timeline_refocus_track(tl, selected, true); */
atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);

    /* if (session->gui.panels_initialized) { */
    /* 	PageEl *el = panel_area_get_el_by_id(session->gui.panels, "panel_quickref_next"); */
    /* 	Button *btn = (Button *)el->component; */
    /* 	button_press_color_change( */
    /* 	    btn, */
    /* 	    &colors.quickref_button_pressed, */
    /* 	    &colors.quickref_button_blue); */
    /* } */
    timeline_check_set_midi_monitoring();
}

/* Moves automation track if applicable */
/* static void move_track(int direction) */
/* { */
/*     /\* Timeline *tl = ACTIVE_TL; *\/ */
/*     /\* Track *track = timeline_selected_track(tl); *\/ */
/*     /\* if (!track) { *\/ */
/*     /\* 	status_set_errstr(NO_TRACK_ERRSTR); *\/ */
/*     /\* 	return; *\/ */
/*     /\* } *\/ */
/*     /\* /\\* if (track->num_automations == 0 || track->selected_automation == -1) { *\\/ *\/ */
/*     /\* if (TRACK_AUTO_SELECTED(track)) { *\/ */
/*     /\* 	track_move_automation(track->automations[track->selected_automation], direction, false); *\/ */
/*     /\* } else { *\/ */
/*     /\* 	timeline_move_track(tl, track, direction, false); *\/ */
/*     /\* } *\/ */
/*     /\* tl->needs_redraw = true; *\/ */
/*     Timeline *tl = ACTIVE_TL; */
/*     if (tl->layout_selector + direction >= tl->track_area->num_children) return; */
/*     if (tl->layout_selector + direction < 0) return; */
    
/*     Layout *sel = tl->track_area->children[tl->layout_selector]; */
/*     Layout *swap = tl->track_area->children[tl->layout_selector + direction]; */
/*     layout_swap_children(sel, swap); */
/*     layout_force_reset(tl->track_area); */
/*     /\* tl->needs_redraw = true; *\/ */
/*     tl->layout_selector += direction; */
/*     timeline_rectify_track_indices(tl); */
/*     Track *sel_track = timeline_selected_track(tl); */
/*     if (sel_track) { */
/* 	timeline_refocus_track(tl, sel_track, direction > 0); */
/*     } else { */
/* 	ClickTrack *sel_tt = timeline_selected_click_track(tl); */
/* 	timeline_refocus_click_track(tl, sel_tt, direction > 0); */
/*     } */
    
/* } */

void user_tl_move_track_up(void *nullarg)
{
    Session *session = session_get();
    timeline_move_track_or_automation(ACTIVE_TL, -1);
}

void user_tl_move_track_down(void *nullarg)
{
    Session *session = session_get();
    timeline_move_track_or_automation(ACTIVE_TL, 1);
}

void user_tl_tracks_minimize(void *nullarg)
{
    Session *session = session_get();
    timeline_minimize_track_or_tracks(ACTIVE_TL, NULL);
}


void user_tl_track_activate_selected(void *nullarg)
{
    Session *session = session_get();
    Timeline *tl = ACTIVE_TL;
    if (tl->track_selector >= 0) {
	track_select_n(tl->track_selector);
    }
}

void project_draw(void *nullarg);
void user_tl_track_rename(void *nullarg)
{
    Session *session = session_get();
    Timeline *tl = ACTIVE_TL;
    Track *track = timeline_selected_track(tl);
    if (track) {
	track_rename(track);
    }
    atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);
    /* fprintf(stdout, "DONE track edit\n"); */
}

void user_tl_rename_clip_at_cursor(void *cr_opt)
{
    ClipRef *cr;
    if (cr_opt) {
        cr = cr_opt;
    } else {
        cr = clipref_at_cursor();
    }
    if (cr) {
	clipref_rename(cr);
	atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);
    }
}


void user_tl_track_set_in(void *track_opt)
{
    Track *track;
    if (track_opt) {
        track = track_opt;
    } else {        
        Session *session = session_get();
        Timeline *tl = ACTIVE_TL;
        track = timeline_selected_track(tl);
        if (!track) {
            return;
        }

    }
    track_set_input(track);
}


void user_tl_track_set_midi_out(void *nullarg)
{
    Session *session = session_get();
    Timeline *tl = ACTIVE_TL;
    Track *track = timeline_selected_track(tl);
    if (!track) {
	return;
    }
    track_set_midi_out(track);
}

static NEW_EVENT_FN(undo_track_delete, "undo delete track")
    Track *track = (Track *)obj1;
    track_undelete(track);
}

static NEW_EVENT_FN(redo_track_delete, "redo delete track")
    Track *track = (Track *)obj1;
    track_delete(track);
}

static NEW_EVENT_FN(dispose_track_delete, "")
    Track *track = (Track *)obj1;
    track_destroy(track, false);
}

void user_tl_track_delete(void *track_opt)
{
    TABVIEW_BLOCK(delete track);
    Session *session = session_get();
    if (session->playback.recording) transport_stop_recording();
    Timeline *tl = ACTIVE_TL;
    Track *track;
    if (track_opt) {
        track = track_opt;
    } else {
        track = timeline_selected_track(tl);
    }

    if (track) {
	if (TRACK_AUTO_SELECTED(track)) {
	    Automation *a = track->automations[track->selected_automation];
	    automation_delete(a);
	    return;
	}
	track_delete(track);
	/* timeline_reset(tl); */
	if (tl->track_selector > 0 && tl->track_selector > tl->num_tracks - 1) {
	    tl->track_selector--;
	}
	Value nullval = {.int_v = 0};
	user_event_push(
	    
	    undo_track_delete,
	    redo_track_delete,
	    dispose_track_delete, NULL,
	    (void *)track,
	    NULL,
	    nullval,nullval,nullval,nullval,
	    0,0,false,false);	

    } else {
	if (!timeline_click_track_delete(tl)) {   
	    status_set_errstr("Error: no track to delete");
	}
    }
}

void user_tl_mute(void *track_opt)
{
    Session *session = session_get();
    Timeline *tl = ACTIVE_TL;
    track_or_tracks_mute(tl, track_opt);
}
void user_tl_solo(void *track_opt)
{
    Session *session = session_get();
    Timeline *tl = ACTIVE_TL;
    track_or_tracks_solo(tl, track_opt);
    /* tl->needs_redraw = true; */
}

static const Value vol_incr = {.float_v = 0.04};
static const Value pan_incr = {.float_v = 0.02};
static const Value clip_gain_incr = {.float_v = 0.02};

void user_tl_track_vol_up(void *nullarg)
{
    Session *session = session_get();

    /* if (proj->vol_changing) return; */
    /* proj->vol_changing = true; */
    /* proj->vol_up = false; */

    bool has_active_track = false;
    Timeline *tl = ACTIVE_TL;
    for (int i=0; i<tl->num_tracks; i++) {
	Track *trk = tl->tracks[i];
	if (trk->active) {
	    has_active_track = true;
	    endpoint_start_continuous_change(&trk->vol_ep, true, vol_incr, JDAW_THREAD_MAIN, endpoint_read(&trk->vol_ep, NULL));
	}
    }
    if (!has_active_track) {
	Track *trk = timeline_selected_track(tl);
	if (trk) {
	    endpoint_start_continuous_change(&trk->vol_ep, true, vol_incr, JDAW_THREAD_MAIN, endpoint_read(&trk->vol_ep, NULL));
	} else {
	    ClickTrack *tt = timeline_selected_click_track(tl);
	    if (tt) {
		endpoint_start_continuous_change(&tt->metronome.vol_ep, true, vol_incr, JDAW_THREAD_MAIN, endpoint_read(&tt->metronome.vol_ep, NULL));
	    }
	}

    }

    /* Timeline *tl = ACTIVE_TL; */
    /* if (tl->num_tracks == 0) return; */
    /* if (proj->vol_changing) return; */
    /* /\* proj->vol_changing = timeline_selected_track(tl); *\/ */
    /* proj->vol_changing = true; */
    /* proj->vol_up = true; */
    /* /\* Track *track = timeline_selected_track(tl); *\/ */
    /* /\* endpoint_start_continuous_change(&track->vol_ep); *\/ */
}

void user_tl_track_vol_down(void *nullarg)
{
    Session *session = session_get();
    /* if (proj->vol_changing) return; */
    /* proj->vol_changing = true; */
    /* proj->vol_up = false; */

    bool has_active_track = false;
    Timeline *tl = ACTIVE_TL;
    Value vol_decr = jdaw_val_negate(vol_incr, JDAW_FLOAT);
    for (int i=0; i<tl->num_tracks; i++) {
	Track *trk = tl->tracks[i];
	if (trk->active) {
	    has_active_track = true;
	    endpoint_start_continuous_change(&trk->vol_ep, true, vol_decr, JDAW_THREAD_MAIN, endpoint_read(&trk->vol_ep, NULL));
	}
    }
    if (!has_active_track) {
	Track *trk = timeline_selected_track(tl);
	if (trk) {
	    endpoint_start_continuous_change(&trk->vol_ep, true, vol_decr, JDAW_THREAD_MAIN, endpoint_read(&trk->vol_ep, NULL));
	} else {
	    ClickTrack *tt = timeline_selected_click_track(tl);
	    if (tt) {
		endpoint_start_continuous_change(&tt->metronome.vol_ep, true, vol_decr, JDAW_THREAD_MAIN, endpoint_read(&tt->metronome.vol_ep, NULL));
	    }
	}
    }
}

void user_tl_track_pan_left(void *nullarg)
{
    Session *session = session_get();
    /* Timeline *tl = ACTIVE_TL; */
    /* /\* if (tl->num_tracks ==0) return; *\/ */
    /* if (proj->pan_changing) return; */
    /* proj->pan_changing = timeline_selected_track(tl); */
    /* proj->pan_right = false; */
    /* tl->needs_redraw = true; */


    bool has_active_track = false;
    Timeline *tl = ACTIVE_TL;
    Value pan_decr = jdaw_val_negate(pan_incr, JDAW_FLOAT);
    for (int i=0; i<tl->num_tracks; i++) {
	Track *trk = tl->tracks[i];
	if (trk->active) {
	    has_active_track = true;
	    endpoint_start_continuous_change(&trk->pan_ep, true, pan_decr, JDAW_THREAD_MAIN, endpoint_read(&trk->pan_ep, NULL));
	}
    }
    if (!has_active_track) {
	Track *trk = timeline_selected_track(tl);
	if (trk)
	    endpoint_start_continuous_change(&trk->pan_ep, true, pan_decr, JDAW_THREAD_MAIN, endpoint_read(&trk->pan_ep, NULL));
    }
}

void user_tl_track_pan_right(void *nullarg)
{
    Session *session = session_get();
    bool has_active_track = false;
    Timeline *tl = ACTIVE_TL;
    for (int i=0; i<tl->num_tracks; i++) {
	Track *trk = tl->tracks[i];
	if (trk->active) {
	    has_active_track = true;
	    endpoint_start_continuous_change(&trk->pan_ep, true, pan_incr, JDAW_THREAD_MAIN, endpoint_read(&trk->pan_ep, NULL));
	}
    }
    if (!has_active_track) {
	Track *trk = timeline_selected_track(tl);
	if (trk)
	    endpoint_start_continuous_change(&trk->pan_ep, true, pan_incr, JDAW_THREAD_MAIN, endpoint_read(&trk->pan_ep, NULL));
    }

    /* Timeline *tl = ACTIVE_TL; */
    /* if (tl->num_tracks == 0) return; */
    /* if (proj->pan_changing) return; */
    /* proj->pan_changing = timeline_selected_track(tl); */
    /* proj->pan_right = true; */
    /* tl->needs_redraw = true; */
}

void user_tl_clip_gain_up(void *nullarg)
{
    ClipRef *cr = clipref_at_cursor();
    if (cr) {
        endpoint_start_continuous_change(&cr->gain_ep, true, clip_gain_incr, JDAW_THREAD_MAIN, endpoint_read(&cr->gain_ep, NULL));
    }
}

void user_tl_clip_gain_down(void *nullarg)
{
    ClipRef *cr = clipref_at_cursor();
    Value clip_gain_decr = jdaw_val_negate(clip_gain_incr, JDAW_FLOAT);
    if (cr) {
        endpoint_start_continuous_change(&cr->gain_ep, true, clip_gain_decr, JDAW_THREAD_MAIN, endpoint_read(&cr->gain_ep, NULL));
    }
}


void user_tl_track_add_effect(void *track_opt)
{
    Session *session = session_get();
    TABVIEW_BLOCK(add automation);
    Timeline *tl = ACTIVE_TL;
    Track *track;
    if (track_opt) {
        track = track_opt;
    } else {
        track = timeline_selected_track(tl);
    }
    if (track) {
	effect_add(&track->effect_chain, track->name);
    } else {
	status_set_errstr(NO_TRACK_ERRSTR);
    }
}


void user_tl_track_open_settings(void *track_opt)
{
    Session *session = session_get();
    Timeline *tl = ACTIVE_TL;
    if (main_win->active_tabview) {
	tabview_close(main_win->active_tabview);
	atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);
	return;
    }
    
    Track *track;
    if (track_opt) {
        track = track_opt;
    } else {
        track = timeline_selected_track(tl);
    }

    if (track) {
	if (sa_len(&track->effect_chain.effects) == 0) {
	    user_tl_track_add_effect(NULL);
	    return;
	}
	TabView *tv = effect_chain_tabview_create(&track->effect_chain);
	/* TabView *tv = track_effects_tabview_create(track); */
	tabview_activate(tv, track, track->name);
	atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);
    } else {
	timeline_click_track_edit(tl);
    }
}

void user_tl_track_open_synth(void *track_opt)
{
    if (main_win->active_tabview) {
	bool early_exit = false;
	if (strcmp(main_win->active_tabview->title, "Synth") == 0) {
	    early_exit = true;
	}
	tabview_close(main_win->active_tabview);
	if (early_exit)	return;
    }
    Track *track;
    if (track_opt) {
        track = track_opt; 
    } else {
        Session *session = session_get();
        Timeline *tl = ACTIVE_TL;
        track = timeline_selected_track(tl);
    }
    if (track) {
	TabView *tv = synth_tabview_create(track);
	tabview_activate(tv, track, track->name);
	atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);
	timeline_check_set_midi_monitoring();
    } else {
	status_set_errstr("Cannot open synth: no track");
    }
}



void user_tl_track_add_automation(void *track_opt)
{
    TABVIEW_BLOCK(add automation);
    Track *track;
    if (track_opt) {
        track = track_opt;
    } else {
        Session *session = session_get();
        Timeline *tl = ACTIVE_TL;
        track = timeline_selected_track(tl);
    }
    if (track) {
	track_add_new_automation(track);
	track_automations_show_all(track);
    } else {
	status_set_errstr(NO_TRACK_ERRSTR);
    }
}

void user_tl_track_show_hide_automations(void *track_opt)
{
    Track *track;
    if (track_opt) {
        track = track_opt;
    } else {
        Session *session = session_get();
        Timeline *tl = ACTIVE_TL;
        track = timeline_selected_track(tl);
    }
    if (!track) {
	status_set_errstr(NO_TRACK_ERRSTR);
	return;
    }
    if (track->num_automations == 0) {
	status_set_errstr("No automation tracks to show. C-a to add");
	return;
    }
    bool some_shown = false;
    for (uint8_t i=0; i<track->num_automations; i++) {
	if (track->automations[i]->shown) {
	    some_shown = true;
	    break;
	}
    }
    if (some_shown) {
	track_automations_hide_all(track);
    } else {
	track_automations_show_all(track);
    }
    atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);
}

void user_tl_track_automation_toggle_read(void *nullarg)
{
    Session *session = session_get();
    Timeline *tl = ACTIVE_TL;
    Track *track = timeline_selected_track(tl);
    if (!track) {
	status_set_errstr(NO_TRACK_ERRSTR);
	return;
    }
    if (TRACK_AUTO_SELECTED(track)) {
	Automation *a = track->automations[track->selected_automation];
	automation_toggle_read(a);
    }
    atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);

}

void user_tl_record(void *nullarg)
{
    Session *session = session_get();
    if (session->playback.recording) {
	transport_stop_recording();
	return;
    }

    if (session->automation_recording) {
	automation_record(session->automation_recording);
	session->automation_recording = NULL;
	return;
    }
    Timeline *tl = ACTIVE_TL;
    Track *sel_track = timeline_selected_track(tl);
    if (!sel_track) {
	status_set_errstr("Select an audio track to record");
	return;
    }
    if (sel_track && sel_track->selected_automation >= 0) {
	Automation *sel_auto = sel_track->automations[sel_track->selected_automation];
	automation_record(sel_auto);
	session->automation_recording = sel_auto;
	atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);
	return;
    }
    transport_start_recording();

    /* tl->needs_redraw = true; */
}

void user_tl_click_track_add(void *nullarg)
{
    Session *session = session_get();
    timeline_add_click_track(ACTIVE_TL);
}

/* void user_tl_click_track_cut(void *nullarg) */
/* { */
/*     timeline_cut_click_track_at_cursor(ACTIVE_TL); */
/* } */

void user_tl_click_track_set_tempo(void *nullarg)
{
    Session *session = session_get();
    timeline_click_track_set_tempo_at_cursor(ACTIVE_TL);
}

void user_tl_clipref_grab_ungrab(void *cr_opt)
{
    Session *session = session_get();
    timeline_grab_ungrab(ACTIVE_TL, cr_opt);
}

void user_tl_clipref_grab_and_drag(void *nullarg)
{
    Session *session = session_get();
    timeline_grab_and_drag(ACTIVE_TL);
}

void user_tl_clipref_grab_left_edge(void *cr_opt)
{
    Session *session = session_get();
    timeline_grab_left_edge(ACTIVE_TL, cr_opt);
    /* timeline_grab_ungrab(ACTIVE_TL, CLIPREF_EDGE_LEFT); */
}

void user_tl_clipref_grab_right_edge(void *cr_opt)
{
    Session *session = session_get();
    timeline_grab_right_edge(ACTIVE_TL, cr_opt);
    /* timeline_grab_ungrab(ACTIVE_TL, CLIPREF_EDGE_RIGHT); */
}

void user_tl_clipref_ungrab_edge(void *nullarg)
{
    Session *session = session_get();
    timeline_grab_no_edge(ACTIVE_TL);
}

void user_tl_grab_marked_range(void *nullarg)
{
    Session *session = session_get();
    Timeline *tl = ACTIVE_TL;
    timeline_grab_marked_range(tl, CLIPREF_EDGE_NONE);
}

void user_tl_grab_marked_range_left_edge(void *nullarg)
{
    Session *session = session_get();
    Timeline *tl = ACTIVE_TL;
    timeline_grab_marked_range(tl, CLIPREF_EDGE_LEFT);
}

void user_tl_grab_marked_range_right_edge(void *nullarg)
{
    Session *session = session_get();
    Timeline *tl = ACTIVE_TL;
    timeline_grab_marked_range(tl, CLIPREF_EDGE_RIGHT);
}



void user_tl_copy_grabbed_clips(void *cr_opt)
{
    Session *session = session_get();
    if (session->piano_roll) {
	piano_roll_copy_grabbed_notes();
	return;
    }
    Timeline *tl = ACTIVE_TL;
    if (cr_opt) {
        tl->clipboard[0] = cr_opt;
        tl->num_clips_in_clipboard = 1;        
    } else {
        const struct sa_data sd = sa_get_rdonly(&tl->grabbed_clips);
        sa_copy_rdonly(&sd, tl->clipboard, sd.len);
        tl->num_clips_in_clipboard = timeline_num_grabbed_clips(tl);
    }
}

NEW_EVENT_FN(undo_paste_grabbed_clips, "undo paste grabbed clips")
    ClipRef **clips = (ClipRef **)obj1;
    uint8_t num = val1.uint8_v;
     for (int i=0; i<num; i++) {
	 clipref_delete(clips[i]);
     }
}

NEW_EVENT_FN(redo_paste_grabbed_clips, "redo paste grabbed clips")
    ClipRef **clips = (ClipRef **)obj1;
    uint8_t num = val1.uint8_v;
     for (int i=0; i<num; i++) {
	 clipref_undelete(clips[i]);
     }
}

NEW_EVENT_FN(dispose_forward_paste_grabbed_clips, "redo paste grabbed clips")
    ClipRef **clips = (ClipRef **)obj1;
    uint8_t num = val1.uint8_v;
     for (int i=0; i<num; i++) {
	 clipref_destroy_no_displace(clips[i]);
     }
}

void user_tl_paste_grabbed_clips(void *nullarg)
{
    Session *session = session_get();
    if (session->piano_roll) {
	piano_roll_paste_grabbed_notes();
	return;
    }
    Timeline *tl = ACTIVE_TL;
    timeline_ungrab_all_cliprefs(tl);
    if (tl->num_clips_in_clipboard == 0) {
	status_set_errstr("No clips copied to clipboard");
	return;
    }
    int32_t leftmost = tl->clipboard[0]->tl_pos;
    for (int i=0; i<tl->num_clips_in_clipboard; i++) {
	ClipRef *cr = tl->clipboard[i];
	if (aldr(&cr->tl_pos) < leftmost) leftmost = aldr(&cr->tl_pos);
    }

    
    ClipRef **undo_cache = calloc(tl->num_clips_in_clipboard, sizeof(ClipRef *));
    uint8_t actual_num = 0;
    for (int i=0; i<tl->num_clips_in_clipboard; i++) {
	ClipRef *cr = tl->clipboard[i];
	if (!cr->deleted && !cr->track->deleted) {
	    int32_t offset = aldr(&cr->tl_pos) - leftmost;
	    ClipRef *copy = clipref_create(
		cr->track,
		tl->play_pos_sframes + offset,
		cr->type,
		cr->source_clip);
	    copy->gain = cr->gain;
	    if (!copy) continue;
	    snprintf(copy->name, MAX_NAMELENGTH, "%s copy", cr->name);
	    astrr(&copy->start_in_clip, aldr(&cr->start_in_clip));
	    astrr(&copy->end_in_clip, aldr(&cr->end_in_clip));
	    /* copy->start_ramp_len = cr->start_ramp_len; */
	    /* copy->end_ramp_len = cr->end_ramp_len; */
	    timeline_clipref_grab(copy, CLIPREF_EDGE_NONE);
	    undo_cache[actual_num] = copy;
	    actual_num++;
	}	    
    }

    Value num = {.uint8_v = actual_num};
    user_event_push(
	
	undo_paste_grabbed_clips,
	redo_paste_grabbed_clips,
	NULL, dispose_forward_paste_grabbed_clips,
	undo_cache, NULL,
	num, num, num, num,
	0, 0, true, false);
    timeline_reset(tl, false);
}

void user_tl_toggle_drag(void *nullarg)
{
    Session *session = session_get();
    session->dragging = !session->dragging;
    status_stat_drag();
    Timeline *tl = ACTIVE_TL;
    if (aldr(&session->playback.playing)) {
	if (session->piano_roll) {
	    if (session->dragging) {
		piano_roll_start_moving();
	    } else {
		piano_roll_stop_dragging();
	    }
	} else if (session->dragging) {
	    timeline_cache_grabbed_clip_positions(tl);
	} else {
	    timeline_push_grabbed_clip_move_event(tl);
	}
    }
    atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);
}

void user_tl_cut_clipref(void *nullarg)
{
    Session *session = session_get();
    Timeline *tl = ACTIVE_TL;
    timeline_cut_at_cursor(tl);
    atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);
}

void user_tl_cut_clipref_and_grab_edges(void *nullarg)
{
    Session *session = session_get();
    Timeline *tl = ACTIVE_TL;
    timeline_cut_at_cursor_and_grab_edges(tl);
    atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);
}

void user_tl_split_stereo_clipref(void *nullarg)
{
    ClipRef *cr = clipref_at_cursor();
    if (cr) {
	clipref_split_stereo_to_mono(cr, NULL, NULL);
    }
}

void user_tl_edit_clip_at_cursor(void *nullarg)
{

    ClipRef *cr = clipref_at_cursor();
    if (cr && cr->type == CLIP_MIDI) {
	piano_roll_activate(cr);
    } else if (cr && cr->type == CLIP_AUDIO) {
	/* Edit Audio clip ? */
    } else { /* Create clip */
	Session *session = session_get();
	Timeline *tl = ACTIVE_TL;
	Track *track = timeline_selected_track(tl);
	if (!track) return;
	MIDIClip *mclip = midi_clip_create(NULL, track);
	mclip->len_sframes = session->proj.sample_rate; /* initialize clip len to 1s */
	ClipRef *cr = clipref_create(track, tl->play_pos_sframes, CLIP_MIDI, mclip);
	session->proj.active_midi_clip_index++;
	piano_roll_activate(cr);
    }
}

void user_tl_quantize_notes(void *cr_opt)
{
    ClipRef *cr = NULL;
    if (cr_opt) {
        cr = cr_opt;
    } else {
        cr = clipref_at_cursor();
    }
    if (cr) {
	midi_clipref_quantize(cr);
    } else {
	status_set_errstr("Cannot quantize; no clip at cursor.");
    }
}

void user_tl_adj_quantize_amt(void *nullarg)
{
    ClipRef *cr = clipref_at_cursor();
    if (cr) {
	midi_clipref_adj_quantize_amt(cr);
    } else {
	status_set_errstr("Cannot quantize; no clip at cursor.");
    }
}

void user_tl_load_clip_at_cursor_to_src(void *cr_opt)
{
    Session *session = session_get();
    if (session->source_mode.source_mode) {
	session->source_mode.source_mode = false;
	window_extract_mode(main_win, MODE_SOURCE);
	/* window_pop_mode(main_win); */
	atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);
	return;
    }
    /* Timeline *tl = ACTIVE_TL; */
    ClipRef *cr = NULL;
    if (cr_opt) {
        cr = cr_opt;
    } else {
        cr = clipref_at_cursor();
    }
    if (!cr) return;
    void *clip = NULL;
    bool clip_recording = false;
    char *clip_name = NULL;
    int32_t clip_len;
    /* MIDIClip *mclip = NULL; */
    if (cr->type == CLIP_AUDIO) {
	clip = cr->source_clip;
	clip_recording = ((Clip *)cr->source_clip)->recording;
	clip_name = ((Clip *)cr->source_clip)->name;
	clip_len = ((Clip *)cr->source_clip)->len_sframes;
    } else if (cr->type == CLIP_MIDI) {
	clip = cr->source_clip;
	clip_recording = ((MIDIClip *)cr->source_clip)->recording;
	clip_name = ((MIDIClip *)cr->source_clip)->name;
	clip_len = ((Clip *)cr->source_clip)->len_sframes;
    } else {
	fprintf(stderr, "Error: unhandled clipref type (%d) in user_tl_laod_clip_at_cursor_to_src", cr->type);
	return;
    }
    if (cr && clip && !clip_recording && clip_len > 10) {
	session->source_mode.src_clip = clip;
	session->source_mode.src_in_sframes = aldr(&cr->start_in_clip);
	session->source_mode.src_play_pos_sframes = 0;
	session->source_mode.src_out_sframes = aldr(&cr->end_in_clip);
	session->source_mode.timeview.sample_frames_per_pixel =
	    (double)clip_len / session->source_mode.timeview.rect->w;
	session->source_mode.timeview.restrict_view = true;
	session->source_mode.timeview.view_min = 0;
	session->source_mode.timeview.view_max = clip_len - 1;
	session->source_mode.timeview.offset_left_sframes = 0;
	session->source_mode.timeview.max_sfpp = session->source_mode.timeview.sample_frames_per_pixel;
	/* fprintf(stdout, "Src clip name? %s\n", session->source_mode.src_clip->name); */
	/* txt_set_value_handle(proj->source_name_tb->text, session->source_mode.src_clip->name); */
	/* fprintf(stderr, "SFPP: %f\n", session->source_mode.timeview.sample_frames_per_pixel); */
	atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);
	PageEl *el = panel_area_get_el_by_id(session->gui.panels, "panel_source_clip_name_tb");
	Textbox *tb = (Textbox *)el->component;
	textbox_set_value_handle(tb, clip_name);
	panel_page_refocus(session->gui.panels, "Sample source", 1);
    }
}

void source_mode_deactivate()
{
    Session *session = session_get();
    session->source_mode.source_mode = false;
    window_extract_mode(main_win, MODE_SOURCE);
    /* window_pop_mode(main_win); */
}

void user_tl_activate_source_mode(void *nullarg)
{
    Session *session = session_get();
    if (!session->source_mode.source_mode) {
	if (session->source_mode.src_clip) {
	    session->source_mode.source_mode = true;
	    window_push_mode(main_win, MODE_SOURCE);
	    panel_page_refocus(session->gui.panels, "Sample source", 1);
	} else {
	    status_set_errstr("Load a clip to source before activating source mode");
	}
    } else {
	session->source_mode.source_mode = false;
	window_extract_mode(main_win, MODE_SOURCE);
	/* window_pop_mode(main_win); */
    }
    atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);

}

/* static int32_t get_drop_pos() */
/* { */
/*     double latency_est_ms = 44.0f; */
/*     struct timespec now; */
/*     clock_gettime(CLOCK_MONOTONIC, &now); */
/*     struct realtime_tick pb = session->audio_io.playback_conn->callback_time; */
/*     double elapsed_pb_chunk_ms = TIMESPEC_DIFF_MS(now, pb.ts); */
/*     int32_t tl_pos_now = pb.timeline_pos + (int32_t)((elapsed_pb_chunk_ms - latency_est_ms) * proj->sample_rate * session->playback.play_speed / 1000.0f); */
/*     return tl_pos_now; */
/* } */

static NEW_EVENT_FN(undo_drop, "Undo drop clip from source")
    ClipRef *cr = (ClipRef *)obj1;
    clipref_delete(cr);
}

static NEW_EVENT_FN(redo_drop, "Redo drop clip from source")
    ClipRef *cr = (ClipRef *)obj1;
    clipref_undelete(cr);
}

static NEW_EVENT_FN(dispose_forward_drop, "")
    ClipRef *cr = (ClipRef *)obj1;
    clipref_destroy_no_displace(cr);
}

void user_tl_drop_from_source(void *nullarg)
{
    Session *session = session_get();
    Timeline *tl = ACTIVE_TL;
    if (tl->num_tracks == 0) return;
    Track *track = timeline_selected_track(tl);
    if (!track) {
	status_set_errstr(NO_TRACK_ERRSTR);
	return;
    }
    if (session->source_mode.src_clip) {
	/* int32_t drop_pos = tl->play_pos_sframes - session->playback.play_speed * 2 * proj->chunk_size_sframes; */
	if (session->source_mode.src_in_sframes >= session->source_mode.src_out_sframes) return;
	int32_t drop_pos = tl->play_pos_sframes;
	/* int32_t drop_pos = get_drop_pos(); */
	/* ClipRef *cr = track_add_clipref(track, session->source_mode.src_clip, drop_pos, false); */
	ClipRef *cr = clipref_create(
	    track,
	    drop_pos,
	    CLIP_AUDIO,
	    session->source_mode.src_clip);
	if (!cr) return;
	astrr(&cr->start_in_clip, session->source_mode.src_in_sframes);
	astrr(&cr->end_in_clip, session->source_mode.src_out_sframes);
	clipref_reset(cr, true);
	struct drop_save current_drop = (struct drop_save){cr->source_clip, aldr(&cr->start_in_clip), aldr(&cr->end_in_clip)};
	/* struct drop_save drop_zero =  session->source_mode.saved_drops[0]; */
	/* fprintf(stdout, "Current: %p, %d, %d\nzero: %p, %d, %d\n", current_drop.clip, current_drop.in, current_drop.out, drop_zero.clip, drop_zero.in, drop_zero.out); */
	if (session->source_mode.num_dropped == 0 || memcmp(&current_drop, &(session->source_mode.saved_drops[0]), sizeof(struct drop_save)) != 0) {
	    for (int i=4; i>0; i--) {
		session->source_mode.saved_drops[i] = session->source_mode.saved_drops[i-1];
	    }
	    /* memcpy(session->source_mode.saved_drops + 1, session->source_mode.saved_drops, 3 * sizeof(struct drop_save)); */
	    session->source_mode.saved_drops[0] = (struct drop_save){cr->source_clip, aldr(&cr->start_in_clip), aldr(&cr->end_in_clip)};
	    if (session->source_mode.num_dropped <= 4) session->source_mode.num_dropped++;
	    /* fprintf(stdout, "MET condition, num dropped: %d\n", session->source_mode.num_dropped); */
	}
	atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);
	Value nullval = {.int_v = 0};
	user_event_push(
	    
	    undo_drop, redo_drop,
	    NULL, dispose_forward_drop,
	    (void *)cr, NULL,
	    nullval, nullval, nullval, nullval,
	    0, 0, false, false);
	    
    }
}

static void user_tl_drop_savedn_from_source(int n)
{
    Session *session = session_get();
    if (n < session->source_mode.num_dropped) {
	/* fprintf(stdout, "N: %d, num dropped: %d\n", n, session->source_mode.num_dropped); */
	Timeline *tl = ACTIVE_TL;
	if (tl->num_tracks == 0) return;
	Track *track = timeline_selected_track(tl);
	if (!track) return;
	struct drop_save drop = session->source_mode.saved_drops[n];
	if (!drop.clip) return;
	/* int32_t drop_pos = tl->play_pos_sframes - session->playback.play_speed * 2 * proj->chunk_size_sframes; */
	int32_t drop_pos = tl->play_pos_sframes;
	/* int32_t drop_pos = get_drop_pos(); */
	ClipRef *cr = clipref_create(track, drop_pos, CLIP_AUDIO, drop.clip);
	if (!cr) return;
	astrr(&cr->start_in_clip, drop.in);
	astrr(&cr->end_in_clip, drop.out);
	clipref_reset(cr, true);

	atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);
	Value nullval = {.int_v = 0};
	user_event_push(
	    
	    undo_drop, redo_drop,
	    NULL, dispose_forward_drop,
	    (void *)cr, NULL,
	    nullval, nullval, nullval, nullval,
	    0, 0, false, false);
	/* ClipRef *cr = track_create_clip_ref(track, drop.cr->clip,  */
    }
}

void user_tl_drop_saved1_from_source(void *nullarg)
{
    user_tl_drop_savedn_from_source(1);
}
void user_tl_drop_saved2_from_source(void *nullarg)
{
    user_tl_drop_savedn_from_source(2);
}
void user_tl_drop_saved3_from_source(void *nullarg)
{
    user_tl_drop_savedn_from_source(3);
}
void user_tl_drop_saved4_from_source(void *nullarg)
{
    user_tl_drop_savedn_from_source(4);
}

static int new_tl_submit_form(void *mod_v, void *target)
{
    Session *session = session_get();
    Modal *mod = (Modal *)mod_v;
    for (uint8_t i=0; i<mod->num_els; i++) {
	ModalEl *el = mod->els[i];
	if (el->type == MODAL_EL_TEXTENTRY) {
	    project_reset_tl_label(&session->proj);
	    break;
	}
    }
    window_pop_modal(main_win);
    atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);
    return 0;
}

void user_tl_add_new_timeline(void *nullarg)
{
    Session *session = session_get();
    if (session->playback.recording) transport_stop_recording(); else  transport_stop_playback();
    
    ACTIVE_TL->track_area->hidden = true;
    int new_index = project_add_timeline(&session->proj, "New Timeline");
    /* project_reset_tl_label(&session->proj); */
    timeline_switch(new_index);
    timeline_add_track(ACTIVE_TL, 0);
    Layout *mod_lt = layout_add_child(main_win->layout);
    layout_set_default_dims(mod_lt);
    Modal *mod = modal_create(mod_lt);
    modal_add_header(mod, "Create new timeline:", &colors.light_grey, 5);
    modal_add_textentry(
	mod,
	ACTIVE_TL->name,
	MAX_NAMELENGTH,
	txt_name_validation,
	NULL, NULL);
    modal_add_button(mod, "Create", new_tl_submit_form);
    mod->submit_form = new_tl_submit_form;
    window_push_modal(main_win, mod);
    modal_reset(mod);
    modal_move_onto(mod);
    atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);
}

void user_tl_previous_timeline(void *nullarg)
{
    Session *session = session_get();
    if (session->proj.active_tl_index > 0) {
	if (session->playback.recording) transport_stop_recording(); else  transport_stop_playback();
	timeline_switch(session->proj.active_tl_index - 1);
    } else {
	status_set_errstr("No timeline to the left.");
    }
}

void user_tl_next_timeline(void *nullarg)
{
    Session *session = session_get();
    if (session->proj.active_tl_index < session->proj.num_timelines - 1) {
	if (session->playback.recording) transport_stop_recording(); else  transport_stop_playback();

	timeline_switch(session->proj.active_tl_index + 1);
	/* ACTIVE_TL->layout->hidden = true; */
	/* proj->active_tl_index++; */
	/* ACTIVE_TL->layout->hidden = false; */
	/* project_reset_tl_label(proj); */
	/* timeline_reset_full(ACTIVE_TL); */
	/* ACTIVE_TL->needs_redraw = true; */
    } else {
	status_set_errstr("No timeline to the right. Create new with A-t");
    }
}

void user_tl_delete_timeline(void *nullarg)
{
    Session *session = session_get();
    Timeline *tl = ACTIVE_TL;
    timeline_delete(tl, false);
}


/* void _____user_global_save_project(void *) */
/* { */
/*     fprintf(stdout, "user_global_save\n"); */
/*     Layout *mod_lt = layout_add_child(main_win->layout); */
/*     layout_set_default_dims(mod_lt); */
/*     Modal *save_as = modal_create(mod_lt); */
/*     modal_add_header(save_as, "Save as:", &colors.light_grey, 3); */
/*     modal_add_header(save_as, "Project name:", &colors.light_grey, 5); */
/*     modal_add_textentry(save_as, proj->name); */
/*     modal_add_p(save_as, "\t\t|\t\t<tab>\tv\t\t|\t\t\tS-p\t^\t\t|\t\tC-<ret>\tSubmit (save as)\t\t|", &colors.black); */
/*     /\* modal_add_op(save_as, "\t\t(type <ret> to accept name)", &colors.light_grey); *\/ */
/*     modal_add_header(save_as, "Project location:", &colors.light_grey, 5); */
/*     modal_add_dirnav(save_as, DIRPATH_SAVED_PROJ, dir_to_tline_filter_save); */
/*     save_as->submit_form = submit_save_as_form; */
/*     window_push_modal(main_win, save_as); */
/*     modal_reset(save_as); */
/*     /\* fprintf(stdout, "about to call move onto\n"); *\/ */
/*     modal_move_onto(save_as); */
/* } */

static int submit_save_wav_form(void *mod_v, void *target)
{
    Modal *modal = (Modal *)mod_v;
    char *name;
    char *dirpath;
    ModalEl *el;
    for (uint8_t i=0; i<modal->num_els; i++) {
	switch ((el = modal->els[i])->type) {
	case MODAL_EL_TEXTENTRY:
	    name = ((TextEntry *)el->obj)->tb->text->display_value;
	    break;
	case MODAL_EL_DIRNAV: {
	    DirNav *dn = (DirNav *)el->obj;
	    /* DirPath *dir = (DirPath *)dn->lines->items[dn->current_line]->obj; */
	    dirpath = dn->current_path_tb->text->value_handle;
	    break;
	}
	default:
	    break;
	}
    }
    char buf[255];
    memset(buf, '\0', sizeof(buf));
    strcat(buf, dirpath);
    strcat(buf, "/");
    strcat(buf, name);
    IOFileType t = io_write_file(buf, IO_FILE_AUDIO, false, NULL);
    
    /* Return OK */
    if (t == IO_FILE_AUDIO) {
	io_set_default_dir(IO_DIR_EXPORT, dirpath);
	window_pop_modal(main_win);
    } else if (t == IO_FILE_NO_OVERWRITE) {
        status_set_alertstr("File write canceled");
    } else {
	status_set_errstr("Unable to write file \"%s\"", dirpath);
    }

    atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);

    return 0;
}

void user_tl_write_mixdown_to_wav(void *nullarg)
{
    Session *session = session_get();
    Layout *mod_lt = layout_add_child(main_win->layout);
    layout_set_default_dims(mod_lt);
    Modal *save_wav = modal_create(mod_lt);
    modal_add_header(save_wav, "Export WAV", &colors.light_grey, 3);
    modal_add_p(save_wav, "Export a mixdown of the current timeline, from the in-mark to the out-mark, in .wav format.", &colors.light_grey);
    modal_add_header(save_wav, "Filename:", &colors.light_grey, 5);
    static char wavfilename[MAX_NAMELENGTH];
    /* char *wavfilename = malloc(sizeof(char) * 255); */
    int i=0;
    char c;
    while ((c = session->proj.name[i]) != '.' && c != '\0') {
	wavfilename[i] = c;
	i++;
    }
    wavfilename[i] = '\0';
    strcat(wavfilename, ".wav");
    modal_add_textentry(
	save_wav,
	wavfilename,
	MAX_NAMELENGTH,
	txt_name_validation,
	file_ext_completion_wav,
	NULL);
    
    modal_add_p(save_wav, "\t\t|\t\t<tab>\tv\t\t|\t\t\tS-<tab>\t^\t\t|\t\tC-<ret>\tSubmit (save as)\t\t|", &colors.light_grey);
    /* modal_add_op(save_wav, "\t\t(type <ret> to accept name)", &colors.light_grey); */
    modal_add_header(save_wav, "Location:", &colors.light_grey, 5);
    modal_add_dirnav(save_wav, io_get_default_dir(IO_DIR_EXPORT), dir_to_tline_filter_save);
    modal_add_button(save_wav, "Save .wav file", submit_save_wav_form);
    /* save_as->submit_form = submit_save_as_form; */
    save_wav->submit_form = submit_save_wav_form;
    window_push_modal(main_win, save_wav);
    modal_reset(save_wav);
    /* fprintf(stdout, "about to call move onto\n"); */
    modal_move_onto(save_wav);
}


/* Deprecated; replaced by user_tl_cliprefs_delete */
/* void DEPRECATED_user_tl_cliprefs_destroy(void *nullarg) */
/* { */
/*     Session *session = session_get(); */
/*     Timeline *tl = ACTIVE_TL; */
/*     if (tl) { */
/* 	timeline_destroy_grabbed_cliprefs(tl); */
/*     } */
/*     if (session->dragging) { */
/* 	status_stat_drag(); */
/*     } */
/*     tl->needs_redraw = true; */
/* } */

void user_tl_delete_generic(void *nullarg)
{
    Session *session = session_get();
    TabView *tv;
    if ((tv = main_win->active_tabview) && strncmp(tv->title, "Effects", 7) == 0) {
	Page *active = tv->tabs[tv->current_tab];
	Effect *e = active->linked_obj;
	status_cat_callstr(" effect");
	effect_delete(e, false);
	return;
    }
    if (session->playback.recording) transport_stop_recording();
    Timeline *tl = ACTIVE_TL;
    Track *t;
    ClickTrack *ct;
    if ((t = timeline_selected_track(tl)) && TRACK_AUTO_SELECTED(t)) {
	if (automation_handle_delete(t->automations[t->selected_automation])) {
	    atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);
	    return;
	}
    } else if (tl->dragging_keyframe) {
	status_cat_callstr(" selected keyframe");
	keyframe_delete(tl->dragging_keyframe);
	tl->dragging_keyframe = NULL;
	atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);
	return;
    } else if ((ct = timeline_selected_click_track(tl))) {
	click_track_delete_segment_at_cursor(ct);
	status_cat_callstr(" click track segment");
    } else {
	/* if (tl->dragging_keyframe) { */
	/* 	keyframe_delete(tl->dragging_keyframe); */
	/* 	tl->dragging_keyframe = NULL; */
	/* 	return; */
	/* } */
	if (tl) {
	    status_cat_callstr(" grabbed clip(s)");
	    timeline_delete_grabbed_cliprefs(tl);
	}
	if (session->dragging) {
	    status_stat_drag();
	}
    }
    atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);
}


void user_tl_audio_routes_out_open_page(void *track_opt)
{
    Track *track;
    if (track_opt) {
        track = track_opt;
    } else {
        Session *session = session_get();
        track = timeline_selected_track(ACTIVE_TL);
    }
    if (track) 
	route_page_open(track, true);
}
void user_tl_audio_routes_in_open_page(void *track_opt)
{
    Track *track;
    if (track_opt) {
        track = track_opt;
    } else {
        Session *session = session_get();
        track = timeline_selected_track(ACTIVE_TL);
    }
    if (track) 
	route_page_open(track, false);
}
void user_tl_audio_route_out_quick_add(void *track_opt)
{
    Track *track;
    if (track_opt) {
        track = track_opt;
    } else {
        Session *session = session_get();
        track = timeline_selected_track(ACTIVE_TL);
    }
    if (track) 
	route_quick_add(track, false);

}
void user_tl_audio_route_in_quick_add(void *track_opt)
{
    Track *track;
    if (track_opt) {
        track = track_opt;
    } else {
        Session *session = session_get();
        track = timeline_selected_track(ACTIVE_TL);
    }
    if (track) 
	route_quick_add(track, true);
}


void user_tl_activate_mqwert(void *nullarg)
{
    mqwert_activate();
}
void user_tl_insert_jlily(void *nullarg)
{
    timeline_add_jlily();
}

void user_tl_lock_view_to_playhead(void *nullarg)
{
    Session *session = session_get();
    session->playback.lock_view_to_playhead = !session->playback.lock_view_to_playhead;
}

/* END TL */

/* source mode */

void user_source_play(void *nullarg)
{
    Session *session = session_get();
    float src_play_speed = shared_float_read(&session->source_mode.src_play_speed);
    if (src_play_speed <= 0.0f) {
	float playspeed = playspeed_at_zoom(&session->source_mode.timeview, 1.0);
	/* if (session->source_mode.timeview.sample_frames_per_pixel < SFPP_THRESHOLD) { */
	/*     timeline_play_speed_set(session->source_mode.timeview.sample_frames_per_pixel / 100); */
	/* } else { */
	/*     timeline_play_speed_set(1.0); */
	/* } */
	/* timeline_play_speed_set(playspeed); */
	/* session->source_mode.src_play_speed = 1.0f; */
        shared_float_write(&session->source_mode.src_play_speed, playspeed);
	transport_start_playback();
    } else {
        shared_float_write(&session->source_mode.src_play_speed, src_play_speed * 2.0f);
	status_stat_playspeed();
    }
}

void user_source_pause(void *nullarg)
{
    Session *session = session_get();
    shared_float_write(&session->source_mode.src_play_speed, 0.0f);
    transport_stop_playback();
}

void user_source_rewind(void *nullarg)
{
    Session *session = session_get();
    float src_play_speed = shared_float_read(&session->source_mode.src_play_speed);
    if (src_play_speed >= 0.0f) {
	float playspeed = playspeed_at_zoom(&session->source_mode.timeview, -1.0);
        shared_float_write(&session->source_mode.src_play_speed, playspeed);
	transport_start_playback();
    } else {
        shared_float_write(&session->source_mode.src_play_speed, src_play_speed * 2);
	status_stat_playspeed();
    }
}

void user_source_play_slow(void *nullarg)
{
    Session *session = session_get();
    float playspeed = playspeed_at_zoom(&session->source_mode.timeview, SLOW_PLAYBACK_SPEED);
    shared_float_write(&session->source_mode.src_play_speed, playspeed);
    status_stat_playspeed();
    transport_start_playback();
}

void user_source_rewind_slow(void *nullarg)
{
    Session *session = session_get();
    /* session->source_mode.src_play_speed = -1 * SLOW_PLAYBACK_SPEED; */
    float playspeed = playspeed_at_zoom(&session->source_mode.timeview, -SLOW_PLAYBACK_SPEED);
    shared_float_write(&session->source_mode.src_play_speed, playspeed);
    /* fprintf(stderr, "Src playspeed (rewind): %f\n", playspeed); */
    status_stat_playspeed();
    transport_start_playback();
}

void user_source_set_in_mark(void *nullarg)
{
    Session *session = session_get();
    Timeline *tl = ACTIVE_TL;
    transport_set_mark(tl, true);
}

void user_source_set_out_mark(void *nullarg)
{
    Session *session = session_get();
    Timeline *tl = ACTIVE_TL;
    transport_set_mark(tl, false);
}

void user_source_zoom_in(void *nullarg)
{
    Session *session = session_get();
    timeview_rescale(&session->source_mode.timeview, 1.2, false, (SDL_Point){0});
    atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);
}

void user_source_zoom_out(void *nullarg)
{
    Session *session = session_get();
    timeview_rescale(&session->source_mode.timeview, 0.8, false, (SDL_Point){0});
}

void user_source_move_left(void *nullarg)
{
    Session *session = session_get();
    timeview_scroll_horiz(&session->source_mode.timeview, TL_DEFAULT_XSCROLL * -1);
    int rectify;
    if ((rectify = session->source_mode.timeview.offset_left_sframes) < 0) {
	timeview_scroll_horiz(&session->source_mode.timeview, rectify * -1);
    }
}

void user_source_move_right(void *nullarg)
{
    Session *session = session_get();
    TimeView *tv = &session->source_mode.timeview;
    timeview_scroll_horiz(tv, TL_DEFAULT_XSCROLL);
}


void user_modal_next(void *nullarg)
{
    if (main_win->num_modals == 0) {
	return;
    }
    Modal *modal = main_win->modals[main_win->num_modals - 1];
    modal_next(modal);
}

void user_modal_previous(void *nullarg)
{
    if (main_win->num_modals == 0) {
	return;
    }
    Modal *modal = main_win->modals[main_win->num_modals - 1];
    modal_previous(modal);
}

void user_modal_next_escape(void *nullarg)
{
    if (main_win->num_modals == 0) {
	return;
    }
    Modal *modal = main_win->modals[main_win->num_modals - 1];
    modal_next_escape(modal);
}

void user_modal_previous_escape(void *nullarg)
{
    if (main_win->num_modals == 0) {
	return;
    }
    Modal *modal = main_win->modals[main_win->num_modals - 1];
    modal_previous_escape(modal);

}

void user_modal_select(void *nullarg)
{
    if (main_win->num_modals == 0) {
	return;
    }
    Modal *modal = main_win->modals[main_win->num_modals - 1];
    modal_select(modal);
}

void user_modal_left(void *nullarg)
{
    if (main_win->num_modals == 0) {
	return;
    }
    Modal *modal = main_win->modals[main_win->num_modals - 1];
    modal_left(modal);
}

void user_modal_right(void *nullarg)
{
    if (main_win->num_modals == 0) {
	return;
    }
    Modal *modal = main_win->modals[main_win->num_modals - 1];
    modal_right(modal);
}



void user_modal_dismiss(void *nullarg)
{
    while (main_win->num_menus > 0) {
	window_pop_menu(main_win);
    }
    if (main_win->num_modals == 0) return;
    Modal *m = main_win->modals[main_win->num_modals - 1];
    if (m->x->action) m->x->action(NULL, NULL);
    /* window_pop_modal(main_win); */
}

void user_modal_submit_form(void *nullarg)
{
    fprintf(stdout, "submit form\n");
    if (main_win->num_modals == 0) {
	return;
    }
    Modal *modal = main_win->modals[main_win->num_modals - 1];
    modal_submit_form(modal);
}

void user_text_edit_escape(void *nullarg)
{
    Session *session = session_get();
    if (main_win->txt_editing) {
	txt_stop_editing(main_win->txt_editing);
    } else {
	window_extract_mode(main_win, MODE_TEXT_EDIT);
	/* window_pop_mode(main_win); */
    }
    Timeline *tl = ACTIVE_TL;
    timeline_reset(tl, false);

    /* In modals / tabview, push a new tab keypress to move up or down through fields */
    /* fprintf(stderr, "ESCAPE TEXT EDIT!! TOP MODE: %d\n", TOP_MODE); */
    if (TOP_MODE == MODE_MODAL || TOP_MODE == MODE_TABVIEW) {
	/* fprintf(stderr, "PUSH\n"); */
	SDL_Event e;
	e.type = SDL_KEYDOWN;
	e.key.keysym.scancode = SDL_SCANCODE_TAB;
	e.key.keysym.sym = '\t';

	SDL_PushEvent(&e);

	e.type = SDL_KEYUP;
	e.key.keysym.scancode = SDL_SCANCODE_TAB;
	e.key.keysym.sym = '\t';

	SDL_PushEvent (&e);
    }
}

void user_text_edit_full_escape(void *nullarg)
{
    Session *session = session_get();
    if (main_win->txt_editing) {
	txt_stop_editing(main_win->txt_editing);
    }
    Timeline *tl = ACTIVE_TL;
    timeline_reset(tl, false);

}

void user_text_edit_backspace(void *nullarg)
{
    if (main_win->txt_editing) {
	txt_edit_backspace(main_win->txt_editing);
    }
}

void user_text_edit_cursor_left(void *nullarg)
{
    if (main_win->txt_editing) {
	txt_edit_move_cursor(main_win->txt_editing, true);
    }

}

void user_text_edit_cursor_right(void *nullarg)
{
    if (main_win->txt_editing) {
	txt_edit_move_cursor(main_win->txt_editing, false);
    }
}

void user_text_edit_select_all(void *nullarg)
{
    if (main_win->txt_editing) {
	txt_edit_select_all(main_win->txt_editing);
    }
}

void user_tabview_next_escape(void *nullarg)
{
    TabView *tv = main_win->active_tabview;
    Page *page = NULL;
    if (tv) {
	page = tv->tabs[tv->current_tab];
    } else {
	page = main_win->active_page;
    }
    if (page) {
	page_next_escape(page);
    }
}

void user_tabview_previous_escape(void *nullarg)
{
    TabView *tv = main_win->active_tabview;
    Page *page = NULL;
    if (tv) {
	page = tv->tabs[tv->current_tab];
    } else {
	page = main_win->active_page;
    }
    if (page) {
	page_previous_escape(page);
    }
}

void user_tabview_enter(void *nullarg)
{
    TabView *tv = main_win->active_tabview;
    Page *page = NULL;
    if (tv) {
	page = tv->tabs[tv->current_tab];
    } else {
	page = main_win->active_page;
    }
    if (page) {
	page_enter(page);
    }
}

void user_tabview_left(void *nullarg)
{
    TabView *tv = main_win->active_tabview;
    Page *page = NULL;
    if (tv) {
	page = tv->tabs[tv->current_tab];
    } else {
	page = main_win->active_page;
    }
    if (page) {
	page_left(page);
    }
}

void user_tabview_right(void *nullarg)
{
    TabView *tv = main_win->active_tabview;
    Page *page = NULL;
    if (tv) {
	page = tv->tabs[tv->current_tab];
    } else {
	page = main_win->active_page;
    }
    if (page) {
	page_right(page);
    }
}

void user_tabview_next_tab(void *nullarg)
{
     TabView *tv = main_win->active_tabview;
     if (tv) {
	 tabview_next_tab(tv);
     }
}


void user_tabview_previous_tab(void *nullarg)
{
     TabView *tv = main_win->active_tabview;
     if (tv) {
	 tabview_previous_tab(tv);
     }
}

void user_tabview_move_current_tab_left(void *nullarg)
{
     TabView *tv = main_win->active_tabview;
     if (tv) {
	 tabview_move_current_tab_left(tv);
     }
}

void user_tabview_move_current_tab_right(void *nullarg)
{
     TabView *tv = main_win->active_tabview;
     if (tv) {
	 tabview_move_current_tab_right(tv);
     }
}

void user_tabview_escape(void *nullarg)
{
    if (main_win->active_tabview) {
	tabview_close(main_win->active_tabview);
	return;
    } else {
	window_extract_mode(main_win, MODE_TABVIEW);
	/* window_pop_mode(main_win); */
    }
}

void user_autocomplete_next(void *nullarg)
{
    if (!main_win->ac_active) {
	fprintf(stderr, "Error: in AC mode without active ac\n");
	window_extract_mode(main_win, MODE_AUTOCOMPLETE_LIST);
	/* window_pop_mode(main_win); */
	return;
    }

    AutoCompletion *ac = &main_win->ac;
    autocompletion_reset_selection(ac, ac->selection + 1);
}
void user_autocomplete_previous(void *nullarg)
{
    if (!main_win->ac_active) {
	fprintf(stderr, "Error: in AC mode without active ac\n");
	window_extract_mode(main_win, MODE_AUTOCOMPLETE_LIST);
	/* window_pop_mode(main_win); */
	return;
    }

    AutoCompletion *ac = &main_win->ac;
    autocompletion_reset_selection(ac, ac->selection - 1);
}

void user_autocomplete_escape(void *nullarg)
{
    autocompletion_escape();
}

void user_autocomplete_select(void *nullarg)
{
    if (!main_win->ac_active) {
	fprintf(stderr, "Error: in AC mode without active ac\n");
	window_extract_mode(main_win, MODE_AUTOCOMPLETE_LIST);
	/* window_pop_mode(main_win); */
	return;
    }
    /* user_autocomplete_escape(NULL); */
    AutoCompletion *ac = &main_win->ac;
    autocompletion_select(ac);
}

void user_midi_qwerty_escape(void *nullarg)
{
    Session *session = session_get();
    if (session->playback.recording) transport_stop_recording();
    mqwert_deactivate();
}

void user_midi_qwerty_octave_up(void *nullarg)
{
    mqwert_octave(1);
}
void user_midi_qwerty_octave_down(void *nullarg)
{
    mqwert_octave(-1);
}
void user_midi_qwerty_transpose_up(void *nullarg)
{
    mqwert_transpose(1);
}
void user_midi_qwerty_transpose_down(void *nullarg)
{
    mqwert_transpose(-1);
}
void user_midi_qwerty_velocity_up(void *nullarg)
{
    mqwert_velocity(1);
}
void user_midi_qwerty_velocity_down(void *nullarg)
{
    mqwert_velocity(-1);
}



/* NOTE FUNCTIONS */
static void mqwert_key(char key)
{
    mqwert_handle_key(key, false);
}

void user_midi_qwerty_c1(void *nullarg)
{
    mqwert_key('a');
}

void user_midi_qwerty_cis1(void *nullarg)
{
    mqwert_key('w');
}

void user_midi_qwerty_d1(void *nullarg)
{
    mqwert_key('s');
}

void user_midi_qwerty_dis(void *nullarg)
{
    mqwert_key('e');
}

void user_midi_qwerty_e(void *nullarg)
{
    mqwert_key('d');
}

void user_midi_qwerty_f(void *nullarg)
{
    mqwert_key('f');
}

void user_midi_qwerty_fis(void *nullarg)
{
    mqwert_key('t');
}

void user_midi_qwerty_g(void *nullarg)
{
    mqwert_key('g');
}

void user_midi_qwerty_gis(void *nullarg)
{
    mqwert_key('y');
}

void user_midi_qwerty_a(void *nullarg)
{
    mqwert_key('h');
}

void user_midi_qwerty_ais(void *nullarg)
{
    mqwert_key('u');
}

void user_midi_qwerty_b(void *nullarg)
{
    mqwert_key('j');
}

void user_midi_qwerty_c2(void *nullarg)
{
    mqwert_key('k');
}

void user_midi_qwerty_cis2(void *nullarg)
{
    mqwert_key('o');
}

void user_midi_qwerty_d2(void *nullarg)
{
    mqwert_key('l');
}

void user_midi_qwerty_dis2(void *nullarg)
{
    mqwert_key('p');
}

void user_midi_qwerty_e2(void *nullarg)
{
    mqwert_key(';');
}

void user_midi_qwerty_f2(void *nullarg)
{
    mqwert_key('\'');
}


/* Piano Roll */


void user_piano_roll_escape(void *nullarg)
{
    piano_roll_deactivate();
}

void user_piano_roll_zoom_in(void *nullarg)
{
    piano_roll_zoom_in();
}

void user_piano_roll_zoom_out(void *nullarg)
{
    piano_roll_zoom_out();
}

void user_piano_roll_move_left(void *nullarg)
{
    piano_roll_move_view_left();
}

void user_piano_roll_move_right(void *nullarg)
{
    piano_roll_move_view_right();
}

void user_piano_roll_note_up(void *nullarg)
{
    piano_roll_move_note_selector(1);
}

void user_piano_roll_note_down(void *nullarg)
{
    piano_roll_move_note_selector(-1);
}

void user_piano_roll_note_up_octave(void *nullarg)
{
    piano_roll_move_note_selector(12);
}

void user_piano_roll_note_down_octave(void *nullarg)
{
    piano_roll_move_note_selector(-12);
}

void user_piano_roll_vel_up(void *nullarg)
{
    piano_roll_adj_velocity(PIANO_ROLL_VEL_ADJ_AMT);
}

void user_piano_roll_vel_down(void *nullarg)
{
    piano_roll_adj_velocity(-PIANO_ROLL_VEL_ADJ_AMT);
}


void user_piano_roll_forward_dur(void *nullarg)
{
    piano_roll_forward_dur();
}

void user_piano_roll_back_dur(void *nullarg)
{
    piano_roll_back_dur();
}

void user_piano_roll_next_note(void *nullarg)
{
    piano_roll_next_note();
}

void user_piano_roll_prev_note(void *nullarg)
{
    piano_roll_prev_note();
}

void user_piano_roll_up_note(void *nullarg)
{
    piano_roll_up_note();
}

void user_piano_roll_down_note(void *nullarg)
{
    piano_roll_down_note();
}

void user_piano_roll_dur_shorter(void *nullarg)
{
    piano_roll_dur_shorter();
}

void user_piano_roll_dur_longer(void *nullarg)
{
    piano_roll_dur_longer();
}

void user_piano_roll_insert_note(void *nullarg)
{
    piano_roll_insert_note(true);
}

void user_piano_roll_insert_rest(void *nullarg)
{
    piano_roll_insert_rest();
}

void user_piano_roll_grab_ungrab(void *nullarg)
{
    piano_roll_grab_ungrab();
}

void user_piano_roll_grab_and_drag(void *nullarg)
{
    piano_roll_grab_and_drag();
}


void user_piano_roll_grab_note_left_edge(void *nullarg)
{
    piano_roll_grab_left_edge();
}

void user_piano_roll_grab_note_right_edge(void *nullarg)
{
    piano_roll_grab_right_edge();
}


void user_piano_roll_grab_marked_range(void *nullarg)
{
    piano_roll_grab_marked_range();
}

void user_piano_roll_toggle_tie(void *nullarg)
{
    piano_roll_toggle_tie();
}

void user_piano_roll_toggle_chord_mode(void *nullarg)
{
    piano_roll_toggle_chord_mode();
}

void user_piano_roll_delete(void *nullarg)
{
    piano_roll_delete();
}

void user_piano_roll_play_grabbed_notes(void *nullarg)
{
    piano_roll_play_grabbed_notes();
}

void user_piano_roll_quantize(void *nullarg)
{
    piano_roll_quantize();
}

void user_piano_roll_adj_quantize_amt(void *nullarg)
{
    piano_roll_adj_quantize_amt();
}

