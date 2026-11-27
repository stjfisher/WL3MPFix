#include "recover_after_combat_logic.h"
#include <stdarg.h>
#include <stdio.h>

wl3_rac_fight wl3_rac_fight_verdict(bool host,bool won,bool merging) {
    if(!host)return WL3_RAC_NOT_HOST;
    if(!won)return WL3_RAC_LOST;
    return merging?WL3_RAC_MERGING:WL3_RAC_RUN;
}
const char *wl3_rac_fight_label(wl3_rac_fight verdict) {
    switch(verdict) {
    case WL3_RAC_RUN:return "won";
    case WL3_RAC_NOT_HOST:return "not the host";
    case WL3_RAC_LOST:return "lost";
    case WL3_RAC_MERGING:return "merging into another fight";
    }
    return "?";
}

wl3_rac_action wl3_rac_classify(const wl3_rac_character *c) {
    if(c->vehicle)return WL3_RAC_SKIP_VEHICLE;
    if(!c->player)return WL3_RAC_SKIP_NOT_PLAYER;
    if(!c->in_party)return WL3_RAC_SKIP_GONE;
    switch(c->state) {
    case WL3_RAC_DEAD:return WL3_RAC_SKIP_DEAD;
    /* Raised only when incapacitated, as at the doctor. A downed character's heal revives it through Pc.Heal_Server
     * and stands it up through Pc.Heal_Client on every peer, which acts only from state 1 or 3: raised first, that
     * stand-up would be skipped. */
    case WL3_RAC_ALIVE:case WL3_RAC_DOWNED:return c->other_fight?WL3_RAC_SKIP_OTHER_FIGHT:WL3_RAC_HEAL;
    case WL3_RAC_INCAPACITATED:return c->other_fight?WL3_RAC_SKIP_OTHER_FIGHT:WL3_RAC_RAISE;
    }
    return WL3_RAC_SKIP_UNKNOWN_STATE;
}
bool wl3_rac_in_heal_list(wl3_rac_action action) {
    switch(action) {
    case WL3_RAC_RAISE:case WL3_RAC_HEAL:return true;
    case WL3_RAC_SKIP_VEHICLE:case WL3_RAC_SKIP_NOT_PLAYER:case WL3_RAC_SKIP_GONE:case WL3_RAC_SKIP_DEAD:
    case WL3_RAC_SKIP_OTHER_FIGHT:case WL3_RAC_SKIP_UNKNOWN_STATE:return false;
    }
    return false;
}
const char *wl3_rac_action_label(wl3_rac_action action) {
    switch(action) {
    case WL3_RAC_RAISE:return "raised";
    case WL3_RAC_HEAL:return "healed";
    case WL3_RAC_SKIP_VEHICLE:return "the Kodiak";
    case WL3_RAC_SKIP_NOT_PLAYER:return "not a player's";
    case WL3_RAC_SKIP_GONE:return "left the party";
    case WL3_RAC_SKIP_DEAD:return "dead";
    case WL3_RAC_SKIP_OTHER_FIGHT:return "in another fight";
    case WL3_RAC_SKIP_UNKNOWN_STATE:return "unknown state";
    }
    return "?";
}

static bool repeats_earlier(const wl3_rac_character *entries,size_t i) {
    for(size_t j=0;j<i;++j)if(entries[j].pc==entries[i].pc)return true;
    return false;
}
void wl3_rac_plan_build(const wl3_rac_character *entries,size_t n,size_t unread,wl3_rac_plan *out) {
    out->count=out->raised=out->heal_list=out->skipped=0;out->dropped=unread;
    for(size_t i=0;i<n;++i) {
        const wl3_rac_character *c=&entries[i];wl3_rac_action action;
        if(!c->pc || repeats_earlier(entries,i))continue;
        if(out->count==WL3_RAC_MAX){++out->dropped;continue;}
        action=wl3_rac_classify(c);
        out->who[out->count]=*c;out->action[out->count]=action;++out->count;
        if(action==WL3_RAC_RAISE)++out->raised;
        if(wl3_rac_in_heal_list(action))++out->heal_list;else ++out->skipped;
    }
}

typedef struct { char *out; size_t capacity, length; } text;
static void add(text *t,const char *fmt,...) {
    va_list ap;int n;
    if(t->length+1>=t->capacity)return;
    va_start(ap,fmt);n=_vsnprintf_s(t->out+t->length,t->capacity-t->length,_TRUNCATE,fmt,ap);va_end(ap);
    t->length=n<0?t->capacity-1:t->length+(size_t)n;
}
static const char *state_note(wl3_rac_state state) {
    switch(state) {
    case WL3_RAC_DOWNED:return " downed";
    case WL3_RAC_INCAPACITATED:return " incapacitated";
    case WL3_RAC_ALIVE:case WL3_RAC_DEAD:return "";
    }
    return "";
}
static void who(text *t,const wl3_rac_seen *s,const wl3_rac_character *c) {
    add(t,"%s #%u owner=%d",s->name && *s->name?s->name:"?",s->net,c->faction);
}
size_t wl3_rac_line(const wl3_rac_plan *p,const wl3_rac_seen *seen,uint32_t zone_net,wl3_rac_heal_outcome outcome,
                    char *out,size_t capacity) {
    text t={out,capacity,0};size_t i,k;
    if(!out || !capacity)return 0;
    out[0]=0;
    add(&t,"recover_after_combat: fight #%u won: raised [",zone_net);
    for(i=k=0;i<p->count;++i)if(p->action[i]==WL3_RAC_RAISE) {
        add(&t,k++?", ":"");who(&t,&seen[i],&p->who[i]);add(&t,"%s",seen[i].raise_failed?" FAILED":"");
    }
    add(&t,"]; healed and cured [");
    for(i=k=0;i<p->count;++i)if(wl3_rac_in_heal_list(p->action[i])) {
        add(&t,k++?", ":"");who(&t,&seen[i],&p->who[i]);
        add(&t,"%s hp=%d cures=%d",state_note(p->who[i].state),p->who[i].hp,seen[i].cures);
    }
    add(&t,"]; skipped [");
    for(i=k=0;i<p->count;++i)if(!wl3_rac_in_heal_list(p->action[i])) {
        add(&t,k++?", ":"");who(&t,&seen[i],&p->who[i]);add(&t," (%s",wl3_rac_action_label(p->action[i]));
        if(p->action[i]==WL3_RAC_SKIP_UNKNOWN_STATE)add(&t," %d",(int)p->who[i].state);
        add(&t,")");
    }
    add(&t,"]");
    if(p->dropped)add(&t,"; %zu more not looked at",p->dropped);
    add(&t,"; %s",outcome==WL3_RAC_HEAL_STARTED?"heal list started":outcome==WL3_RAC_HEAL_NOT_STARTED?"heal list NOT started":
        "nobody to heal");
    return t.length;
}
