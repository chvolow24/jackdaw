#include "api.h"
#include "color.h"
#include "consts.h"
#include "endpoint.h"
#include "endpoint_callbacks.h"
#include "layout.h"
#include "log.h"
#include "project.h"
#include "session.h"
#include "status.h"
#include "test.h"
#include "textbox.h"
#include "user_event.h"
#include "window.h"

extern Window *main_win;
extern struct colors colors;

TEST_FN_DECL(timeline_track_array_integrity, Timeline *tl);

static int track_proc_order_cmp(const void *a, const void *b)
{
    const Track *track_a = *((Track **)a);
    const Track *track_b = *((Track **)b);
    return track_b->proc_order - track_a->proc_order;
}

void timeline_resort_tracks_proc_order(Timeline *tl)
{
    const struct sa_data tpo_sd = sa_get_wr(&tl->tracks_proc_order);
    Track *tpo[tpo_sd.len];
    sa_copy(&tpo_sd, tpo, tpo_sd.len);
    qsort(tpo, tpo_sd.len, sizeof(Track *), track_proc_order_cmp);
    sa_set(&tpo_sd, tpo, tpo_sd.len);
    TEST_FN_CALL(timeline_track_array_integrity, tl);
}


static void track_reset_proc_order(Track *track)
{
    const struct sa_data routes = sa_get_rdonly(&track->routes);
    if (routes.len == 0) track->proc_order = 0;
    for (int i=0; i<routes.len; i++) {
        AudioRoute *rt = *(AudioRoute *const *)sa_at(&routes, i);
	int order = rt->dst->proc_order + 1;
	if (order > track->proc_order) {
	    track->proc_order = order;
	}
    }
    const struct sa_data routes_in = sa_get_rdonly(&track->routes_in);
    for (int i=0; i<routes_in.len; i++) {
        AudioRoute *rt = *(AudioRoute *const *)sa_at(&routes_in, i);
	track_reset_proc_order(rt->src);
    }
}

static bool proposed_route_has_feedback(Track *og_src, Track *src, Track *dst)
{
    if (dst == og_src) return true;
    const struct sa_data dst_routes = sa_get_rdonly(&dst->routes);
    for (int i=0; i<dst_routes.len; i++) {
        AudioRoute *dst_rt = *(AudioRoute *const *)sa_at(&dst_routes, i);
	bool childret = proposed_route_has_feedback(og_src, dst, dst_rt->dst);
	if (childret) return true;
    }
    return false;
}

static void audio_route_remove(AudioRoute *rt);

void audio_route_destroy(AudioRoute *rt)
{
    if (rt->tl_gui.out_tb) {
	textbox_destroy(rt->tl_gui.out_tb);
    }
    free(rt);
}


/*------ One-sided remove/reinsert functions; no TL resorting --------*/


/* Remove from dst->route_ins, not src->routes */
static void audio_route_remove_from_dst(AudioRoute *rt)
{
    bool displace = false;
    const struct sa_data sd = sa_get_wr(&rt->dst->routes_in);
    AudioRoute *dst_routes_in[sd.len];
    sa_copy(&sd, dst_routes_in, sd.len);
    for (int i=0; i<sd.len - 1; i++) {
	if (dst_routes_in[i] == rt) {
	    displace = true;
	}
	if (displace) {
	    dst_routes_in[i] = dst_routes_in[i + 1];
	}
    }
    sa_set(&sd, dst_routes_in, sd.len - 1);
}

/* Remove from src->routes, not dst->route_ins */
static void audio_route_remove_from_src(AudioRoute *rt)
{
    bool displace = false;
    const struct sa_data sd = sa_get_wr(&rt->src->routes);
    AudioRoute *src_routes[sd.len];
    sa_copy(&sd, src_routes, sd.len);
    for (int i=0; i<sd.len - 1; i++) {
	if (src_routes[i] == rt) {	    
	    displace = true;
	}
	if (displace) {
	    src_routes[i] = src_routes[i + 1];
	}
    }
    sa_set(&sd, src_routes, sd.len - 1);
    if (rt->tl_gui.out_tb)
	layout_remove_child(rt->tl_gui.out_tb->layout);
}

static void audio_route_reinsert_on_dst(AudioRoute *rt)
{
    sa_append(&rt->dst->routes_in, &rt);
}

static void audio_route_reinsert_on_src(AudioRoute *rt)
{
    sa_append(&rt->src->routes, &rt);
    if (rt->tl_gui.out_tb)
	layout_insert_child_at(rt->tl_gui.out_tb->layout, rt->tl_gui.out_tb->layout->cached_parent, rt->tl_gui.out_tb->layout->index);
}

/*------ global route remove / reinsert ------------------------------*/


static void audio_route_remove(AudioRoute *rt)
{
    audio_route_remove_from_src(rt);
    audio_route_remove_from_dst(rt);   
    track_reset_proc_order(rt->src);
    rt->deleted = true;
    api_node_deregister(&rt->api_node);
    
    if (sa_len(&rt->src->routes) == 0) {
	endpoint_write(&rt->src->send_to_out_ep, (Value){.bool_v = true}, true, true, true, false);
    }
}

static void audio_route_reinsert(AudioRoute *rt)
{
    audio_route_reinsert_on_src(rt);
    audio_route_reinsert_on_dst(rt);
    track_reset_proc_order(rt->src);
    rt->deleted = false;
    api_node_reregister(&rt->api_node);
    if (sa_len(&rt->src->routes) == 1) {
	endpoint_write(&rt->src->send_to_out_ep, (Value){.bool_v = false}, true, true, true, false);
    }
    /* timeline_resort_tracks_proc_order(rt->src->tl); */
}


/*------ track deletion management -----------------------------------*/

void audio_route_track_deleted(Track *track)
{
    /* The timeline num tracks value has not been updated */
    const struct sa_data routes = sa_get_rdonly(&track->routes);
    const struct sa_data routes_in = sa_get_rdonly(&track->routes_in);
    for (int i=0; i<routes.len; i++) {
        AudioRoute *rt = *(AudioRoute *const *)sa_at(&routes, i);
	audio_route_remove_from_dst(rt);
	track_reset_proc_order(rt->dst);
    }
    for (int i=0; i<routes_in.len; i++) {
        AudioRoute *rt = *(AudioRoute *const *)sa_at(&routes_in, i);
	audio_route_remove_from_src(rt);
	track_reset_proc_order(rt->src);
    }

}

/* Call at a high-level (e.g. in response to single user action)
   Call only after tl->num_tracks has been updated.
*/
void audio_route_track_undeleted(Track *track)
{
    const struct sa_data routes = sa_get_rdonly(&track->routes);
    const struct sa_data routes_in = sa_get_rdonly(&track->routes_in);
    for (int i=0; i<routes.len; i++) {
        AudioRoute *rt = *(AudioRoute *const *)sa_at(&routes, i);
	audio_route_reinsert_on_dst(rt);
	track_reset_proc_order(rt->dst);
    }
    for (int i=0; i<routes_in.len; i++) {
        AudioRoute *rt = *(AudioRoute *const *)sa_at(&routes_in, i);
	audio_route_reinsert_on_src(rt);
	track_reset_proc_order(rt->src);
    }
}

/*--------------------------------------------------------------------*/




NEW_EVENT_FN(undo_add_audio_route, "undo add audio route")
{
    AudioRoute *rt = obj1;
    audio_route_remove(rt);
    timeline_resort_tracks_proc_order(rt->src->tl);
}}

NEW_EVENT_FN(redo_add_audio_route, "redo add audio route")
{
    AudioRoute *rt = obj1;
    audio_route_reinsert(rt);
    timeline_resort_tracks_proc_order(rt->src->tl);
}}

NEW_EVENT_FN(dispose_forward_add_audio_route, "")
    audio_route_destroy(obj1);
}

static void rt_vol_dsp_cb(Endpoint *ep)
{
    AudioRoute *r = ep->xarg3;
    float new_ctrl_val = endpoint_read(ep, NULL).float_v;
    r->amp = pow(new_ctrl_val, VOL_EXP);
}



AudioRoute *track_add_audio_route(Track *track, Track *dst, float init_amp)
{
    if (!dst || !track) {
	log_tmp(LOG_ERROR, "Call to track_add_audio_route with one or more null arg: src %p, dst %p\n", track, dst);
	return NULL;
    }
    const struct sa_data routes_sd = sa_get_wr(&track->routes);
    if (routes_sd.len == TRACK_MAX_AUDIO_ROUTES) {
	status_set_errstr("No more than %d audio routes allowed on track\n", TRACK_MAX_AUDIO_ROUTES);
        sa_discard(&routes_sd);
	return NULL;
    }
    
    AudioRoute *routes[routes_sd.len + 1];
    sa_copy(&routes_sd, routes, routes_sd.len);
    for (int i=0; i<routes_sd.len; i++) {
	if (routes[i]->dst == dst) {
	    status_set_errstr("Track \"%s\" already has route to \"%s\"\n", track->name, dst->name);
            sa_discard(&routes_sd);
	    return NULL;
	}
    }

    if (proposed_route_has_feedback(track, track, dst)) {
	status_set_errstr("No feedback audio routes\n");
        sa_discard(&routes_sd);
	return NULL;
    }
    
    AudioRoute *r = calloc(1, sizeof(AudioRoute));
    r->dst = dst;
    r->src = track;
    r->amp = init_amp;
    status_set_alertstr("Established route: %s => %s (%d steps to out)\n", track->name, dst->name, track->proc_order);
    Layout *outs_lt = layout_get_child_by_name_recursive(track->inner_layout, "outs");
    outs_lt->h.value = 1.0 - 2 * TRACK_PAD_CLIPREFS_SCALE;
    outs_lt->y.type = SCALE;
    outs_lt->y.value = TRACK_PAD_CLIPREFS_SCALE;
    layout_reset(outs_lt);
    Layout *parent;
    if (outs_lt->num_children == 0) {
	parent = layout_add_child(outs_lt);
	parent->w.type = SCALE;
	parent->w.value = 1.0;
	parent->h.type = SCALE;
	parent->h.value = 1.0;
	layout_reset(parent);
    } else {
	parent = outs_lt->children[0];
    }
    Layout *out_tb_lt = layout_add_child(parent);
    out_tb_lt->w.type = SCALE;
    out_tb_lt->w.value = 1.0;
    /* out_tb_lt->y.type = STACK; */
    out_tb_lt->y.type = STACK;
    /* out_tb_lt->y.value = 4 + 20 * (track->num_routes - 1); */
    out_tb_lt->h.type = SCALE;
    out_tb_lt->h.value = 0.25;
    layout_reset(out_tb_lt);
    /* if (r->src->num_routes < 3) { */
    r->tl_gui.out_tb = textbox_create_from_str(
	dst->name,
	out_tb_lt,
	main_win->mono_bold_font,
	12,
	main_win);
    textbox_style(
	r->tl_gui.out_tb,
	CENTER,
	true,
	&dst->color,
	&colors.white);
    textbox_set_pad(r->tl_gui.out_tb, 4, 2);
    if (sa_len(&r->src->routes) == 3 && !r->src->route_ellipsis) {
	Layout *route_ellipsis_lt = layout_add_child(outs_lt);
	route_ellipsis_lt->y.type = SCALE;
	route_ellipsis_lt->y.value = 0.75;
	route_ellipsis_lt->h.type = SCALE;
	route_ellipsis_lt->h.value = 0.25;
	route_ellipsis_lt->w.type = SCALE;
	route_ellipsis_lt->w.value = 1.0;
	layout_reset(route_ellipsis_lt);
	r->src->route_ellipsis = textbox_create_from_str(
	    "...",
	    route_ellipsis_lt,
	    main_win->mono_bold_font,
	    12,
	    main_win);
	textbox_style(
	    r->src->route_ellipsis,
	    CENTER,
	    false,
	    &colors.light_grey,
	    &colors.black);
	    
	
    }

    api_node_register(&r->api_node, &r->src->audio_routing_api_node, dst->name, NULL);
    endpoint_init(
	&r->amp_ep,
	&r->amp_raw,
	JDAW_FLOAT,
	"amp",
	"Amp",
	JDAW_THREAD_DSP,
	component_gui_cb, NULL, rt_vol_dsp_cb,
	NULL, NULL, r, NULL);
    endpoint_set_allowed_range(
	&r->amp_ep,
	(Value){.float_v=0.0},
	(Value){.float_v=TRACK_VOL_MAX_PRE_EXP});
    endpoint_set_default_value(&r->amp_ep, (Value){.float_v = 1.0});
    endpoint_write_default(&r->amp_ep);
    api_endpoint_register(&r->amp_ep, &r->api_node);


    /* Add the route to both tracks */
    routes[routes_sd.len] = r;
    int32_t new_len = routes_sd.len + 1;
    sa_set(&routes_sd, routes, new_len);
    sa_append(&dst->routes_in, &r);

    /* Resort tracks */
    track_reset_proc_order(track);
    timeline_resort_tracks_proc_order(track->tl);

    atomic_store_explicit(&main_win->needs_redraw, true, memory_order_relaxed);

    user_event_push(
	undo_add_audio_route,
	redo_add_audio_route,
	NULL, dispose_forward_add_audio_route,
	r, NULL,
	(Value){0}, (Value){0},
	(Value){0}, (Value){0},
	0, 0, false, false);
    TEST_FN_CALL(timeline_track_array_integrity, track->tl);

    /* If src has no previous dsts, do not send to out by default */
    if (new_len == 1) {
	endpoint_write(&track->send_to_out_ep, (Value){.bool_v = false}, true, true, true, false);
    }
    return r;
}

NEW_EVENT_FN(undo_delete_audio_route, "undo delete audio route")
{
    AudioRoute *rt = obj1;
    audio_route_reinsert(rt);
    timeline_resort_tracks_proc_order(rt->src->tl);    
}}

NEW_EVENT_FN(redo_delete_audio_route, "redo delete audio route")
{
    AudioRoute *rt = obj1;
    audio_route_remove(rt);
    timeline_resort_tracks_proc_order(rt->src->tl);    

}}

NEW_EVENT_FN(dispose_delete_audio_route, "")
{
    AudioRoute *rt = obj1;
    audio_route_destroy(rt);
}}


void audio_route_delete(AudioRoute *rt)
{
    audio_route_remove(rt);
    timeline_resort_tracks_proc_order(rt->src->tl);
    
    user_event_push(
	undo_delete_audio_route,
	redo_delete_audio_route,
	dispose_delete_audio_route, NULL,
	rt, NULL,
	(Value){0}, (Value){0},
	(Value){0}, (Value){0},
	0, 0, false, false);
    TEST_FN_CALL(timeline_track_array_integrity, rt->src->tl);

}
