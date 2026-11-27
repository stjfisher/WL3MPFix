#include "two_way_los_fog_copy.h"

wl3_fc_fit wl3_fc_fit_of(int disposed, const void *buffer, int length, int size, size_t held_cells) {
    if(disposed)return WL3_FC_DISPOSED;
    if(!buffer || length<=0)return WL3_FC_NO_TEXTURE;
    if(size<=0 || (int64_t)length!=(int64_t)size*size)return WL3_FC_SIZE_DISAGREES;
    if(size>WL3_FC_MAX_TEXTURE_SIZE)return WL3_FC_TOO_LARGE;
    if(held_cells && (size_t)length!=held_cells)return WL3_FC_RESIZED;
    return WL3_FC_FITS;
}
const char *wl3_fc_fit_text(wl3_fc_fit fit) {
    switch(fit) {
    case WL3_FC_FITS:return "it fits";
    case WL3_FC_DISPOSED:return "the fog has disposed of its buffers";
    case WL3_FC_NO_TEXTURE:return "the fog has no texture";
    case WL3_FC_SIZE_DISAGREES:return "the texture's length isn't its size squared";
    case WL3_FC_TOO_LARGE:return "the texture is larger than the copy's maximum";
    case WL3_FC_RESIZED:return "the texture was rebuilt at another size";
    }
    return "?";
}

static wl3_fc_step step(wl3_fc_action action, wl3_fc_reason reason) {
    wl3_fc_step s;s.action=action;s.reason=reason;return s;
}
wl3_fc_step wl3_fc_decide(wl3_fc_view v) {
    const int at_reload=v.ticks_here && v.reloaded && v.wanted;
    switch(v.holder) {
    case WL3_FC_HELD_HERE:
        if(!v.ticks_here)return step(WL3_FC_RELEASE,WL3_FC_BY_INSTANCE);
        if(!v.reloaded)return v.field_is_copy?step(WL3_FC_KEEP,WL3_FC_BY_NONE):step(WL3_FC_RELEASE,WL3_FC_BY_FIELD);
        if(!v.wanted)return step(WL3_FC_RELEASE,WL3_FC_BY_SWITCH);
        return v.fit==WL3_FC_FITS?step(WL3_FC_REFRESH,WL3_FC_BY_NONE):step(WL3_FC_RELEASE,WL3_FC_BY_FIT);
    case WL3_FC_UNHELD:
        if(!at_reload)return step(WL3_FC_KEEP,WL3_FC_BY_NONE);
        return v.fit==WL3_FC_FITS?step(WL3_FC_POINT,WL3_FC_BY_NONE):step(WL3_FC_KEEP,WL3_FC_BY_FIT);
    case WL3_FC_HELD_ELSEWHERE:
        if(!at_reload)return step(WL3_FC_KEEP,WL3_FC_BY_NONE);
        if(v.fit!=WL3_FC_FITS)return step(WL3_FC_KEEP,WL3_FC_BY_FIT);
        return v.can_park?step(WL3_FC_TAKE_OVER,WL3_FC_BY_NONE):step(WL3_FC_KEEP,WL3_FC_BY_PARKED);
    }
    return step(WL3_FC_KEEP,WL3_FC_BY_NONE);
}
const char *wl3_fc_reason_text(wl3_fc_reason reason) {
    switch(reason) {
    case WL3_FC_BY_NONE:return "no reason";
    case WL3_FC_BY_INSTANCE:return "the fog isn't FOWSystem.instance";
    case WL3_FC_BY_SWITCH:return "the local test switch is off";
    case WL3_FC_BY_FIT:return "the texture doesn't fit";
    case WL3_FC_BY_FIELD:return "the field changed outside a reload";
    case WL3_FC_BY_TEARDOWN:return "FOWSystem.OnDisable";
    case WL3_FC_BY_PARKED:return "every record of a previous holder is taken";
    }
    return "?";
}

void wl3_fc_cost_note(wl3_fc_cost *c, uint64_t us) {
    ++c->copies;c->sum_us+=us;c->last_us=us;
    if(us>c->max_us)c->max_us=us;
}
void wl3_fc_times_note(wl3_fc_times *t, uint32_t ms_of_day) {t->ms[t->count%WL3_FC_UPDATE_TIMES]=ms_of_day;++t->count;}
size_t wl3_fc_times_recent(const wl3_fc_times *t, uint32_t *out, size_t capacity) {
    size_t n=t->count<WL3_FC_UPDATE_TIMES?t->count:WL3_FC_UPDATE_TIMES,i;
    if(n>capacity)n=capacity;
    for(i=0;i<n;++i)out[i]=t->ms[(t->count-n+i)%WL3_FC_UPDATE_TIMES];
    return n;
}
