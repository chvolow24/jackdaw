/*****************************************************************************************************************
  Jackdaw | https://jackdaw-audio.net/ | a free, keyboard-focused DAW | built on SDL (https://libsdl.org/)
******************************************************************************************************************

  Copyright (C) 2023-2026 Charlie Volow
  
  Jackdaw is licensed under the GNU General Public License.

*****************************************************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include "atomic.h"
#include "audio_clip.h"
#include "clipref.h"
#include "compressor.h"
#include "consts.h"
#include "delay_line.h"
#include "effect.h"
#include "eq.h"
#include "fir_filter.h"
#include "jdaw_ffmpeg.h"
#include "log.h"
#include "midi_clip.h"
#include "midi_file.h"
#include "midi_io.h"
#include "pitch_shifter.h"
#include "project.h"
#include "route.h"
#include "schroeder.h"
#include "session.h"
#include "tempo.h"
#include "transport.h"
#include "type_serialize.h"
#include "loading.h"
#include "vibrato.h"

#define OLD_FLOAT_SER_W 16

extern bool SYS_BYTEORDER_LE;
extern const char *jackdaw_version;
/* extern JDAW_Color black; */
/* extern JDAW_Color white; */

const static char hdr_jdaw[] = "JDAW";
const static char hdr_version[] = " VERSION";
const static char hdr_clip[] = "CLIP";
const static char hdr_mclip[] = "MCLIP";
const static char hdr_timeline[] = "TIMELINE";
const static char hdr_track[] = "TRCK";
const static char hdr_clipref[] = "CLIPREF";
const static char hdr_data[] = "data";
const static char hdr_auto[] = "AUTO";
const static char hdr_keyf[] = "KEYF";
const static char hdr_click[] = "CLCK";
const static char hdr_click_segm[] = "CTSG";
const static char hdr_trck_efct[] = "EFCT";
const static char hdr_trck_synth[] = "SYNTH";
const static char hdr_aud_rt[] = "AUDRT";

const static char current_file_spec_version[] = "00.27";

static char read_file_spec_version[6];
bool read_file_version_older_than(const char *cmp_version)
{
    return strncmp(read_file_spec_version, cmp_version, 5) < 0;       
}
bool read_file_version_at_or_above(const char *cmp_version)
{
    return !read_file_version_older_than(cmp_version);
}

static void debug_print_bytes_around(FILE *f)
{
    char errbuf[32];
    fseek(f, -4, SEEK_CUR);
    fread(errbuf, 1, 31, f);
    for (int i=0; i<32; i++) {
	if (errbuf[i] == '\0') errbuf[i] = '_';
    }
    errbuf[31] = '\0';
    fprintf(stderr, "BYTES AROUND: %s\n", errbuf);
}

/**********************************************/
/******************** WRITE *******************/
/**********************************************/


static void jdaw_write_clip(FILE *f, Clip *clip, int index);
static void jdaw_write_midi_clip(FILE *f, MIDIClip *clip);
static void jdaw_write_timeline(FILE *f, Timeline *tl);

static Project *proj;

/* return 0 on success, negative on error */
int jdaw_write_project(FILE *f) 
{
    Session *session = session_get();
    proj = &session->proj;
    if (!proj) {
        fprintf(stderr, "No project to save. Exiting.\n");
        return -1;
    }    

    session_set_loading_screen("Saving project", "Writing project settings...", true);
    
    fwrite(hdr_jdaw, 1, 4, f);
    fwrite(hdr_version, 1, 8, f);
    fwrite(current_file_spec_version, 1, 5, f);
    uint8_t namelen = strlen(proj->name);
    fwrite(&namelen, 1, 1, f);
    fwrite(proj->name, 1, namelen, f);
    /* fwrite(&nullterm, 1, 1, f); */
    /* fwrite(&proj->channels, 1, 1, f); */
    uint8_ser(f, &proj->channels);

    uint32_ser_le(f, &proj->sample_rate);
    uint16_ser_le(f, &proj->chunk_size_sframes);
    uint16_ser_le(f, (uint16_t *)&proj->fmt);
    uint16_t num_clips = 0;
    for (uint16_t i=0; i<proj->num_clips; i++) {
	if (proj->clips[i]->num_refs > 0) num_clips++;
    }
    uint16_ser_le(f, &num_clips);
    
    uint16_t num_midi_clips = 0;
    for (uint16_t i=0; i<proj->num_midi_clips; i++) {
	if (proj->midi_clips[i]->num_refs > 0) num_midi_clips++;
    }

    uint16_ser_le(f, &num_midi_clips);
    uint8_ser(f, &proj->num_timelines);
    /* fwrite(&proj->num_timelines, 1, 1, f); */

    session_loading_screen_update("Writing clip data...", 0.2);
    /* fprintf(stderr, "Serializing %d audio clips...\n", proj->num_clips); */
    for (uint16_t i=0; i<proj->num_clips; i++) {
	session_loading_screen_update(NULL, 0.1 + 0.8 * (float)i/proj->num_clips);
	if (proj->clips[i]->num_refs > 0) {
	    jdaw_write_clip(f, proj->clips[i], i);
	}
    }
    session_loading_screen_update("Writing MIDI clips...", 0.2);
    for (uint16_t i=0; i<proj->num_midi_clips; i++) {
	session_loading_screen_update(NULL, 0.1 + 0.8 * (float)i/proj->num_midi_clips);
	if (proj->midi_clips[i]->num_refs > 0) {
	    jdaw_write_midi_clip(f, proj->midi_clips[i]);
	}
    }
    session_loading_screen_update("Writing timelines...", 0.9);
    /* fprintf(stderr, "\t...done.\nSerializing %d timelines...\n", proj->num_timelines); */
    for (uint8_t i=0; i<proj->num_timelines; i++) {
	jdaw_write_timeline(f, proj->timelines[i]);
    }
    /* fprintf(stderr, "\t...done.\n"); */
    /* fwrite(&(proj->tl->num_tracks), 1, 1, f); */
    /* for (uint8_t i=0; i<proj->tl->num_tracks; i++) { */
        /* write_track_to_jdaw(f, proj->tl->tracks[i]); */
    /* } */
    session_set_proj_save_point();
    /* session->last_save_point_next_undo_id = session->history.next_undo ? session->history.next_undo->id : -1; */
    session_loading_screen_deinit();
    return 0;
}

static void jdaw_write_clip(FILE *f, Clip *clip, int index)
{
    fwrite(hdr_clip, 1, 4, f);
    uint8_t namelen = strlen(clip->name);
    uint8_ser(f, &namelen);
    fwrite(&clip->name, 1, namelen, f);
    uint8_t index_8 = (uint8_t)index;
    uint8_ser(f, &index_8);
    uint8_ser(f, &clip->channels);
    uint32_t len_sframes = clip->len_sframes;
    uint32_ser_le(f, &len_sframes);

    fwrite(hdr_data, 1, 4, f);
    /* uint8_t *data = NULL; */
    /* size_t data_size = 0; */
    /* if (encode_flac(clip->L, len_sframes, PROJ_AUDIO_32, &data, &data_size) != 0) { */
    /*     exit(1); */
    /* } */
    void *resample_ctx = resample_96_to_48_create_ctx();
    if (!clip->flac_stream_mmap_L) {
        clip_create_or_update_mmap(clip, resample_ctx);
    }
    
    float_ser40_le(f, clip->flac_stream_gain_L);
    uint32_t data_size_u32 = clip->flac_stream_size_L;
    uint32_ser_le(f, &data_size_u32);
    fwrite(clip->flac_stream_mmap_L, 1, clip->flac_stream_size_L, f);
    if (clip->channels > 1) {
        float_ser40_le(f, clip->flac_stream_gain_R);
        data_size_u32 = clip->flac_stream_size_R;
        uint32_ser_le(f, &data_size_u32);
        fwrite(clip->flac_stream_mmap_R, 1, clip->flac_stream_size_R, f);
    }
    

    /* Write clip sample data */
    /* uint32_t len_samples = clip->len_sframes * clip->channels; */
    /* int16_t *clip_samples = malloc(sizeof(int16_t) * len_samples); */
    /* if (!clip_samples) { */
    /*     fprintf(stderr, "Error: unable to allocate space for clip_samples\n"); */
    /*     exit(1); */
    /* } */
    /* if (clip->channels == 2) { */
    /*     for (uint32_t i=0; i<len_samples; i+=2) { */
    /*         clip_samples[i] = clip_float_sample(clip->L[i/2]) * INT16_MAX; */
    /*         clip_samples[i+1] = clip_float_sample(clip->R[i/2]) * INT16_MAX; */
    /*     } */
    /* } else if (clip->channels == 1) { */
    /*     for (uint32_t i=0; i<len_samples; i++) { */
    /*         clip_samples[i] = clip_float_sample(clip->L[i]) * INT16_MAX; */
    /*     } */
    /* } */
    /* if (SYS_BYTEORDER_LE) { */
    /*     fwrite(clip_samples, 2, len_samples, f); */
    /* } else { */
    /*     for (uint32_t i=0; i<clip->len_sframes * clip->channels; i++) { */
    /*         int16_ser_le(f, clip_samples + i); */
    /*     } */
    /* } */
    /* free(clip_samples); */
}


/* static void jdaw_write_midi_note(FILE *f, Note *note); */
static void jdaw_write_midi_clip(FILE *f, MIDIClip *mclip)
{
    fwrite(hdr_mclip, 1, 5, f);
    uint8_t namelen = strlen(mclip->name);
    uint8_ser(f, &namelen);
    fwrite(&mclip->name, 1, namelen, f);
    uint32_t len_sframes = aldr(&mclip->len_sframes);
    uint32_ser_le(f, &len_sframes);


    /* INSTEAD of writing objects, write midi stream */
    PmEvent *events;
    uint32_t num_events = midi_clip_get_all_events(mclip, &events);
    midi_serialize_events(f, events, num_events);
    free(events);
}

static void jdaw_write_track(FILE *f, Track *track);
static void jdaw_write_click_track(FILE *f, ClickTrack *ct);
static void jdaw_write_tl_audio_routes(FILE *f, Timeline *tl);
static void jdaw_write_tl_automations(FILE *f, Timeline *tl);

static void jdaw_write_timeline(FILE *f, Timeline *tl)
{
    fwrite(hdr_timeline, 1, 8, f);
    uint8_t timeline_namelen = strlen(tl->name);
    uint8_ser(f, &timeline_namelen);
    fwrite(tl->name, 1, timeline_namelen, f);

    /* Write number of tracks + click tracks */

    int16_t track_area_num_children = (int16_t)tl->track_area->num_children;
    int16_ser_le(f, &track_area_num_children);
    
    for (uint16_t i=0; i<tl->track_area->num_children; i++) {
	tl->layout_selector = i;
	timeline_rectify_track_indices(tl);
	Track *t;
	if ((t = timeline_selected_track(tl))) {
	    jdaw_write_track(f, t);
	} else {
	    ClickTrack *ct = timeline_selected_click_track(tl);
	    jdaw_write_click_track(f, ct);
	}
    }
    jdaw_write_tl_audio_routes(f, tl);
    jdaw_write_tl_automations(f, tl);
}

static void jdaw_write_clipref(FILE *f, ClipRef *cr);
static void jdaw_write_automation(FILE *f, Automation *a);
static void jdaw_write_effect_chain(FILE *f, EffectChain *ec);

static void jdaw_write_track(FILE *f, Track *track)
{
    fwrite(hdr_track, 1, 4, f);
    uint8_t track_namelen = strlen(track->name);
    fwrite(&track_namelen, 1, 1, f);
    fwrite(track->name, 1, track_namelen, f);
    fwrite(&track->color, 1, 4, f);

    /* vol and pan */
    float_ser40_le(f, track->vol);
    float_ser40_le(f, track->pan);
    
    fwrite(&track->muted, 1, 1, f);
    fwrite(&track->solo, 1, 1, f);
    fwrite(&track->solo_muted, 1, 1, f);
    fwrite(&track->minimized, 1, 1, f);
    fwrite(&track->send_to_out, 1, 1, f);
    struct sa_data sd = sa_get_rdonly(&track->clips);
    
    uint16_t num_clips = sd.len;
    uint16_ser_le(f, &num_clips);
    ClipRef *const *crp = NULL;
    while ((crp = sa_iter(&sd))) {
        jdaw_write_clipref(f, *crp);
    }

    /* Effects */
    jdaw_write_effect_chain(f, &track->effect_chain);

    /* Automations -- MOVED v00.25 to end of timeline */
    /* uint8_ser(f, &track->num_automations); */
    /* for (uint8_t i=0; i<track->num_automations; i++) { */
    /* 	jdaw_write_automation(f, track->automations[i]); */
    /* } */
    uint8_t has_synth = track->synth != NULL;
    uint8_ser(f, &has_synth);
    if (has_synth) {
	fwrite(hdr_trck_synth, 1, 5, f);
	jdaw_write_effect_chain(f, &track->synth->effect_chain);
	api_node_serialize(f, &track->synth->api_node);
    }
}

static void jdaw_write_fir_filter(FILE *f, FIRFilter *filter);
static void jdaw_write_delay(FILE *f, DelayLine *dl);
static void jdaw_write_saturation(FILE *f, Saturation *s);
static void jdaw_write_eq(FILE *f, EQ *eq);
static void jdaw_write_compressor(FILE *f, Compressor *compressor);
static void jdaw_write_reverb(FILE *f, Schroeder *schroeder);
static void jdaw_write_pitch_shifter(FILE *f, PitchShifter *ps);
static void jdaw_write_vibrato(FILE *f, Vibrato *vib);


static void jdaw_write_effect(FILE *f, Effect *e)
{
    fwrite(hdr_trck_efct, 1, 4, f);
    uint8_t type_byte = e->type;
    uint8_ser(f, &type_byte);
    uint8_t channel_mode = e->channel_mode;
    uint8_ser(f, &channel_mode);
    uint8_t namelen = strlen(e->name);
    uint8_ser(f, &namelen);
    fwrite(e->name, 1, namelen, f);
    switch(e->type) {
    case EFFECT_EQ:
	jdaw_write_eq(f, e->obj);
	break;
    case EFFECT_FIR_FILTER:
	jdaw_write_fir_filter(f, e->obj);
	break;
    case EFFECT_DELAY:
	jdaw_write_delay(f, e->obj);
	break;
    case EFFECT_SATURATION:
	jdaw_write_saturation(f, e->obj);
	break;
    case EFFECT_COMPRESSOR:
	jdaw_write_compressor(f, e->obj);
	break;
    case EFFECT_REVERB:
	jdaw_write_reverb(f, e->obj);
	break;
    case EFFECT_PITCH_SHIFTER:
	jdaw_write_pitch_shifter(f, e->obj);
	break;
    case EFFECT_VIBRATO:
	jdaw_write_vibrato(f, e->obj);
	break;
    default:
	break;
    }
}

static void jdaw_write_effect_chain(FILE *f, EffectChain *ec)
{
    const struct sa_data effects = sa_get_rdonly(&ec->effects);
    int num_effects = effects.len;
    int_ser_le(f, &num_effects);
    for (int i=0; i<num_effects; i++) {
	jdaw_write_effect(f, *(Effect *const *)sa_at(&effects, i));
    }
}

void jdaw_write_effect_chain_external(FILE *f, EffectChain *ec)
{
    fwrite(current_file_spec_version, 1, 5, f);
    jdaw_write_effect_chain(f, ec);
}

static void jdaw_write_fir_filter(FILE *f, FIRFilter *filter)
{
    fwrite(&filter->effect->active, 1, 1, f);    
    uint8_t type_byte = (uint8_t)(filter->type);
    fwrite(&type_byte, 1, 1, f);
    float_ser40_le(f, filter->cutoff_freq_ctrl);
    float_ser40_le(f, filter->bandwidth_ctrl);
    uint16_ser_le(f, &filter->impulse_response_len);
}

static void jdaw_write_delay(FILE *f, DelayLine *dl)
{
    fwrite(&dl->effect->active, 1, 1, f);
    int32_ser_le(f, &dl->len);
    float_ser40_le(f, dl->stereo_offset);
    float_ser40_le(f, dl->amp);
}

static void jdaw_write_saturation(FILE *f, Saturation *s)
{
    fwrite(&s->effect->active, 1, 1, f);
    float_ser40_le(f, s->gain);
    fwrite(&s->do_gain_comp, 1, 1, f);
    uint8_t type_byte = (uint8_t)s->type;
    uint8_ser(f, &type_byte);

}

static void jdaw_write_eq(FILE *f, EQ *eq)
{
    fwrite(&eq->effect->active, 1, 1, f);
    uint8_t num_filters = EQ_DEFAULT_NUM_FILTERS;
    uint8_ser(f, &num_filters);
    for (int i=0; i<num_filters; i++) {
	EQFilterCtrl *ctrl = eq->ctrls + i;
	fwrite(&ctrl->filter_active, 1, 1, f);
	uint8_t type_byte = (uint8_t)eq->group.filters[i].type;
	uint8_ser(f, &type_byte);
	float_ser40_le(f, ctrl->freq_amp_raw[0]);
	float_ser40_le(f, ctrl->freq_amp_raw[1]);
	float_ser40_le(f, ctrl->bandwidth_scalar);
        fprintf(stderr, "Write bw scalar %d, %f\n", i, ctrl->bandwidth_scalar);
    }
}

static void jdaw_write_compressor(FILE *f, Compressor *c)
{
    fwrite(&c->effect->active, 1, 1, f);
    float_ser40_le(f, c->attack_time);
    float_ser40_le(f, c->release_time);
    float_ser40_le(f, c->threshold);
    float_ser40_le(f, c->m);
    float_ser40_le(f, c->makeup_gain);
}

static void jdaw_write_reverb(FILE *f, Schroeder *sch)
{
    fwrite(&sch->effect->active, 1, 1, f);
    api_node_serialize(f, &sch->effect->api_node);
    /* float_ser40_le(f, c->attack_time); */
    /* float_ser40_le(f, c->release_time); */
    /* float_ser40_le(f, c->threshold); */
    /* float_ser40_le(f, c->m); */
    /* float_ser40_le(f, c->makeup_gain); */
}

static void jdaw_write_pitch_shifter(FILE *f, PitchShifter *ps)
{
    fwrite(&ps->effect->active, 1, 1, f);
    api_node_serialize(f, &ps->effect->api_node);
}

static void jdaw_write_vibrato(FILE *f, Vibrato *vib)
{
    fwrite(&vib->effect->active, 1, 1, f);
    api_node_serialize(f, &vib->effect->api_node);
}





static void jdaw_write_click_segment(FILE *f, ClickSegment *s);
static void jdaw_write_click_track(FILE *f, ClickTrack *ct)
{
    fwrite(hdr_click, 1, 4, f);
    uint8_t namelen = strlen(ct->name);
    uint8_ser(f, &namelen);
    fwrite(ct->name, 1, namelen, f);
    float_ser40_le(f, ct->metronome.vol);
    uint8_ser(f, (uint8_t *)&ct->muted);
    ClickSegment *s = ct->segments;
    while (s) {
	jdaw_write_click_segment(f, s);
	s = s->next;
    }
    
}

static void jdaw_write_click_segment(FILE *f, ClickSegment *s)
{
    fwrite(hdr_click_segm, 1, 4, f);
    int32_ser_le(f, &s->start_pos);
    
    /* TODO: remove segment end pos from spec */
    int32_t dummy = 0;
    int32_ser_le(f, &dummy);
    
    /* int32_ser_le(f, &s->end_pos); */
    int16_ser_le(f, &s->first_measure_index);
    int32_ser_le(f, &s->num_measures);
    float_ser40_le(f, s->cfg.bpm);
    uint8_ser(f, &s->cfg.num_beats);
    fwrite(&s->cfg.beat_len_atoms, 1, s->cfg.num_beats, f);
    uint8_t more_segments = s->next != NULL;
    uint8_ser(f, &more_segments);    
}

static void jdaw_write_clipref(FILE *f, ClipRef *cr)
{
    fwrite(hdr_clipref, 1, 7, f);
    uint8_t clipref_namelen = strlen(cr->name);
    fwrite(&clipref_namelen, 1, 1, f);
    fwrite(cr->name, 1, clipref_namelen, f);
    fwrite(&cr->home, 1, 1, f);

    uint8_t type_byte = cr->type;
    uint8_ser(f, &type_byte);
    
    int src_clip_index = 0;
    bool src_clip_found = false;
    if (cr->type == CLIP_AUDIO) {
	for (int i=0; i<proj->num_clips; i++) {
	    if (proj->clips[i]->num_refs == 0) {
		continue;
	    }
	    if (cr->source_clip == proj->clips[i]) {
		src_clip_found = true;
		break;
	    }
	    src_clip_index++;
	}
    } else {
	for (int i=0; i<proj->num_midi_clips; i++) {
	    if (proj->midi_clips[i]->num_refs == 0) {
		continue;
	    }
	    if (cr->source_clip == proj->midi_clips[i]) {
		src_clip_found = true;
		break;
	    }
	    src_clip_index++;
	}
    }
    if (!src_clip_found) {
	fprintf(stderr, "CRITICAL ERROR: clipref \"%s\" source clip not found. Src clip ptr %p, proj num clips: %d and midi clips: %d\n", cr->name, cr->source_clip, proj->num_clips, proj->num_midi_clips);
	exit(1);
    }
    uint8_t src_clip_index_8 = src_clip_index;
    uint8_ser(f, &src_clip_index_8);
    /* fwrite(&src_clip_index, 1, 1, f); */

    int32_t tl_pos = aldr(&cr->tl_pos),
        start_in_clip = aldr(&cr->start_in_clip),
        end_in_clip = aldr(&cr->end_in_clip);
    int32_ser_le(f, &tl_pos);
    int32_ser_le(f, &start_in_clip);
    int32_ser_le(f, &end_in_clip);

    /* Linear start/end ramps to be implemented later */
    uint32_t null_ramp_val = 0;
    uint32_ser_le(f, &null_ramp_val);
    uint32_ser_le(f, &null_ramp_val);
    float_ser40_le(f, cr->gain);
}

static void jdaw_write_auto_keyframe(FILE *f, Keyframe *k);
static void jdaw_write_automation(FILE *f, Automation *a)
{
    fwrite(hdr_auto, 1, 4, f);
    
    /* Assign to track */
    uint8_t parent_track_index = a->track->tl_rank;
    uint8_ser(f, &parent_track_index);
    
    /* Automation type */
    uint8_t type_byte = (uint8_t)a->type;
    fwrite(&type_byte, 1, 1, f);
    if (type_byte == AUTO_ENDPOINT) {
	char route[255];
	uint8_t route_len = api_endpoint_get_route(a->endpoint, route, 255);
        uint8_ser(f, &route_len);
	fwrite(route, 1, route_len, f);
    }
    /* Value type */
    type_byte = (uint8_t)a->val_type;
    fwrite(&type_byte, 1, 1, f);

    jdaw_val_serialize(f, a->min, a->val_type);
    jdaw_val_serialize(f, a->max, a->val_type);
    jdaw_val_serialize(f, a->range, a->val_type);
    fwrite(&a->read, 1, 1, f);
    fwrite(&a->shown, 1, 1, f);
    uint16_ser_le(f, &a->num_keyframes);
    for (uint16_t i=0; i<a->num_keyframes; i++) {
	jdaw_write_auto_keyframe(f, a->keyframes + i);
    }
    
}
static void jdaw_write_auto_keyframe(FILE *f, Keyframe *k)
{
    fwrite(hdr_keyf, 1, 4, f);
    int32_ser_le(f, &k->pos);
    jdaw_val_serialize(f, k->value, k->automation->val_type);
}

static void jdaw_write_tl_audio_routes(FILE *f, Timeline *tl)
{
    uint16_t route_i = 0;
    AudioRoute *all_routes[MAX_TRACKS * TRACK_MAX_AUDIO_ROUTES];
    for (int i=0; i<tl->num_tracks; i++) {
	Track *src = tl->tracks[i];
        const struct sa_data track_routes_sd = sa_get_rdonly(&src->routes);
        sa_copy(&track_routes_sd, all_routes + route_i, track_routes_sd.len);
        route_i += track_routes_sd.len;
	/* for (int j=0; j<src->num_routes; j++) { */
	/*     routes[route_i] = src->routes[j]; */
	/*     route_i++; */
	/* } */
    }
    uint16_ser_le(f, &route_i); /* Write total num routes */
    for (uint16_t i=0; i<route_i; i++) {
	fwrite(hdr_aud_rt, 1, sizeof(hdr_aud_rt), f);
	AudioRoute *rt = all_routes[i];
	uint8_ser(f, &rt->src->tl_rank);
	uint8_ser(f, &rt->dst->tl_rank);
	float_ser40_le(f, rt->amp_raw);
    }
    
}

static void jdaw_write_tl_automations(FILE *f, Timeline *tl)
{
    uint16_t auto_i = 0;
    Automation *autos[MAX_TRACKS * MAX_TRACK_AUTOMATIONS];
    for (int i=0; i<tl->num_tracks; i++) {
	Track *trck = tl->tracks[i];
	for (int j=0; j<trck->num_automations; j++) {
	    autos[auto_i] = trck->automations[j];
	    auto_i++;
	}
    }
    uint16_ser_le(f, &auto_i); /* Write total num routes */
    for (uint16_t i=0; i<auto_i; i++) {
	jdaw_write_automation(f, autos[i]);
	/* fwrite(hdr_auto, 1, sizeof(hdr_auto), f); */
    }
    
}




/**********************************************/
/******************** READ ********************/
/**********************************************/



static int jdaw_read_clip(FILE *f, Project *proj, void *resample_ctx);
static int jdaw_read_midi_clip(FILE *f, Project *proj);
static int jdaw_read_timeline(FILE *f, Project *proj);

static Project *proj_reading;


const char *get_fmt_str(SDL_AudioFormat f);

/* Ret -2: file does not exist. -1: parse error */
int jdaw_read_file(Project *dst, FILE *f)
{
    char hdr_buffer[9];
    fread(hdr_buffer, 1, 4, f);
    hdr_buffer[4] = '\0';
    if (strncmp(hdr_buffer, hdr_jdaw, 4) != 0) {
        fprintf(stderr, "Error: unable to read file. 'JDAW' specifier missing\n");
        /* free(proj); */
	goto jdaw_parse_error;
	/* session_to_set_proj_reading->proj_reading = NULL; */
        /* return -1; */
    }

    /* Check whether " VERSION" specifier exists to get the file spec version. If not, reset buffer position */
    fpos_t version_split_pos;
    fgetpos(f, &version_split_pos);
    fread(hdr_buffer, 1, 8, f);
    hdr_buffer[8] = '\0';
    if (strncmp(hdr_buffer, hdr_version, 8) != 0) {
	fprintf(stderr, "Error: \"VERSION\" specifier missing in .jdaw file\n");
	goto jdaw_parse_error;
	/* session_to_set_proj_reading->proj_reading = NULL; */
	/* return -1; */
    }
    fread(read_file_spec_version, 1, 5, f);
    read_file_spec_version[5] = '\0';
    /* hdr_buffer[5] = '\0'; */
    /* read_file_spec_version = atof(hdr_buffer); */
    fprintf(stderr, "Reading JDAW file with version %s\n", read_file_spec_version);
    if (read_file_version_older_than("00.10")) {
	fprintf(stderr, "Error: .jdaw file version %s is not compatible with the current jackdaw version (%s). You may need to downgrade to open this file.\n", hdr_buffer, jackdaw_version);
        /* free(proj); */
	/* session_to_set_proj_reading->proj_reading = NULL; */
	return -1;
    }

    uint8_t proj_namelen;
    char project_name[MAX_NAMELENGTH];
    uint8_t channels;
    uint32_t sample_rate;
    SDL_AudioFormat fmt;
    uint16_t chunk_size;
    uint16_t num_clips;
    uint16_t num_midi_clips;
    uint8_t num_timelines;

    proj_namelen = uint8_deser(f);
    fread(project_name, 1, proj_namelen, f);
    project_name[proj_namelen] = '\0';
    /* fprintf(stderr, "Project name: %s\n", project_name); */
    if (read_file_version_older_than("00.15")) {
	/* Extraneous nullterm in older versions */
	char c;
	fread(&c, 1, 1, f);
    }

    channels = uint8_deser(f);
    sample_rate = uint32_deser_le(f);
    chunk_size = uint16_deser_le(f);
    fmt = (SDL_AudioFormat)uint16_deser_le(f);
    
    if (read_file_version_older_than("00.14")) {
	uint8_t byte_num_clips;
	fread(&byte_num_clips, 1, 1, f);
	num_clips = byte_num_clips;
    } else {
	num_clips = uint16_deser_le(f);
	/* fread(&num_clips, 2, 1, f); */
    }

    if (read_file_version_older_than("00.18")) {
	num_midi_clips = 0;
    } else {
	num_midi_clips = uint16_deser_le(f);
    }
    
    num_timelines = uint8_deser(f);

    session_set_loading_screen("Loading project file", "Reading audio data...", true);
    session_loading_screen_update("Creating project...", 0.0);
    
    /* fprintf(stderr, "CREATING PROJECT with settings:\n"); */
    fprintf(stderr, "\tchannels: %d\n\tsample_rate: %d\n\tfmt: %s\n",
	    channels,
	    sample_rate,
	    get_fmt_str(fmt));

    project_init(
	dst,
	project_name,
	channels,
	sample_rate,
	fmt,
	chunk_size,
	DEFAULT_FOURIER_LEN_SFRAMES,
	false
	);

    proj_reading = dst;

    
    proj_reading->num_timelines = 0;

    void *resample_ctx = resample_48_to_96_create_ctx();
    for (int i=0; i<num_clips; i++) {
    /* while (num_clips > 0) { */
	session_loading_screen_update("Reading audio clips...", 0.8 * (float)i / num_clips);
	if (jdaw_read_clip(f, proj_reading, resample_ctx) != 0) {
	    goto jdaw_parse_error;
	}
	/* num_clips--; */
    }
    resample_destroy_ctx(resample_ctx);

    /* fprintf(stderr, "Reading %d MIDI clips...\n", num_midi_clips); */
    session_loading_screen_update("Reading midi clips...", 0.8);
    while (num_midi_clips > 0) {
	if (jdaw_read_midi_clip(f, proj_reading) != 0) {
	    goto jdaw_parse_error;
	}
	num_midi_clips--;
    }

    session_loading_screen_update("Reading timelines...", 0.9);
    while (num_timelines > 0) {
	if (jdaw_read_timeline(f, proj_reading) != 0) {
	    goto jdaw_parse_error;
	}
	num_timelines--;
    }
    /* timeline_reset(proj->timelines[0]); */
    session_loading_screen_deinit();
    session_set_proj_save_point();
    /* session_to_set_proj_reading->proj_reading = NULL; */
    return 0;
    
jdaw_parse_error:
    debug_print_bytes_around(f);
    fprintf(stderr, "Error parsing .jdaw file (filespec version %s)\n", read_file_spec_version);
    breakfn();
    session_loading_screen_deinit();
    session_set_proj_save_point();
    /* session_to_set_proj_reading->proj_reading = NULL; */
    return -1;
    
}

static int jdaw_read_clip(FILE *f, Project *proj, void *resample_ctx)
{
    char hdr_buffer[5];
    fread(hdr_buffer, 1, 4, f);
    if (strncmp(hdr_buffer, hdr_clip, 4) != 0) {
	fprintf(stderr, "Error: CLIP indicator missing.\n");
	return 1;
    }

    Clip *clip = calloc(1, sizeof(Clip));
    clip_init(clip);
    proj->clips[proj->num_clips] = clip;
    proj->num_clips++;
    proj->active_clip_index++;
    
    uint8_t name_length;
    
    fread(&name_length, 1, 1, f);
    if (read_file_version_older_than("00.15")) {
	fread(clip->name, 1, name_length + 1, f);
    } else {
	fread(clip->name, 1, name_length, f);
    }
    clip->name[name_length] = '\0';

    uint8_t clip_index;
    fread(&clip_index, 1, 1, f);
    
    fread(&clip->channels, 1, 1, f);
    clip->len_sframes = uint32_deser_le(f);    
    fread(hdr_buffer, 1, 4, f);
    if (strncmp(hdr_buffer, hdr_data, 4) != 0) {
	fprintf(stderr, "Error: clip 'data' indicator missing.\n");
	return 1;
    }

    /* Read clip data */
    create_clip_buffers(clip, clip->len_sframes);
    if (!read_file_version_older_than("00.27")) {
        float gain = float_deser40_le(f);
        float regain = 1.0f / gain;
        uint32_t data_size_u32 = uint32_deser_le(f);
        size_t data_size = data_size_u32;
        uint8_t *data = malloc(data_size);
        fread(data, 1, data_size, f);
        float *raw_samples = malloc(sizeof(float) * clip->len_sframes);
        int32_t raw_len = 0;
        decode_proj_audio_flac(data, data_size, raw_samples, &raw_len, PROJ_AUDIO_32, regain);
        float *out = NULL;
        resample(resample_ctx, raw_samples, clip->len_sframes, &out);
        memcpy(clip->L, out, sizeof(float) * clip->len_sframes);
        free(out);
        free(raw_samples);
        clip_create_or_update_mmap_from_data(clip, 0, data, data_size, gain);
        free(data);
        /* fprintf(stderr, "LEN CHECK: %d, %d\n", clip->len_sframes, len_sframes_check); */
        if (clip->channels > 1) {
            gain = float_deser40_le(f);
            regain = 1.0f / gain;
            data_size_u32 = uint32_deser_le(f);
            data_size = data_size_u32;
            data = malloc(data_size);
            fread(data, 1, data_size, f);
            float *raw_samples = malloc(sizeof(float) * clip->len_sframes);
            int32_t raw_len = 0;
            decode_proj_audio_flac(data, data_size, raw_samples, &raw_len, PROJ_AUDIO_32, regain);
            float *out = NULL;
            resample(resample_ctx, raw_samples, clip->len_sframes, &out);
            memcpy(clip->R, out, sizeof(float) * clip->len_sframes);
            free(out);
            free(raw_samples);
            /* decode_flac(data, data_size, clip->R, &len_sframes_check, PROJ_AUDIO_32); */
            clip_create_or_update_mmap_from_data(clip, 1, data, data_size, gain);
            free(data);
            /* fprintf(stderr, "LEN CHECK: %d, %d\n", clip->len_sframes, len_sframes_check); */
        }
    } else {
        uint32_t clip_len_samples = clip->len_sframes * clip->channels;
        int16_t *interleaved_clip_samples = malloc(sizeof(int16_t) * clip_len_samples);

        /* Read data */
        fread(interleaved_clip_samples, sizeof(int16_t), clip_len_samples, f);
        if (!SYS_BYTEORDER_LE) {
            for (uint32_t i=0; i<clip_len_samples; i++) {
                char *buf =(char *)(interleaved_clip_samples + i);
                uint16_t sample_u = uint16_fromstr_le(buf);
                interleaved_clip_samples[i] = *((int16_t *)&sample_u);
            }
        }
    
        /* write data to clip */
        if (clip->channels == 2) {
            for (uint32_t i=0; i<clip_len_samples; i+=2) {
                clip->L[i/2] = (float)interleaved_clip_samples[i] / INT16_MAX;
                clip->R[i/2] = (float)interleaved_clip_samples[i+1] / INT16_MAX;
            }
        } else {
            for (uint32_t i=0; i<clip_len_samples; i++) {
                clip->L[i] = (float)interleaved_clip_samples[i] / INT16_MAX;
            }
        }
        free(interleaved_clip_samples);
    }
    clip_init_or_update_waveform(clip);
    /* clip_create_or_update_mmap(clip); */
    return 0;
}

static int jdaw_read_midi_note(FILE *f, MIDIClip *mclip);

static int jdaw_read_midi_clip(FILE *f, Project *proj)
{
    char hdr_buffer[5];
    fread(hdr_buffer, 1, 5, f);
    if (strncmp(hdr_buffer, hdr_mclip, 5) != 0) {
	fprintf(stderr, "Error: MCLIP indicator missing.\n");
	return 1;
    }

    uint8_t name_length;
    MIDIClip *mclip = calloc(1, sizeof(MIDIClip));
    midi_clip_init(mclip);

    proj->midi_clips[proj->num_midi_clips] = mclip;
    proj->num_midi_clips++;
    proj->active_midi_clip_index++;

    fread(&name_length, 1, 1, f);
    fread(&mclip->name, 1, name_length, f);
    mclip->name[name_length] = '\0';
    mclip->len_sframes = uint32_deser_le(f);

    /* Read MIDI stream */
    /* mclip->num_notes = uint32_deser_le(f); */
    if (read_file_version_older_than("00.19")) {
    /* if (read_file_spec_version < 0.19f) { */
	uint32_t num_notes = uint32_deser_le(f);
	int err;
	for (uint32_t i=0; i<num_notes; i++) {
	    err = jdaw_read_midi_note(f, mclip);
	    if (err != 0) {
		fprintf(stderr, "Error: unable to deserialize MIDI note.\n");
		return err;
	    }
	}
    } else {
	PmEvent *events;
	uint32_t num_events = midi_deserialize_events(f, &events);
	midi_clip_read_events(mclip, events, num_events, MIDI_TS_SFRAMES, 0);
	free(events);
    }
    return 0;
}

static int jdaw_read_midi_note(FILE *f, MIDIClip *mclip)
{
    uint8_t note, velocity;
    int32_t start_rel, end_rel;
    note = uint8_deser(f);
    velocity = uint8_deser(f);
    start_rel = int32_deser_le(f);
    end_rel = int32_deser_le(f);
    /* TODO: Remove this subroutine, add notes locally, *then* set shared array */
    const struct sa_data sd = sa_get_wr(&mclip->notes);
    Note notes[sd.len + 1];
    midi_clip_insert_note(mclip, notes, sd.len, 0, note, velocity, start_rel, end_rel);
    sa_set(&sd, notes, sd.len + 1);
    return 0;
}


void user_tl_move_track_up(void *nullarg);
void user_tl_move_track_down(void *nullarg);
void user_tl_track_selector_up(void *nullarg);
void user_tl_track_selector_down(void *nullarg);
static void local_track_selector_down()
{
    /* Session *session = session_get(); */
    /* /\* Project *sg = proj; *\/ */
    /* /\* proj = proj_reading; *\/ */
    /* Project saved = session->proj; */
    /* session->proj = *proj_reading; */
    /* user_tl_track_selector_down(NULL); */
    /* session->proj = saved; */

}
static void local_track_selector_up()
{
    /* Session *session = session_get(); */
    /* Project saved = session->proj; */
    /* session->proj = *proj_reading; */
    /* user_tl_track_selector_up(NULL); */
    /* session->proj = saved; */

    /* Project *sg = proj; */
    /* proj = proj_reading; */
    
    /* proj = sg; */
}
static void local_move_track_down()
{
    /* Project *sg = proj; */
    /* proj = proj_reading; */
    /* user_tl_move_track_down(NULL); */
    /* proj = sg; */
}
/* static void local_move_track_up() */
/* { */
/*     Project *sg = proj; */
/*     proj = proj_reading; */
/*     user_tl_move_track_up(NULL); */
/*     proj = sg; */
/* } */

static int jdaw_read_track(FILE *f, Timeline *tl);
static int jdaw_read_click_track(FILE *f, Timeline *tl);
static int jdaw_read_tl_audio_routes(FILE *f, Timeline *tl);
static int jdaw_read_tl_automations(FILE *f, Timeline *tl);
static int jdaw_read_timeline(FILE *f, Project *proj_loc)
{
    char hdr_buffer[8];
    fread(hdr_buffer, 1, 8, f);
    if (strncmp(hdr_buffer, hdr_timeline, 8) != 0) {
	fprintf(stderr, "Error: \"TIMELINE\" indicator not found\n");
	return 1;
    }
    uint8_t tl_namelen = uint8_deser(f);
    
    char tl_name[tl_namelen + 1];
    fread(tl_name, 1, tl_namelen, f);
    if (read_file_version_older_than("00.15")) {
	char c;
	fread(&c, 1, 1, f); /* Extraneous nullterm in earlier versions */
    }
    tl_name[tl_namelen] = '\0';
    /* fprintf(stderr, "Reading timeline \"%s\"...\n", tl_name); */
    uint8_t index = project_add_timeline(proj_loc, tl_name);
    Timeline *tl = proj_loc->timelines[index];

    int16_t num_tracks;
    if (read_file_version_older_than("00.15")) {
	num_tracks = uint8_deser(f);
    } else {
	num_tracks = int16_deser_le(f);
    }
    /* fprintf(stderr, "Reading %d tracks...\n", num_tracks); */
    if (read_file_version_older_than("00.15")) {
	while (num_tracks > 0) {
	    if (jdaw_read_track(f, tl) != 0) {
		return 1;
	    }
	    num_tracks--;
	}
    } else {
	bool more_tracks = true;
	while (more_tracks) {
	    char hdr_buf[4];
	    memset(hdr_buf, '\0', 4);
	    size_t bytes_read = fread(hdr_buf, 1, 4, f);
	    fseek(f, -1 * bytes_read, SEEK_CUR);
	    if (strncmp(hdr_buf, hdr_track, 4) == 0) {
		if (jdaw_read_track(f, tl) != 0)
		    return 1;
	    } else if (strncmp(hdr_buf, hdr_click, 4) == 0) {
		if (jdaw_read_click_track(f, tl) != 0)
		    return 1;
		local_move_track_down();
	    } else {
		more_tracks = false;
	    }
	    hdr_buf[0] = '\0';
	    local_track_selector_down();
	}
	tl->layout_selector = 0;
	timeline_rectify_track_indices(tl);
	while (num_tracks > 0) {
	    local_track_selector_up();
	    num_tracks--;
	}
    }

    if (read_file_version_at_or_above("00.25")) {
	if (jdaw_read_tl_audio_routes(f, tl) != 0) {
	    return 1;
	}
	if (jdaw_read_tl_automations(f, tl) != 0) {
	    return 1;
	}
    }
    
    timeline_reset(tl, true);
    /* if (read_file_spec_version >= 0.15) { */
    /* 	uint8_t num_click_tracks = uint8_deser(f); */
    /* 	while (num_click_tracks > 0) { */
    /* 	    if (jdaw_read_click_track(f, tl) != 0) { */
    /* 		return 1; */
    /* 	    } */
    /* 	    num_click_tracks--; */
    /* 	} */
    /* } */
    return 0;
}

static int jdaw_read_clipref(FILE *f, Track *track);
static int jdaw_read_automation(FILE *f, Track *track, Timeline *tl);
static int jdaw_read_effect(FILE *f, EffectChain *ec);
static int jdaw_read_effect_chain(FILE *f, Project *proj, EffectChain *ec, APINode *api_node, const char *obj_name, int32_t chunk_len_sframes);

static int jdaw_read_track(FILE *f, Timeline *tl)
{
    char hdr_buffer[4];
    fread(hdr_buffer, 1, 4, f);
    if (strncmp(hdr_buffer, hdr_track, 4) != 0) {
	fprintf(stderr, "Error: .jdaw parsing error: \"TRCK\" indicator not found\n");
	debug_print_bytes_around(f);
	return 1;
    }
    
    /* Track *track = calloc(sizeof(Track), 1); */
    /* tl->tracks[tl->num_tracks] = track; */
    /* tl->num_tracks++; */


    uint8_t track_namelen = uint8_deser(f);
    char name[track_namelen + 1];
    fread(name, 1, track_namelen, f);
    if (read_file_version_older_than("00.15")) {
	char c;
	fread(&c, 1, 1, f);
    }
    name[track_namelen] = '\0';
    Track *track = timeline_add_track_with_name(tl, name, -1);
    /* Track *track = tl->tracks[tl->num_tracks - 1]; */
    fread(&track->color, 1, 4, f);

    char floatvals[17];
    float vol, pan;
    if (read_file_version_older_than("00.15")) {
	fread(floatvals, 1, OLD_FLOAT_SER_W, f);
	floatvals[OLD_FLOAT_SER_W] = '\0';
	vol = atof(floatvals);
	fread(floatvals, 1, OLD_FLOAT_SER_W, f);
	pan = atof(floatvals);
    } else {
    	vol = float_deser40_le(f);
	pan = float_deser40_le(f);
    }
    endpoint_write(&track->vol_ep, (Value){.float_v = vol}, true, true, true, false);
    endpoint_write(&track->pan_ep, (Value){.float_v = pan}, true, true, true, false);
    
    /* track->vol_ctrl_val = pow(track->vol, 1.0 / VOL_EXP); */
    
    bool muted = uint8_deser(f);
    bool solo = uint8_deser(f);
    bool solo_muted = uint8_deser(f);
    bool minimized = false;
    bool send_to_main_out = true; /* Default */

    if (read_file_version_at_or_above("00.16")) {
	minimized = uint8_deser(f);
    }
    if (read_file_version_at_or_above("00.25")) {
	send_to_main_out = uint8_deser(f);
    }
    if (muted) {
	track_mute(track);
    }
    if (solo) {
	track_solo(track);
    }
    if (solo_muted) {
	track_solomute(track);
    }
    if (minimized) {
	track_minimize(track);
    }
    if (!send_to_main_out) {
	endpoint_write(&track->send_to_out_ep, (Value){.bool_v = false}, true, true, true, false);
    }
    
    uint16_t num_cliprefs;
    if (read_file_version_older_than("00.14")) {
	uint8_t byte_num_cliprefs;
	fread(&byte_num_cliprefs, 1, 1, f);
	num_cliprefs = byte_num_cliprefs;
    } else {
	num_cliprefs = uint16_deser_le(f);
    }

    while (num_cliprefs > 0) {
	if (jdaw_read_clipref(f, track) != 0) {
	    return 1;
	}
	num_cliprefs--;
    }
    track->synth = synth_create(track);
    if (read_file_version_older_than("00.17")) {
	if (read_file_version_at_or_above("00.13")) {
	    uint8_t num_automations = uint8_deser(f);
	    while (num_automations > 0) {
		if (jdaw_read_automation(f, track, NULL) != 0) {
		    return 1;
		}
		num_automations--;
	    }
	}
    }
    if (read_file_version_at_or_above("00.11")) {
	if (read_file_version_older_than("00.17")) {
	    Effect *e;
	    uint8_t fir_filter_active = uint8_deser(f);
	    if (fir_filter_active) {
		uint8_t type_byte;
		FilterType type;
		double cutoff_freq;
		double bandwidth;
		uint16_t impulse_response_len;
	
		fread(&type_byte, 1, 1, f);
		type = (FilterType)type_byte;

		if (read_file_version_older_than("00.15")) {
		    fread(floatvals, 1, OLD_FLOAT_SER_W, f);
		    floatvals[OLD_FLOAT_SER_W] = '\0';
		    cutoff_freq = atof(floatvals);
		    fread(floatvals, 1, OLD_FLOAT_SER_W, f);
		    bandwidth = atof(floatvals);
		    fread(&impulse_response_len, 2, 1, f);
		} else {
		    cutoff_freq = float_deser40_le(f);
		    bandwidth = float_deser40_le(f);
		    impulse_response_len = uint16_deser_le(f);
		}
		e = track_add_effect(track, EFFECT_FIR_FILTER);
		filter_set_impulse_response_len(e->obj, impulse_response_len);
		filter_set_params(e->obj, type, cutoff_freq, bandwidth);

	    } else {
		if (read_file_version_older_than("00.15")) {
		    fseek(f, 35, SEEK_CUR);
		} else {
		    fseek(f, 13, SEEK_CUR);
		}
	    }
	    uint8_t delay_line_active = uint8_deser(f);
	    if (delay_line_active) {
		int32_t len;
		double amp;
		double stereo_offset;
		if (read_file_version_older_than("00.15")) {
		    fread(&len, 4, 1, f);
		    fread(&floatvals, 1, OLD_FLOAT_SER_W, f);
		    floatvals[OLD_FLOAT_SER_W] = '\0';
		    stereo_offset = atof(floatvals);
		    fread(floatvals, 1, OLD_FLOAT_SER_W, f);
		    floatvals[OLD_FLOAT_SER_W] = '\0';
		    amp = atof(floatvals);
		} else {
		    len = int32_deser_le(f);
		    amp = float_deser40_le(f);
		    stereo_offset = float_deser40_le(f);
		}
		e = track_add_effect(track, EFFECT_DELAY);
		delay_line_set_params(e->obj, amp, len);
		((DelayLine *)e->obj)->stereo_offset = stereo_offset;
	    } else {
		if (read_file_version_older_than("00.15")) {
		    fseek(f, 36, SEEK_CUR);
		} else {
		    fseek(f, 14, SEEK_CUR);
		}
	    }
	    if (read_file_version_at_or_above("00.16")) {
		uint8_t saturation_active = uint8_deser(f);
		if (saturation_active) {
		    e = track_add_effect(track, EFFECT_SATURATION);
		    Saturation *s = e->obj;
		    saturation_set_gain(s, float_deser40_le(f));
		    s->do_gain_comp = uint8_deser(f);
		    saturation_set_type(s, uint8_deser(f));
		} else {
		    fseek(f, 7, SEEK_CUR);
		}
		
		uint8_t eq_active = uint8_deser(f);
		e = track_add_effect(track, EFFECT_EQ);
		EQ *eq = e->obj;
		eq->effect->active = eq_active;
		uint8_t num_filters = uint8_deser(f);
		for (int i=0; i<num_filters; i++) {
		    EQFilterCtrl *ctrl = eq->ctrls + i;
		    /* fprintf(stderr, "Reading filter %d/%d, ctrl %p\n", i,num_filters, ctrl); */
		    ctrl->filter_active = uint8_deser(f);
		    IIRFilterType t = (int)uint8_deser(f);
		    eq->group.filters[i].type = t;
		    ctrl->freq_amp_raw[0] = float_deser40_le(f);
		    ctrl->freq_amp_raw[1] = float_deser40_le(f);
		    ctrl->bandwidth_scalar = float_deser40_le(f);
		    if (ctrl->filter_active) {
			eq_set_filter_from_ctrl(eq, i);
		    }
		}
	    }
	} else { /* READ FILE SPEC >= 00.17 */
	    if (read_file_version_older_than("00.23")) {
		uint8_t num_effects = uint8_deser(f);
		for (int i=0; i<num_effects; i++) {
		    int ret = jdaw_read_effect(f, &track->effect_chain);
		    if (ret != 0) {
			return ret;
		    }
		}
	    } else {
		jdaw_read_effect_chain(f, proj_reading, &track->effect_chain, &track->api_node, track->name, tl->proj->fourier_len_sframes);
	    }
	    if (read_file_version_older_than("00.25")) {
		uint8_t num_automations = uint8_deser(f);
		while (num_automations > 0) {
		    if (jdaw_read_automation(f, track, NULL) != 0) {
			return 1;
		    }
		    num_automations--;
		}
	    }
	    if (read_file_version_at_or_above("00.18")) {
		uint8_t has_synth = uint8_deser(f);
		if (has_synth) {
		    /* fprintf(stderr, "Track \"%s\" has synth\n", track->name); */
		    /* track->synth = synth_create(track); */
		    track->midi_out = track->synth;
		    track->midi_out_type = MIDI_OUT_SYNTH;
		    char buf[5];
		    fread(buf, 1, 5, f);
		    if (strncmp(buf, hdr_trck_synth, 5) != 0) {
			fprintf(stderr, "Error: \"SYNTH\" header not found\n");
			return 1;
		    }
		    if (read_file_version_at_or_above("00.23")) {
			/* fprintf(stderr, "\n\nReading synth effect chain....\n"); */
			jdaw_read_effect_chain(f, proj_reading, &track->synth->effect_chain, &track->synth->api_node, "synth", tl->proj->chunk_size_sframes);
			track->synth->effect_chain.api_node.do_not_serialize = true;
			track->synth->effect_chain.api_node.do_not_automate = true;
		    }
		    /* fprintf(stderr, "\n\nDeserializing synth node....\n"); */
		    api_node_deserialize(f, &track->synth->api_node);
		}
	    }
	}	
    }
    return 0;
}

int jdaw_read_effect_chain_external(FILE *f, Project *proj, EffectChain *ec, APINode *api_node, const char *obj_name, int32_t chunk_len_sframes)
{
    user_event_pause();
    fread(read_file_spec_version, 1, 5, f);
    read_file_spec_version[5] = '\0';
    /* read_file_spec_version = version; */
    int ret = jdaw_read_effect_chain(f, proj, ec, api_node, obj_name, chunk_len_sframes);
    user_event_unpause();
    return ret;

}
static int jdaw_read_effect_chain(FILE *f, Project *proj, EffectChain *ec, APINode *parent_api_node, const char *obj_name, int32_t chunk_len_sframes)
{
    effect_chain_init(ec, proj, parent_api_node, obj_name, chunk_len_sframes);
    int num_effects = int_deser_le(f);
    for (int i=0; i<num_effects; i++) {
	if (jdaw_read_effect(f, ec) != 0) {
	    return 1;
	}
    }
    return 0;
}

static int jdaw_read_fir_filter(FILE *f, FIRFilter *filter);
static int jdaw_read_delay(FILE *f, DelayLine *dl);
static int jdaw_read_saturation(FILE *f, Saturation *s);
static int jdaw_read_eq(FILE *f, EQ *eq);
static int jdaw_read_compressor(FILE *f, Compressor *c);
static int jdaw_read_reverb(FILE *f, Schroeder *sch);
static int jdaw_read_pitch_shifter(FILE *f, PitchShifter *ps);
static int jdaw_read_vibrato(FILE *f, Vibrato *vib);

static int jdaw_read_effect(FILE *f, EffectChain *ec)
{
    char hdr_buffer[4];
    fread(hdr_buffer, 1, 4, f);
    if (strncmp(hdr_buffer, hdr_trck_efct, 4) != 0) {
	fprintf(stderr, "Error: .jdaw parsing error: \"EFCT\" indicator missing\n");
        return 1;
    }

    EffectType type = (EffectType)uint8_deser(f);
    EffectChannelMode channel_mode = 0;
    if (read_file_version_at_or_above("00.24")) {
	channel_mode = (EffectChannelMode)uint8_deser(f);
    }
    Effect *e = effect_chain_add_effect(ec, type);

    if (read_file_version_at_or_above("00.24")) {
	e->channel_mode = channel_mode;
    }

    char name[256] = {0};
    uint8_t namelen = 0;
    if (read_file_version_at_or_above("00.22")) {
	namelen = uint8_deser(f);
	fread(name, 1, namelen, f);
    }
    
    switch(type) {
    case EFFECT_EQ:
	jdaw_read_eq(f, e->obj);
	break;
    case EFFECT_FIR_FILTER:
	jdaw_read_fir_filter(f, e->obj);
	break;
    case EFFECT_DELAY:
	jdaw_read_delay(f, e->obj);
	break;
    case EFFECT_SATURATION:
	jdaw_read_saturation(f, e->obj);
	break;
    case EFFECT_COMPRESSOR:
	jdaw_read_compressor(f, e->obj);
	break;
    case EFFECT_REVERB:
	jdaw_read_reverb(f, e->obj);
	break;
    case EFFECT_PITCH_SHIFTER:
	jdaw_read_pitch_shifter(f, e->obj);
	break;
    case EFFECT_VIBRATO:
	jdaw_read_vibrato(f, e->obj);
	break;
    default:
	break;
    }
    if (read_file_version_at_or_above("00.22")) {
	memcpy(e->name, name, namelen + 1);
	api_node_renamed(&e->api_node);
    }

    return 0;
}

static int jdaw_read_fir_filter(FILE *f, FIRFilter *filter)
{
    filter->effect->active = uint8_deser(f);
    uint8_t type_byte;
    FilterType type;
    double cutoff_freq_ctrl;
    double bandwidth_ctrl;
    uint16_t impulse_response_len;
    fread(&type_byte, 1, 1, f);
    type = (FilterType)type_byte;
    cutoff_freq_ctrl = float_deser40_le(f);
    bandwidth_ctrl = float_deser40_le(f);
    impulse_response_len = uint16_deser_le(f);
    if (impulse_response_len > proj_reading->fourier_len_sframes) {
	impulse_response_len = proj_reading->fourier_len_sframes;
    }
    endpoint_write(&filter->cutoff_ep, (Value){.double_v = cutoff_freq_ctrl}, true, true, true, false);
    endpoint_write(&filter->bandwidth_ep, (Value){.double_v = bandwidth_ctrl}, true, true, true, false);
    endpoint_write(&filter->impulse_response_len_ep, (Value){.uint16_v=impulse_response_len}, true, true, true, false);
    filter_set_impulse_response_len(filter, impulse_response_len);
    filter_set_params(filter, type, cutoff_freq_ctrl, bandwidth_ctrl);
    return 0;
}
static int jdaw_read_delay(FILE *f, DelayLine *dl)
{
    uint8_t delay_line_active = uint8_deser(f);
    int32_t len;
    double amp;
    double stereo_offset;
    len = int32_deser_le(f);
    stereo_offset = float_deser40_le(f);
    amp = float_deser40_le(f);
    delay_line_set_params(dl, amp, len);
    dl->len_msec = 1000 * len / session_get_sample_rate();
    dl->stereo_offset = stereo_offset;
    dl->effect->active = delay_line_active;
    return 0;
}
static int jdaw_read_saturation(FILE *f, Saturation *s)
{
    s->effect->active = uint8_deser(f);
    saturation_set_gain(s, float_deser40_le(f));
    s->do_gain_comp = uint8_deser(f);
    saturation_set_type(s, uint8_deser(f));
    return 0;
}
static int jdaw_read_eq(FILE *f, EQ *eq)
{
    eq->effect->active = uint8_deser(f);
    uint8_t num_filters = uint8_deser(f);
    for (int i=0; i<num_filters; i++) {
	EQFilterCtrl *ctrl = eq->ctrls + i;
	ctrl->filter_active = uint8_deser(f);
	IIRFilterType t = (int)uint8_deser(f);
	eq->group.filters[i].type = t;
        Value freq_amp_raw;
        freq_amp_raw.double_pair_v[0] = float_deser40_le(f);
        freq_amp_raw.double_pair_v[1] = float_deser40_le(f);
        double bandwidth_scalar = float_deser40_le(f);
        endpoint_write(&ctrl->freq_amp_ep, freq_amp_raw, true, true, true, false);
        endpoint_write(&ctrl->bandwidth_preferred_ep, (Value){.double_v = bandwidth_scalar}, true, true, true, false);
	if (ctrl->filter_active) {
	    eq_set_filter_from_ctrl(eq, i);
	}
    }
    return 0;
}

static int jdaw_read_compressor(FILE *f, Compressor *c)
{
    c->effect->active = uint8_deser(f);
    float attack = float_deser40_le(f);
    float release = float_deser40_le(f);
    c->attack_time = attack;
    c->release_time = release;
    compressor_set_times_msec(c, attack, release, c->effect->effect_chain->proj->sample_rate);
    c->threshold = float_deser40_le(f);
    compressor_set_m(c, float_deser40_le(f));
    c->makeup_gain = float_deser40_le(f);
    return 0;
}

static int jdaw_read_reverb(FILE *f, Schroeder *sch)
{
    sch->effect->active = uint8_deser(f);
    api_node_deserialize(f, &sch->effect->api_node);
    return 0;
}

static int jdaw_read_pitch_shifter(FILE *f, PitchShifter *ps)
{
    ps->effect->active = uint8_deser(f);
    api_node_deserialize(f, &ps->effect->api_node);
    return 0;
}

static int jdaw_read_vibrato(FILE *f, Vibrato *vib)
{
    vib->effect->active = uint8_deser(f);
    api_node_deserialize(f, &vib->effect->api_node);
    return 0;
}



static int jdaw_read_clipref(FILE *f, Track *track)
{
    char hdr_buffer[7];
    fread(hdr_buffer, 1, 7, f);

    if (strncmp(hdr_buffer, hdr_clipref, 7) != 0) {
	fprintf(stderr, "Error: .jdaw parsing error: \"CLIPREF\" indicator missing\n");
	return 1;
    }

    /* ClipRef *cr = calloc(sizeof(ClipRef), 1); */
    /* track->clips[track->num_clips] = cr; */
    /* track->num_clips++; */

    uint8_t clipref_namelen = uint8_deser(f);
    char clipref_name[clipref_namelen + 1];
    fread(clipref_name, 1, clipref_namelen, f);
    if (clipref_namelen >= MAX_NAMELENGTH) clipref_namelen = MAX_NAMELENGTH - 1;
    clipref_name[clipref_namelen] = '\0';
    bool clipref_home = uint8_deser(f);

    ClipRef *cr = NULL;
    if (read_file_version_older_than("00.18")) {    
	uint8_t src_clip_index = uint8_deser(f);
	Clip *clip = track->tl->proj->clips[src_clip_index];
	cr = clipref_create(track, 0, CLIP_AUDIO, clip);
	strncpy(cr->name, clipref_name, clipref_namelen + 1);
    } else {
	enum clip_type t = uint8_deser(f);
	uint8_t src_clip_index = uint8_deser(f);
	switch (t) {
	case CLIP_AUDIO: {
	    Clip *clip = track->tl->proj->clips[src_clip_index];
	    cr = clipref_create(track, 0, CLIP_AUDIO, clip);
	}
	    break;
	case CLIP_MIDI: {
	    MIDIClip *mclip = track->tl->proj->midi_clips[src_clip_index];
	    cr = clipref_create(track, 0, CLIP_MIDI, mclip);
	}
	    break;
	default:
	    fprintf(stderr, "Error: source clip type %d not recognized\n", t);
	    return -1;
	}
    }
    if (!cr) {
	fprintf(stderr, "Unknown error: clipref not created\n");
	return -1;
    }
    cr->home = clipref_home;

    snprintf(cr->name, clipref_namelen + 1,  "%s", clipref_name);
    cr->tl_pos = int32_deser_le(f);
    cr->start_in_clip = uint32_deser_le(f);
    cr->end_in_clip = uint32_deser_le(f);
    uint32_deser_le(f); /* start ramp len */
    uint32_deser_le(f); /* end ramp len */

    if (read_file_version_at_or_above("00.20")) {
	cr->gain = float_deser40_le(f);
	cr->gain_ctrl = pow(cr->gain, 1.0 / VOL_EXP);
    }

    return 0;
}

static int jdaw_read_keyframe(FILE *f, Automation *a);

char *try_fix_api_route(char *route, int route_len);

static int jdaw_read_automation(FILE *f, Track *track, Timeline *tl)
{

    char hdr_buffer[4];
    fread(hdr_buffer, 1, 4, f);

    if (strncmp(hdr_buffer, hdr_auto, 4) != 0) {
	fprintf(stderr, "Error: .jdaw parsing error: \"AUTO\" indicator missing\n");
	return 1;
    }

    if (tl && !track && read_file_version_at_or_above("00.25")) {
	uint8_t track_index = uint8_deser(f);
	track = tl->tracks[track_index];
    }

    uint8_t type_byte = uint8_deser(f);

    Automation *a = NULL;
    AutomationType t = (AutomationType)type_byte;
    if (t == AUTO_ENDPOINT) {
	uint8_t route_len = uint8_deser(f);
	char route[route_len + 1];	
	fread(route, 1, route_len, f);
	route[route_len] = '\0';

	/* fprintf(stderr, "AUTO ROUTE: %s\n", route); */
	Endpoint *ep = api_endpoint_get(route);
	if (ep) {
	    /* fprintf(stderr, "==> EP route? %s\n", ep->local_id); */
	    /* user_global_api_print_all_routes(NULL); */
	    a = track_add_automation_from_endpoint(track, ep);
	    /* exit(0); */
	} else {
	    /* Horrible, stop it */
	    char *try = try_fix_api_route(route, route_len);
	    if (try) {
		log_tmp(LOG_DEBUG, "Automation route not found (\"%s\"), attempting fix...\n", route);
		ep = api_endpoint_get(try);
		if (!ep) {
		    log_tmp(LOG_DEBUG, "...failed to fix.\n");
		    log_tmp(LOG_ERROR, "Could not find automation endpoint at \"%s\" (or \"%s\")\n", route, try);
		    fprintf(stderr, "Endpoint not found at route \"%s\"\n", route);
		    return 1;
		}
		log_tmp(LOG_DEBUG, "...success, route found\n");
		a = track_add_automation_from_endpoint(track, ep);
		free(try);
	    }
	}
    } else {
	a = track_add_automation(track, t);
    }
    if (!a) {
	return 1;
    }
    a->val_type = (ValType)uint8_deser(f);

    if (read_file_version_older_than("00.15")) {    
	a->min = jdaw_val_deserialize_OLD(f, OLD_FLOAT_SER_W, a->val_type);
	a->max = jdaw_val_deserialize_OLD(f, OLD_FLOAT_SER_W, a->val_type);
	a->range = jdaw_val_deserialize_OLD(f, OLD_FLOAT_SER_W, a->val_type);
    } else {
	a->min = jdaw_val_deserialize(f, NULL);
	a->max = jdaw_val_deserialize(f, NULL);
	a->range = jdaw_val_deserialize(f, NULL);
    }
    bool read = (bool)uint8_deser(f);
    /* TODO: figure out how to initialize this */
    a->shown = (bool)uint8_deser(f);
    if (a->shown) {
	automation_show(a);
    }
    if (!read) {
	automation_toggle_read(a);
    }

    uint16_t num_keyframes = uint16_deser_le(f);
    
    a->num_keyframes = 0;
    
    while (num_keyframes > 0) {
	if (jdaw_read_keyframe(f, a) != 0) {
	    return 1;
	}
	num_keyframes--;
    }
    return 0;
}


static int jdaw_read_keyframe(FILE *f, Automation *a)
{
    char hdr_buffer[4];
    fread(hdr_buffer, 1, 4, f);
    if (strncmp(hdr_buffer, hdr_keyf, 4) != 0) {
	fprintf(stderr, "Error: .jdaw parsing error: \"KEYF\" indicator missing.\n");
	return 1;
    }
    int32_t pos = int32_deser_le(f);
    Value val;
    if (read_file_version_older_than("00.15")) {    
	val = jdaw_val_deserialize_OLD(f, OLD_FLOAT_SER_W, a->val_type);
    } else {
	val = jdaw_val_deserialize(f, NULL);
    }
    automation_insert_keyframe_at(a, pos, val);
    return 0;
}

static bool first_segment = true;

static int jdaw_read_click_segment(FILE *f, ClickTrack *ct, bool *more_segments);
static int jdaw_read_click_track(FILE *f, Timeline *tl)
{
    first_segment = true;
    char hdr_buf[4];
    fread(hdr_buf, 1, 4, f);
    if (strncmp(hdr_buf, hdr_click, 4) != 0) {
	fprintf(stderr, "Error: .jdaw parse error: \"CLICK\" indicator not found where expected\n");
	return 1;
    }
    ClickTrack *ct = timeline_add_click_track(tl);
    uint8_t namelen = uint8_deser(f);
    fread(ct->name, 1, namelen, f);
    ct->name[namelen] = '\0';

    float metronome_vol = float_deser40_le(f);
    bool muted = (bool)uint8_deser(f);

    if (muted) click_track_mute_unmute(ct);
    endpoint_write(&ct->metronome.vol_ep, (Value){.float_v = metronome_vol}, false, false, false, false);
    
    bool more_segments = true;
    while (more_segments) {
	if (jdaw_read_click_segment(f, ct, &more_segments) != 0) {
	    return 1;
	}
    }
    return 0;
    
}


static int jdaw_read_click_segment(FILE *f, ClickTrack *ct, bool *more_segments)
{
    char hdr_buf[4];
    fread(hdr_buf, 1, 4, f);
    if (strncmp(hdr_buf, hdr_click_segm, 4) != 0) {
	fprintf(stderr, "Error: .jdaw parse error: \"CTSG\" indicator not found where expected.\n");
	return 1;
    }

    int32_t start_pos = int32_deser_le(f);
    int32_deser_le(f); /* End pos:  unusued */
    int16_deser_le(f); /* First measure index:  unused */
    int32_t num_measures = int32_deser_le(f);
    float tempo;
    if (read_file_version_older_than("00.21")) {
	tempo = (float)int16_deser_le(f);;
    } else {
	tempo = float_deser40_le(f);
    }
    uint8_t num_beats = uint8_deser(f);
    uint8_t beat_subdivs[num_beats];
    fread(beat_subdivs, 1, num_beats, f);
    if (first_segment) {
	click_segment_set_config(ct->segments, num_measures, tempo, num_beats, beat_subdivs, 0);
	first_segment = false;
    } else {
	click_track_add_segment(ct, start_pos, num_measures, tempo, num_beats, beat_subdivs);
    }
    *more_segments = (bool)uint8_deser(f);
    return 0;
}

static int jdaw_read_tl_audio_routes(FILE *f, Timeline *tl)
{
    uint16_t total_number = uint16_deser_le(f);
    for (uint16_t i=0; i<total_number; i++) {
	char hdr_buf[sizeof(hdr_aud_rt)];
	fread(hdr_buf, 1, sizeof(hdr_aud_rt), f);
	if (strncmp(hdr_buf, hdr_aud_rt, sizeof(hdr_aud_rt)) != 0) {
	    fprintf(stderr, "Error: .jdaw parse error: \"AUDRT\" indicator not found where expected\n");
	    return 1;
	}
	uint8_t src_index = uint8_deser(f);
	uint8_t dst_index = uint8_deser(f);
	float amp_raw = float_deser40_le(f);
	Track *src = tl->tracks[src_index];
	Track *dst = tl->tracks[dst_index];
	bool saved_send_to_out = src->send_to_out;
	AudioRoute *r = track_add_audio_route(src, dst, 1.0);
	endpoint_write(&r->amp_ep, (Value){.float_v = amp_raw}, true, true, true, false);
	endpoint_write(&src->send_to_out_ep, (Value){.bool_v = saved_send_to_out}, true, true, true, false);
	/* endpoint_write( */
	/* AudioRoute *rt = a */
	
    }
    return 0;
}

static int jdaw_read_tl_automations(FILE *f, Timeline *tl)
{
    uint16_t total_number = uint16_deser_le(f);
    for (uint16_t i=0; i<total_number; i++) {
	jdaw_read_automation(f, NULL, tl);	
    }
    return 0;
}



/* #endif */


/* typedef struct project Project; */
/* int jdaw_read_file(Project *dst, const char *path) */
/* { */
/*     return 0; */
/* } */

/* void jdaw_write_project(const char *path) */
/* { */

/* } */
