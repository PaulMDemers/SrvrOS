#ifndef DESKD_DISPLAY_SETTINGS_H
#define DESKD_DISPLAY_SETTINGS_H
/* Included by deskd.c: display transactions belong to the compositor, never to
 * the Settings process. All rectangles and packet sizes remain logical. */
static int display_ready(const struct session *s) {
    if(s->capture.busy || s->capture_pending || s->exiting)return 0;
    for(int i=0;i<session_capacity(s);i++) {
        const struct client *c=session_client(s,i);
        if(c->pid && (c->configure || c->awaiting || c->closing))return 0;
    }
    return 1;
}
static int display_mode_index(unsigned width,unsigned height) {
    int count=gfx_mode_count();
    if(count<0 || count>GFX_MODE_MAX)return -1;
    for(int i=0;i<count;i++) {struct gfx_mode m={0};if(!gfx_mode_get(i,&m) && m.width==width && m.height==height)return i;}
    return -1;
}
static void display_reply(struct session *s,int i,uint64_t serial,unsigned result) {
    struct desk_display_state state={0};struct display_runtime *d=&s->display;
    if(!d->info)return;
    state.width=d->info->width;state.height=d->info->height;state.scale=session_output_scale(s);
    state.capabilities=DESK_DISPLAY_CAP_SCALE|DESK_DISPLAY_CAP_FRACTIONAL_SCALE;
    if(d->info->flags&GFX_FLAG_MODE_SET)state.capabilities|=DESK_DISPLAY_CAP_MODE_SET;
    int count=gfx_mode_count();if(count>GFX_MODE_MAX)count=GFX_MODE_MAX;
    for(int n=0;n<count;n++) {struct gfx_mode m={0};if(gfx_mode_get(n,&m))break;
        state.modes[state.mode_count++]=(struct desk_display_mode){m.width,m.height};}
    if(!state.mode_count) {state.mode_count=1;state.modes[0]=(struct desk_display_mode){state.width,state.height};}
    state.phase=d->trial && !d->startup?DESK_DISPLAY_TRIAL:DESK_DISPLAY_IDLE;
    uint64_t now=srv_monotonic_us();
    if(d->trial && d->deadline>now)state.remaining_seconds=(d->deadline-now+999999)/1000000;
    struct desk_packet p=desk_packet_new(DESK_DISPLAY_STATE);p.serial=serial;p.generation=d->trial?d->token:0;p.value=result;
    memcpy(p.text,&state,sizeof(state));session_client(s,i)->display_reply=p;
}
static void display_notify(struct session *s,unsigned result) {
    for(int i=0;i<session_capacity(s);i++)if(session_client(s,i)->pid && desktop_window_at(&s->scene,i)->application==DESK_APP_SETTINGS)
        display_reply(s,i,session_client(s,i)->display_reply.type?session_client(s,i)->display_reply.serial:0,result);
}
static struct desk_rect display_fit(struct desk_rect r,int width,int height) {
    if(r.w>width-16)r.w=width-16;
    if(r.h>height-132)r.h=height-132;
    if(r.w>DESK_MAX_WIDTH+2)r.w=DESK_MAX_WIDTH+2;
    if(r.h>DESK_MAX_HEIGHT+45)r.h=DESK_MAX_HEIGHT+45;
    r.x=clamp(r.x,8,width-8-r.w);r.y=clamp(r.y,52,height-80-r.h);
    return r;
}
static struct desk_rect fit_view(struct desk_rect r,struct desk_rect old,struct desk_rect view) {
    /* Keep client minimums on very small screens and the title bar in reach. */
    r.x-=old.x;r.y-=old.y;
    r=display_fit(r,view.w<298?298:view.w,view.h<417?417:view.h);
    r.x+=view.x;r.y+=view.y;
    return r;
}
static void display_layout(struct session *s,unsigned old_scale,int old_width,int old_height,int restore) {
    struct display_runtime *d=&s->display;struct desk_canvas *canvas=d->canvas;
    struct desktop_layout before=s->layout;
    desktop_project(&s->layout,&d->info->layout,d->info->width,d->info->height,canvas->width,canvas->height);
    /* Close through the normal paths so focus and held-key switcher state are
     * restored even when a trial expires while an overlay is open. */
    if(s->scene.launcher_open)launcher_close(s);
    if(s->scene.calendar_open)calendar_close(s);
    if(s->scene.notifications.opened)notifications_close(s);
    cancel_input(s,s->pointer_buttons);s->scene.snap_preview=0;
    desk_popup_cancel(&s->scene.context);desk_menu_cancel(&s->scene.menu);
    desk_damage_init(&s->damage,canvas->width,canvas->height);
    clock_update(s,1);
    for(int i=0;i<session_capacity(s);i++) {
        struct client *c=session_client(s,i);struct desktop_window *w=desktop_window_at(&s->scene,i);if(!c->pid)continue;
        struct desk_rect previous=w->frame;
        int cx=previous.x+previous.w/2,cy=previous.y+previous.h/2;
        unsigned slot=desktop_nearest(&before,cx,cy);
        struct desk_rect old=before.views[slot];
        if(!old.w)old=desktop_viewport(old_width,old_height,s->side_by_side,cx);
        struct desk_rect view=s->layout.views[slot];
        if(!view.w)view=s->layout.views[desktop_nearest(&s->layout,cx,cy)];
        if(!view.w)view=desktop_viewport(canvas->width,canvas->height,s->side_by_side,
                                        old.x?canvas->width-1:0);
        struct desk_rect target=fit_view(previous,old,view);
        if(restore && i<d->window_count && d->windows[i].identity==c->identity) {
            target=d->windows[i].frame;w->restore=d->windows[i].restore;w->maximized=d->windows[i].maximized;
        } else if(w->maximized) {
            unsigned mode=DESKTOP_MAXIMIZE_PLACEMENT;struct desk_rect placed;
            if(before.views[slot].w)w->restore=fit_view(w->restore,old,view);
            for(unsigned side=DESKTOP_TILE_LEFT;side<=DESKTOP_TILE_RIGHT;side++)
                if(desktop_place_in(old,w->restore,side,&placed) && !memcmp(&placed,&previous,sizeof(placed)))mode=side;
            if((w->maximized&DESK_WINDOW_FULLSCREEN) && view.w>=280 && view.h>=240 &&
               view.w<=DESK_MAX_WIDTH && view.h<=DESK_MAX_HEIGHT)
                target=(struct desk_rect){view.x-1,view.y-44,view.w+2,view.h+45};
            else {
                w->maximized=DESK_WINDOW_MAXIMIZED;
                (void)desktop_place_in(view,w->restore,mode,&target);
            }
        }
        w->frame=target;
        if(old_scale!=session_scale(s) || previous.w!=target.w || previous.h!=target.h || c->awaiting) {
            c->resize_origin=target;c->resize_restore=w->restore;c->resize_maximized=w->maximized;
            c->generation++;c->configure=1;c->awaiting=1;c->progress=srv_ticks();
        }
    }
    s->scene.cursor_x=clamp(s->scene.cursor_x,0,canvas->width-1);s->scene.cursor_y=clamp(s->scene.cursor_y,0,canvas->height-1);
    desktop_project_point(&s->layout,&s->scene.cursor_x,&s->scene.cursor_y);
    s->gap_x=s->gap_y=0;
    desktop_notice_view_configure(&s->scene.notifications,canvas->width,canvas->height);
    global_menu_rebuild(s);desk_damage_add(&s->damage,(struct desk_rect){0,0,canvas->width,canvas->height});d->changed=1;
}
static int display_refresh(struct session *s) {
    struct gfx_info actual={0},*info=s->display.info;
    if(gfx_info(&actual) || actual.width!=info->width || actual.height!=info->height)return 0;
    if(!memcmp(&actual.layout,&info->layout,sizeof(actual.layout)))return 1;
    *info=actual;
    display_layout(s,session_scale(s),s->damage.width,s->damage.height,0);
    if(s->trace) {
        unsigned count=0;
        for(unsigned i=0;i<SRV_DISPLAY_SLOTS;i++)if(s->layout.views[i].w)count++;
        desk_log("deskd: display outputs=%u\n",count);
    }
    return 1;
}
static void display_cleanup(struct session *s) {
    struct display_runtime *d=&s->display;
    if(d->previous_canvas.pixels)desk_pixels_free(d->previous_canvas.pixels,desk_canvas_pixel_width(&d->previous_canvas),desk_canvas_pixel_height(&d->previous_canvas));
    if(d->windows)munmap(d->windows,d->windows_bytes);
    d->previous_canvas=(struct desk_canvas){0};d->windows=NULL;d->windows_bytes=0;d->window_count=0;
}
static uint32_t *display_canvas_alloc(unsigned width,unsigned height,unsigned scale) {
    if(!desk_scale_fractional(scale) || (width<=3840 && height<=2160))return desk_pixels_alloc(width,height);
    /* The fraction is drawn into a full 2x canvas, which can exceed scanout
     * dimensions. The 3840x2160 display cap bounds it to 6144x3456. */
    void *pixels=mmap(NULL,(size_t)width*height*4,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    return pixels==MAP_FAILED?NULL:pixels;
}
/* Prepare the CPU backing before touching scanout. Kernel mode changes either
 * succeed with fenced presentation or report their actual safe recovery state. */
static unsigned display_change(struct session *s,unsigned pw,unsigned ph,unsigned scale,int restore) {
    struct display_runtime *d=&s->display;struct desk_canvas next={0};
    if(!d->canvas || !d->info || !desk_scale_valid(scale) || pw>3840 || ph>2160 || pw<640 || ph<480)return DESK_DISPLAY_INVALID;
    unsigned width=desk_scale_logical(pw,scale),height=desk_scale_logical(ph,scale);
    unsigned density=desk_scale_density(scale);
    if(width<640 || height<480)return DESK_DISPLAY_INVALID;
    int mode=display_mode_index(pw,ph);
    int mode_change=pw!=d->info->width || ph!=d->info->height;
    if(mode_change && (!(d->info->flags&GFX_FLAG_MODE_SET) || mode<0))return DESK_DISPLAY_UNSUPPORTED;
    uint64_t needed=s->cache_bytes;
    if(!restore)for(int i=0;i<session_capacity(s);i++)if(session_client(s,i)->pid) {
        struct desk_rect r=display_fit(desktop_window_at(&s->scene,i)->frame,width,height);
        needed+=(uint64_t)(r.w-2)*(r.h-45)*4*density*density;
        if(needed>DESKD_CACHE_BUDGET)return DESK_DISPLAY_FAILED;
    }
    int reuse=restore && d->previous_canvas.pixels && d->previous_canvas.width==(int)width && d->previous_canvas.height==(int)height && desk_canvas_scale(&d->previous_canvas)==density;
    if(desk_scale_fractional(scale) && !d->fractional_band) {
        d->fractional_band=desk_pixels_alloc(DESKTOP_OUTPUT_WIDTH_MAX,DESKTOP_OUTPUT_BAND_ROWS);
        if(!d->fractional_band)return DESK_DISPLAY_FAILED;
    }
    if(reuse)next=d->previous_canvas;
    else {
        uint32_t *pixels=display_canvas_alloc(width*density,height*density,scale);if(!pixels)return DESK_DISPLAY_FAILED;
        if(desk_canvas_init_scaled(&next,pixels,width,height,width*density,density)) {desk_pixels_free(pixels,width*density,height*density);return DESK_DISPLAY_FAILED;}
    }
    if(mode_change && gfx_mode_set(mode)) {
        if(!reuse)desk_pixels_free(next.pixels,width*density,height*density);
        /* Try restoring the prior presentation once. A successful recovery is
         * still a failed request, with the existing desktop untouched. */
        int prior=display_mode_index(d->info->width,d->info->height);
        if(prior>=0 && !gfx_mode_set(prior))return DESK_DISPLAY_FAILED;
        struct gfx_info actual={0};
        if(gfx_info(&actual)) {d->fatal=1;return DESK_DISPLAY_FAILED;}
        /* An inherited VGA recovery remains usable without a fenced presenter.
         * Reconcile it through the same bounded canvas path on the next turn. */
        *d->info=actual;d->abort=d->trial;
        unsigned recovery_scale=session_output_scale(s);
        if(desk_scale_logical(actual.width,recovery_scale)<640 || desk_scale_logical(actual.height,recovery_scale)<480)recovery_scale=1;
        if(display_change(s,actual.width,actual.height,recovery_scale,restore)!=DESK_DISPLAY_OK)d->fatal=1;
        return DESK_DISPLAY_FAILED;
    }
    struct gfx_info actual={0};if(gfx_info(&actual) || actual.width!=pw || actual.height!=ph) {
        if(!reuse)desk_pixels_free(next.pixels,width*density,height*density);
        d->fatal=1;return DESK_DISPLAY_FAILED;
    }
    unsigned previous_scale=session_scale(s);int old_width=d->canvas->width,old_height=d->canvas->height;
    struct desk_canvas previous=*d->canvas;*d->canvas=next;*d->info=actual;s->scale=density;d->scale=scale;
    if(reuse)d->previous_canvas=(struct desk_canvas){0};
    if(!restore && !d->previous_canvas.pixels)d->previous_canvas=previous;
    else desk_pixels_free(previous.pixels,desk_canvas_pixel_width(&previous),desk_canvas_pixel_height(&previous));
    display_layout(s,previous_scale,old_width,old_height,restore);
    desk_log("deskd: display-applied physical=%ux%u logical=%ux%u scale=%u restore=%d\n",pw,ph,width,height,scale,restore);
    return DESK_DISPLAY_OK;
}
static unsigned display_revert(struct session *s) {
    struct display_runtime *d=&s->display;
    unsigned result=display_change(s,d->previous_info.width,d->previous_info.height,d->previous_scale,1);
    if(result==DESK_DISPLAY_OK) {
        d->trial=0;d->startup=0;d->abort=0;display_cleanup(s);display_notify(s,DESK_DISPLAY_OK);
        desk_log("deskd: display-reverted\n");
    }
    return result;
}
/* One bit per quarter step from 1x through 2x, retained after log wrap. */
static unsigned display_scale_bit(const struct session *s) {
    return 1u << (desk_scale_quarters(session_output_scale(s))-4);
}
static void display_received(struct session *s,int i,const struct desk_packet *p) {
    struct client *c=session_client(s,i);struct display_runtime *d=&s->display;
    unsigned result=DESK_DISPLAY_OK;
    if(!p->serial || c->closing || !d->canvas || !d->info)return;
    if(p->value==DESK_DISPLAY_QUERY) {display_reply(s,i,p->serial,result);return;}
    if(s->parked || s->park_requested) {display_reply(s,i,p->serial,DESK_DISPLAY_BUSY);return;}
    if(!s->scene.apps || desktop_window_at(&s->scene,i)->application!=DESK_APP_SETTINGS || s->scene.focus!=i || s->exiting)result=DESK_DISPLAY_INVALID;
    else if(p->value==DESK_DISPLAY_APPLY) {
        if(d->trial || !display_ready(s) || s->preferences.loading)result=DESK_DISPLAY_BUSY;
        else if(p->width==d->info->width && p->height==d->info->height && p->x==(int)session_output_scale(s))result=DESK_DISPLAY_INVALID;
        else {
            d->window_count=session_capacity(s);d->windows_bytes=(size_t)d->window_count*sizeof(*d->windows);
            d->windows=mmap(NULL,d->windows_bytes,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
            if(d->windows==MAP_FAILED) {d->windows=NULL;result=DESK_DISPLAY_FAILED;}
            else {
                for(int n=0;n<d->window_count;n++) {const struct desktop_window *w=desktop_window_at(&s->scene,n);
                    d->windows[n]=(struct display_window_backup){session_client(s,n)->identity,w->frame,w->restore,w->maximized};}
                d->previous_info=*d->info;d->previous_scale=session_output_scale(s);d->owner=c->identity;
                result=display_change(s,p->width,p->height,p->x,0);
                if(result==DESK_DISPLAY_OK) {
                    d->applied_scales|=display_scale_bit(s);
                    d->trial=1;d->token++;if(!d->token)d->token++;d->deadline=(uint64_t)srv_monotonic_us()+15000000;
                }
                else display_cleanup(s);
            }
        }
    } else if(p->value==DESK_DISPLAY_KEEP || p->value==DESK_DISPLAY_REVERT) {
        if(!d->trial || d->owner!=c->identity || p->generation!=d->token)result=DESK_DISPLAY_INVALID;
        else if(p->value==DESK_DISPLAY_REVERT) {
            unsigned scale_bit=display_scale_bit(s);
            result=display_revert(s);
            if(result==DESK_DISPLAY_OK)d->reverted_scales|=scale_bit;
        }
        else if(!display_ready(s) || d->abort || (uint64_t)srv_monotonic_us()>=d->deadline)result=DESK_DISPLAY_BUSY;
        else {
            struct desk_preferences value=s->preferences.value;
            value.display_width=d->info->width;value.display_height=d->info->height;value.display_scale=session_output_scale(s);
            if(desktop_preferences_set(&s->preferences,&value,DESK_PREF_DISPLAY,srv_ticks())<0)result=DESK_DISPLAY_FAILED;
            else {d->kept_scales|=display_scale_bit(s);d->trial=0;display_cleanup(s);preferences_changed(s);desk_log("deskd: display-kept scale=%u resolution=%llux%llu\n",value.display_scale,(unsigned long long)d->info->width,(unsigned long long)d->info->height);}
        }
    } else result=DESK_DISPLAY_INVALID;
    display_reply(s,i,p->serial,result);
}
static void display_tick(struct session *s) {
    struct display_runtime *d=&s->display;if(!d->info || !d->canvas)return;
    if(d->trial) {
        if(d->startup && !d->abort && display_ready(s)) {d->trial=0;d->startup=0;display_cleanup(s);display_notify(s,DESK_DISPLAY_OK);return;}
        int owner=d->startup;for(int i=0;i<session_capacity(s);i++)if(session_client(s,i)->pid && session_client(s,i)->identity==d->owner && !session_client(s,i)->closing)owner=1;
        int expired=(uint64_t)srv_monotonic_us()>=d->deadline;
        if(!owner || d->abort || s->exiting || expired) {
            unsigned timed_out=expired && owner && !d->abort && !s->exiting && !d->startup?display_scale_bit(s):0;
            if(display_revert(s)!=DESK_DISPLAY_OK) {d->trial=0;d->startup=0;d->abort=0;display_cleanup(s);display_notify(s,DESK_DISPLAY_FAILED);snprintf(s->scene.notice,sizeof(s->scene.notice),"Display recovery failed. Current settings were not saved.");}
            else d->timed_out_scales|=timed_out;
        }
    } else if(!d->restore_done && !s->preferences.loading && display_ready(s)) {
        d->restore_done=1;const struct desk_preferences *p=&s->preferences.value;
        /* Keep records both dimensions, even at the inherited resolution.
         * Zero dimensions with the factory 1x value mean no display choice. */
        unsigned pw=p->display_width?p->display_width:d->info->width,ph=p->display_height?p->display_height:d->info->height;
        if(s->usb_home && (pw!=d->info->width || ph!=d->info->height)) {
            desk_log("air62-home: ignoring display dimensions from another panel\n");
            return;
        }
        int inherit_scale=!p->display_width && p->display_scale==1;
        unsigned scale=d->explicit_scale || inherit_scale ? session_output_scale(s) : p->display_scale;
        if(pw!=d->info->width || ph!=d->info->height || scale!=session_output_scale(s)) {
            d->window_count=session_capacity(s);d->windows_bytes=(size_t)d->window_count*sizeof(*d->windows);
            d->windows=mmap(NULL,d->windows_bytes,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
            if(d->windows==MAP_FAILED) {d->windows=NULL;return;}
            for(int n=0;n<d->window_count;n++) {const struct desktop_window *w=desktop_window_at(&s->scene,n);
                d->windows[n]=(struct display_window_backup){session_client(s,n)->identity,w->frame,w->restore,w->maximized};}
            d->previous_info=*d->info;d->previous_scale=session_output_scale(s);
            unsigned result=display_change(s,pw,ph,scale,0);
            if(result) {display_cleanup(s);desk_log("deskd: saved display unavailable result=%u\n",result);}
            else {d->trial=1;d->startup=1;d->deadline=(uint64_t)srv_monotonic_us()+15000000;}
        }
    }
}
/* Captures keep their existing bounded logical dimensions. Average native
 * samples instead of reading a physical-stride buffer as tightly packed 1x. */
static void capture_tick_scaled(struct session *s,const struct desk_canvas *canvas) {
    unsigned scale=desk_canvas_scale(canvas);uint32_t *logical=NULL;
    int snapshot=s->capture_owner?capture_owner_state(s->capture_owner)==CAPTURE_OWNER_PREPARED:
        (s->worker?life_state(&s->worker->prepare.state)==LIFE_DONE:s->capture_pending);
    if(scale==1 || !snapshot) {capture_tick(s,scale==1?canvas->pixels:NULL);return;}
    if(canvas->width<=0 || canvas->height<=0 || !desk_capture_bytes(canvas->width,canvas->height)) {
        capture_tick(s,NULL);return;
    }
    logical=desk_pixels_alloc(canvas->width,canvas->height);
    if(logical)for(int y=0;y<canvas->height;y++)for(int x=0;x<canvas->width;x++) {
        unsigned red=0,green=0,blue=0;
        for(unsigned dy=0;dy<scale;dy++)for(unsigned dx=0;dx<scale;dx++) {
            uint32_t pixel=canvas->pixels[(size_t)(y*scale+dy)*canvas->stride+x*scale+dx];
            red+=(pixel>>16)&255;green+=(pixel>>8)&255;blue+=pixel&255;
        }
        unsigned samples=scale*scale;logical[(size_t)y*canvas->width+x]=((red/samples)<<16)|((green/samples)<<8)|(blue/samples);
    }
    capture_tick(s,logical);desk_pixels_free(logical,canvas->width,canvas->height);
}
#endif
