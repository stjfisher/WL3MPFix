#include "combat_turnlog_logic.h"

wl3_turnlog_site wl3_turnlog_call_site(uint32_t rva) {
    switch(rva) {
    case 0:return WL3_TURNLOG_SITE_OUTSIDE;
    case WL3_TURNLOG_RET_AUTO:return WL3_TURNLOG_SITE_AUTO;
    case WL3_TURNLOG_RET_BUTTON:return WL3_TURNLOG_SITE_BUTTON;
    case WL3_TURNLOG_RET_DEFERRED:return WL3_TURNLOG_SITE_DEFERRED;
    case WL3_TURNLOG_RET_KEY:return WL3_TURNLOG_SITE_KEY;
    case WL3_TURNLOG_RET_ACTION_BUTTON:return WL3_TURNLOG_SITE_ACTION_BUTTON;
    default:return WL3_TURNLOG_SITE_INDIRECT;
    }
}
const char *wl3_turnlog_site_name(wl3_turnlog_site site) {
    switch(site) {
    case WL3_TURNLOG_SITE_AUTO:return "auto";
    case WL3_TURNLOG_SITE_BUTTON:return "button";
    case WL3_TURNLOG_SITE_DEFERRED:return "deferred";
    case WL3_TURNLOG_SITE_KEY:return "key";
    case WL3_TURNLOG_SITE_ACTION_BUTTON:return "action-button";
    case WL3_TURNLOG_SITE_INDIRECT:return "indirect";
    case WL3_TURNLOG_SITE_OUTSIDE:return "outside";
    }
    return "?";
}

wl3_turnlog_outcome wl3_turnlog_request_outcome(int faction, int current_before, bool requested_after, bool phase_member) {
    if(phase_member)return WL3_TURNLOG_ACCEPTED_MEMBER;
    if(faction!=current_before)return WL3_TURNLOG_NOT_CURRENT;
    return requested_after?WL3_TURNLOG_ACCEPTED:WL3_TURNLOG_NOT_APPLIED;
}
const char *wl3_turnlog_outcome_name(wl3_turnlog_outcome outcome) {
    switch(outcome) {
    case WL3_TURNLOG_ACCEPTED:return "accepted";
    case WL3_TURNLOG_NOT_CURRENT:return "refused-not-current";
    case WL3_TURNLOG_NOT_APPLIED:return "refused-not-applied";
    case WL3_TURNLOG_ACCEPTED_MEMBER:return "accepted-member";
    }
    return "?";
}

static void refill(wl3_turnlog_rate *r, uint64_t now) {
    uint64_t gained;
    if(!r->primed){r->primed=true;r->tokens=WL3_TURNLOG_BURST;r->stamp=now;return;}
    if(now<r->stamp){r->stamp=now;return;}
    gained=(now-r->stamp)/WL3_TURNLOG_REFILL_MS;
    if(!gained)return;
    if(gained>=WL3_TURNLOG_BURST-r->tokens){r->tokens=WL3_TURNLOG_BURST;r->stamp=now;return;}
    r->tokens+=(unsigned)gained;
    r->stamp+=gained*WL3_TURNLOG_REFILL_MS;
}
wl3_turnlog_verdict wl3_turnlog_rate_take(wl3_turnlog_rate *r, uint64_t now_ms, unsigned *dropped) {
    wl3_turnlog_verdict verdict;
    refill(r,now_ms);
    verdict=wl3_log_cap_admit(r->written,WL3_TURNLOG_TOTAL);
    if(verdict==WL3_TURNLOG_DROP || !r->tokens){++r->suppressed;return WL3_TURNLOG_DROP;}
    --r->tokens;++r->written;
    *dropped=r->suppressed;r->suppressed=0;
    return verdict;
}

bool wl3_turnlog_repeat(wl3_turnlog_recent *recent, uintptr_t action, bool complete_on_entry, uint64_t now_ms) {
    if(!action)return false;
    for(unsigned i=0;i<WL3_TURNLOG_RECENT;++i)
        if(recent->action[i]==action) {
            bool recent_completion=now_ms>=recent->ms[i] && now_ms-recent->ms[i]<=WL3_TURNLOG_REPEAT_MS;
            recent->ms[i]=now_ms;
            return complete_on_entry && recent_completion;
        }
    recent->action[recent->next]=action;recent->ms[recent->next]=now_ms;
    recent->next=(recent->next+1)%WL3_TURNLOG_RECENT;
    return false;
}
