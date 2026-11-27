#include "ui_api.h"
#include <string.h>
#include <stdio.h>
#include <math.h>
int wl3_ui_lobby_empty_count(int max_players,int player_count) {
    if((max_players!=2 && max_players!=3) || player_count<1 || player_count>=max_players)return 0;
    return max_players-player_count;
}
int wl3_ui_wait_decode(const unsigned char *wire,size_t len,int *context,unsigned *mask) {
    if(!wire || len!=5 || !context || !mask || wire[0]!='U' || wire[1]!='W' || wire[2]!=1 || wire[3]>=WL3_UI_WAIT_COUNT || (wire[4]&~7u))return 0;
    *context=wire[3];*mask=wire[4];return 1;
}
int wl3_ui_format_waiting(unsigned mask,const char *const names[3],char *out,size_t n) {
    size_t used=0;int i,count=0,k;
    if(!out || !n)return 0;out[0]=0;
    if(!mask || (mask&~7u) || !names)return 0;
    k=_snprintf_s(out,n,_TRUNCATE,"Waiting for ");if(k<0)return 0;used=(size_t)k;
    for(i=0;i<3;i++)if(mask&(1u<<i)) {
        if(!names[i] || !names[i][0]){out[0]=0;return 0;}
        k=_snprintf_s(out+used,n-used,_TRUNCATE,"%s%s",count?", ":"",names[i]);if(k<0){out[0]=0;return 0;}used+=(size_t)k;count++;
    }
    k=_snprintf_s(out+used,n-used,_TRUNCATE,"...");if(k<0){out[0]=0;return 0;}return 1;
}
/* Stable identity ordering; input mask bits are host/A/B. A clone only exists
 * with all three present. Reject NPC factions and out-of-range panel indices. */
int wl3_ui_panel_owner(int local,unsigned present,int index) {
    const int factions[3]={0,1,232};int i,n=0;
    if(present!=7 || index<0 || index>1 || (local!=0 && local!=1 && local!=232))return -1;
    for(i=0;i<3;i++)if(factions[i]!=local){if(n==index)return factions[i];n++;}
    return -1;
}
/* t20 movement-indicator policy (pure; tested by test_ui.c). A colour input carries
 * the vanilla "other player" identity when it is green-dominant (also for HDR
 * emission values); blue destination parts are left alone. */
int wl3_ui_indicator_greenish(const float c[4]) {
    return c && c[1]>=0.2f && c[1]>=1.25f*c[0] && c[1]>=1.25f*c[2];
}
/* player==NULL keeps the asset value (guest A, or vanilla); the asset alpha is
 * always kept.
 * hdr==0 (an LDR tint set through SetColor): the owner's colour scaled so its largest
 *   channel equals the asset's.
 * hdr!=0 (the instanced decal's raw HDR emission vector, tonemapped on screen): give
 *   the owner's hue the vanilla cursor's on-screen vividness. Measured on a guest view
 *   of the remote cursor (run 20261009-195410-689134, mean over the decal outline,
 *   agents/t20-turn-color/evidence/calibration*.json): the vanilla asset raw
 *   (19.58,52.20,0.25) shows (0.691,0.851,0.356) = HSV(79.4, 0.582, 0.851); the tables
 *   below are the single-channel raw->screen sweeps (other channels at 0.25). Target =
 *   HSV(owner hue, 0.582, 0.851), inverted per channel (log-linear between samples).
 *   A plainly scaled HDR colour shows near white (amber: hue 51, saturation 0.34),
 *   which is why the response is inverted. Closed loop on the same view converged to
 *   about (45..52, 13..15, 0.75..0.84) for amber, matching this inversion. */
#define WL3_UI_CAL 11
static const float k_raw[WL3_UI_CAL]={0.25f,0.5f,1.0f,2.0f,4.0f,8.0f,12.0f,16.0f,24.0f,32.0f,52.2f};
static const float k_shown[3][WL3_UI_CAL]={
    {0.296f,0.312f,0.350f,0.422f,0.480f,0.579f,0.609f,0.690f,0.781f,0.812f,0.869f},
    {0.267f,0.293f,0.327f,0.373f,0.454f,0.579f,0.642f,0.688f,0.757f,0.782f,0.861f},
    {0.298f,0.324f,0.374f,0.422f,0.513f,0.615f,0.686f,0.723f,0.790f,0.835f,0.868f}};
static float raw_for_shown(int c,float y) {
    int i;float t;
    if(y<=k_shown[c][0])return k_raw[0];
    for(i=1;i<WL3_UI_CAL;i++)if(y<=k_shown[c][i]){
        t=(y-k_shown[c][i-1])/(k_shown[c][i]-k_shown[c][i-1]);
        return expf(logf(k_raw[i-1])+t*(logf(k_raw[i])-logf(k_raw[i-1])));
    }
    return k_raw[WL3_UI_CAL-1];
}
static void owner_screen_target(const float *c,float out[3]) {
    float mx=c[0],mn=c[0],h=0.0f,d,v=0.851f,s=0.582f,f,p,q,t;int i;
    for(i=1;i<3;i++){if(c[i]>mx)mx=c[i];if(c[i]<mn)mn=c[i];}
    d=mx-mn;
    if(d>0.0f){
        if(mx==c[0])h=(c[1]-c[2])/d;else if(mx==c[1])h=2.0f+(c[2]-c[0])/d;else h=4.0f+(c[0]-c[1])/d;
        if(h<0.0f)h+=6.0f;
    } else s=0.0f;
    i=(int)h;if(i>5)i=5;f=h-(float)i;p=v*(1.0f-s);q=v*(1.0f-s*f);t=v*(1.0f-s*(1.0f-f));
    switch(i){case 0:out[0]=v;out[1]=t;out[2]=p;break;case 1:out[0]=q;out[1]=v;out[2]=p;break;case 2:out[0]=p;out[1]=v;out[2]=t;break;
              case 3:out[0]=p;out[1]=q;out[2]=v;break;case 4:out[0]=t;out[1]=p;out[2]=v;break;default:out[0]=v;out[1]=p;out[2]=q;break;}
}
void wl3_ui_indicator_tint(const float orig[4],const float *player,int hdr,float out[4]) {
    float top,s,target[3];int i;
    for(i=0;i<4;i++)out[i]=orig[i];
    if(!player)return;
    top=player[0]>player[1]?(player[0]>player[2]?player[0]:player[2]):(player[1]>player[2]?player[1]:player[2]);
    if(!(top>0.0f))return;
    s=orig[0]>orig[1]?(orig[0]>orig[2]?orig[0]:orig[2]):(orig[1]>orig[2]?orig[1]:orig[2]);
    if(!hdr){for(i=0;i<3;i++)out[i]=player[i]*s/top;return;}
    owner_screen_target(player,target);
    for(i=0;i<3;i++)out[i]=raw_for_shown(i,target[i])*s/k_raw[WL3_UI_CAL-1];
}
/* Owner of the other player's movement indicator. Only the player whose turn it is
 * can preview a path; the receiver ignores events on its own turn. Prefer the zone
 * of the local selected PC; otherwise exactly one other player's turn among all
 * zones. -1 = unknown (NPC turn / ambiguous): caller keeps the previous owner. */
int wl3_ui_indicator_owner(int local,int selected_zone_faction,const int *zone_factions,int n) {
    int i,found=-1;
    if((selected_zone_faction==0 || selected_zone_faction==1 || selected_zone_faction==232) && selected_zone_faction!=local)return selected_zone_faction;
    for(i=0;zone_factions && i<n;i++){
        int f=zone_factions[i];
        if((f!=0 && f!=1 && f!=232) || f==local)continue;
        if(found>=0 && found!=f)return -1;
        found=f;
    }
    return found;
}
int wl3_ui_panel_accepts(int owner,int character_owner) {
    return (owner==0 || owner==1 || owner==232) && owner==character_owner;
}
int wl3_ui_inventory_encode(int f,const char *uid,char *out,size_t n) {
    int k;if((f!=0 && f!=1 && f!=232) || !uid || !out || !n || strlen(uid)>255)return 0;
    k=_snprintf_s(out,n,_TRUNCATE,"WL3UI1:%d:%s",f,uid);return k>0;
}
int wl3_ui_inventory_decode(const char *wire,const char **uid) {
    if(!wire || !uid)return -1;
    if(!strncmp(wire,"WL3UI1:0:",9)){*uid=wire+9;return strlen(*uid)<=255?0:-1;}
    if(!strncmp(wire,"WL3UI1:1:",9)){*uid=wire+9;return strlen(*uid)<=255?1:-1;}
    if(!strncmp(wire,"WL3UI1:232:",11)){*uid=wire+11;return strlen(*uid)<=255?232:-1;}
    return -1;
}
/* States are Mob.MobState: 0 alive, 1 unconscious, 2 dead, 3 incapacitated. PartyPortraitElement draws a living PC
 * below 1 hp as downed, so a PC revived below 1 hp needs one more refresh once its hp reaches 1. */
wl3_ui_revive_step wl3_ui_revive_refresh(int old_state,int new_state,int hp,int pending) {
    wl3_ui_revive_step out={WL3_UI_REVIVE_NONE,0};
    if(new_state!=0)return out;
    if(old_state==1 || old_state==3)out.refresh=WL3_UI_REVIVE_REVIVED;
    else if(pending && hp>=1)out.refresh=WL3_UI_REVIVE_HP_RESTORED;
    out.wait_for_hp=hp<1 && (out.refresh!=WL3_UI_REVIVE_NONE || pending);
    return out;
}
static int pending_slot(const wl3_ui_revive_pending *t,const void *pc) {
    int i;
    for(i=0;i<WL3_UI_REVIVE_SLOTS;i++)if(t->pc[i]==pc)return i;
    return -1;
}
int wl3_ui_revive_pending_has(const wl3_ui_revive_pending *t,const void *pc,uint64_t now) {
    int i=pc?pending_slot(t,pc):-1;
    return i>=0 && now<t->until[i];
}
int wl3_ui_revive_pending_set(wl3_ui_revive_pending *t,const void *pc,uint64_t now) {
    int i;
    if(!pc)return 0;
    i=pending_slot(t,pc);
    for(int k=0;i<0 && k<WL3_UI_REVIVE_SLOTS;k++)if(!t->pc[k] || now>=t->until[k])i=k;
    if(i<0)return 0;
    t->pc[i]=pc;t->until[i]=now+WL3_UI_REVIVE_WAIT_MS;
    return 1;
}
void wl3_ui_revive_pending_clear(wl3_ui_revive_pending *t,const void *pc) {
    int i=pc?pending_slot(t,pc):-1;
    if(i>=0)t->pc[i]=NULL;
}
