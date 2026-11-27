#include "mod_options_api.h"
#include <limits.h>
#include <string.h>
#include <stdio.h>
/* dump.cs Skill enum, 773621: sparse values, not zero-based UI indices. */
int wl3_mo_skill_id(int id) {
    switch(id) {
    case 10:case 20:case 30:case 40:case 50:case 60:case 70:case 80:case 90:case 100:case 110:case 120:
    case 190:case 200:case 210:case 220:case 230:case 240:case 250:case 260:case 270:case 280:case 290:case 300:
    case 310:case 320:case 330:case 340:case 400:case 410:case 520:case 530:case 550:case 560:case 570:return 1;
    default:return 0;
    }
}
int wl3_mo_grant(int enabled,int count,int earned,int unspent,int spent) {
    return wl3_mo_grant2(enabled,count,earned,0,unspent,spent);
}
/* t59: the floor is 2 * native level/Intelligence budget PLUS the campaign ledger of free (non-level)
 * skill value: book/booth ranks and script/perk skill points received while Lone Wolf was enabled
 * (already doubled at the source when it was active). Without the ledger term a doubled book rank
 * would just lower the next level-up's bonus (orchestrator-D-lonewolf's absorption). */
int wl3_mo_grant2(int enabled,int count,int earned,int extra,int unspent,int spent) {
    int target,total;
    if(!enabled || count<1 || count>3 || earned<0 || earned>10000 || extra<0 || extra>10000 ||
       unspent<0 || spent<0 || unspent>100000 || spent>100000)return 0;
    target=earned*2+extra;total=unspent+spent;
    return total<target?target-total:0;
}
int wl3_mo_book_rank(int base,int requested,int active) {
    int r;
    if(base<0 || base>10 || requested<0)return requested;
    r=requested>10?10:requested;
    if(!active || r<=base)return r;
    r=base+2*(r-base);
    return r>10?10:r;
}
/* FilenameHash is String.GetHashCode of the lowercased file name (ConversationManager.ProcessConversationPath).
 * These are the only conversations that change area behind an all-present conditional; the others gate doors,
 * consoles and NPC lines inside one area (b3001_doortoreagancore gathers the party at its door). */
int wl3_mo_travel_conversation(int file_hash) {
    static const int files[]={
        2044162742, /* a5001_secrethatchtobunker: node 20 "everyone needs to be here" preempts response 10 */
        2127823920, /* a1001_morningstar: nodes 2 and 184 gate responses 179/180 */
        1780504063  /* c2001_liftcomputer: response 11 (travel) versus 12 */
    };
    size_t i;
    for(i=0;i<sizeof(files)/sizeof(files[0]);++i)if(file_hash==files[i])return 1;
    return 0;
}
wl3_mo_travel wl3_mo_conv_travel(int exit_on,int file_hash,int active_combats) {
    if(!exit_on)return WL3_MO_TRAVEL_OFF;
    if(!wl3_mo_travel_conversation(file_hash))return WL3_MO_TRAVEL_NOT_LISTED;
    if(active_combats<0)return WL3_MO_TRAVEL_COMBAT_UNKNOWN;
    return active_combats?WL3_MO_TRAVEL_COMBAT:WL3_MO_TRAVEL_ALLOWED;
}
int wl3_mo_may_respec(int enabled,int sender,int owner,int combat,int pending) {
    return enabled && !combat && !pending && (sender==0 || sender==1 || sender==232) && sender==owner;
}
_Static_assert(WL3_MO_BITS_MASK<=0xFFFFu,"the state bits travel little endian in bytes 3-4 of the 8-byte frame");
int wl3_mo_decode(const unsigned char *p,size_t n,unsigned *bits) {
    unsigned b;
    if(!p || !bits || n!=8 || p[0]!='M' || p[1]!='O' || p[2]!=WL3_MO_VERSION || p[5] || p[6] || p[7])return 0;
    b=p[3]|(unsigned)p[4]<<8;
    if(b&~WL3_MO_BITS_MASK)return 0;
    *bits=b;return 1;
}
void wl3_mo_encode(unsigned char p[8],unsigned bits) {
    bits&=WL3_MO_BITS_MASK;
    p[0]='M';p[1]='O';p[2]=WL3_MO_VERSION;p[3]=(unsigned char)(bits&0xFFu);p[4]=(unsigned char)(bits>>8);p[5]=p[6]=p[7]=0;
}
static const char line_older_menus[]="A player without this mod version keeps the game's own menus and prices; the host's effects still apply.";
/* The owner-approved wording; change none of it without asking. */
static const char line_turns_unavailable[]="Shared player turns: unavailable in this game version.";
static const char line_turns_mixed[]="With a player on an older version of the mod, or without it, everyone plays normal turns.";
static const char line_los_mixed[]="Two-way line of sight: off this session (a player is on another version of the mod).";
typedef enum { LINE_NONE, LINE_HOST_INCAPABLE, LINE_2P_INCAPABLE } line_rule;
typedef struct {
    int provided;
    wl3_mo_row unavailable_row;
    const char *unavailable_line;
    line_rule rule;
    const char *session_line;
} tab_option;
static const tab_option tab[]={
    [WL3_MO_SQUAD]={0,WL3_MO_ROW_OFFERED,NULL,LINE_NONE,NULL},
    [WL3_MO_RESPEC]={0,WL3_MO_ROW_OFFERED,NULL,LINE_HOST_INCAPABLE,line_older_menus},
    [WL3_MO_LONE]={0,WL3_MO_ROW_OFFERED,NULL,LINE_HOST_INCAPABLE,line_older_menus},
    [WL3_MO_PARTY]={0,WL3_MO_ROW_OFFERED,NULL,LINE_HOST_INCAPABLE,line_older_menus},
    [WL3_MO_EXIT]={0,WL3_MO_ROW_OFFERED,NULL,LINE_HOST_INCAPABLE,line_older_menus},
    [WL3_MO_SHARED_TURNS]={1,WL3_MO_ROW_UNAVAILABLE,line_turns_unavailable,LINE_2P_INCAPABLE,line_turns_mixed},
    [WL3_MO_TWO_WAY_LOS]={1,WL3_MO_ROW_NOT_OFFERED,NULL,LINE_2P_INCAPABLE,line_los_mixed}, /* no wording approved for an unavailable row */
    /* no session line: the game's own messages carry it to a guest without the mod; no wording approved for an
     * unavailable row */
    [WL3_MO_RECOVER]={1,WL3_MO_ROW_NOT_OFFERED,NULL,LINE_NONE,NULL},
    [WL3_MO_SHARED_XP]={1,WL3_MO_ROW_NOT_OFFERED,NULL,LINE_HOST_INCAPABLE,line_older_menus} /* no wording approved for an unavailable row */
};
_Static_assert(sizeof(tab)/sizeof(tab[0])==WL3_MO_COUNT,"every option needs its entry in the tab table");
int wl3_mo_needs_provider(int option) {return option>=0 && option<WL3_MO_COUNT && tab[option].provided;}
wl3_mo_row wl3_mo_tab_row(int option,int available) {
    if(option<0 || option>=WL3_MO_COUNT)return WL3_MO_ROW_NOT_OFFERED;
    return !tab[option].provided || available?WL3_MO_ROW_OFFERED:tab[option].unavailable_row;
}
const char *wl3_mo_tab_line(int option,int available,wl3_mo_session s) {
    const tab_option *o;
    if(option<0 || option>=WL3_MO_COUNT)return NULL;
    o=&tab[option];
    if(o->provided && !available)return o->unavailable_line;
    switch(o->rule) {
    case LINE_NONE:return NULL;
    case LINE_HOST_INCAPABLE:return !s.guest && !s.peers_capable?o->session_line:NULL;
    case LINE_2P_INCAPABLE:return s.two_player && !s.peers_capable?o->session_line:NULL;
    }
    return NULL;
}
/* ---- campaign marker ---- */
int wl3_mo_key(int companion_id,const uint16_t *name,int length,char out[WL3_MO_KEY_MAX]) {
    uint64_t h=UINT64_C(14695981039346656037);int i;
    if(!out)return 0;out[0]=0;
    if(companion_id>0) {sprintf_s(out,WL3_MO_KEY_MAX,"c%d",companion_id);return 1;}
    if(!name || length<1 || length>256)return 0;
    for(i=0;i<length;++i) {h^=(uint64_t)(name[i]&0xFF);h*=UINT64_C(1099511628211);h^=(uint64_t)(name[i]>>8);h*=UINT64_C(1099511628211);}
    sprintf_s(out,WL3_MO_KEY_MAX,"n%016llx",(unsigned long long)h);return 1;
}
static int valid_key(const char *k) {
    size_t n=k?strlen(k):0,i;
    if(n<2 || n>=WL3_MO_KEY_MAX || (k[0]!='c' && k[0]!='n'))return 0;
    for(i=1;i<n;++i)if(!((k[i]>='0' && k[i]<='9') || (k[0]=='n' && k[i]>='a' && k[i]<='f')))return 0;
    return 1;
}
int wl3_mo_ledger_get(const wl3_mo_campaign *c,const char *key) {
    int i;if(!c || !key)return 0;
    for(i=0;i<c->count && i<WL3_MO_LEDGER_MAX;++i)if(!strcmp(c->e[i].key,key))return c->e[i].extra;
    return 0;
}
int wl3_mo_ledger_add(wl3_mo_campaign *c,const char *key,int delta) {
    int i,v;
    if(!c || !valid_key(key) || delta<-10000 || delta>10000 || c->count<0 || c->count>WL3_MO_LEDGER_MAX)return 0;
    for(i=0;i<c->count;++i)if(!strcmp(c->e[i].key,key))break;
    if(i==c->count) {
        if(delta<=0)return 1; /* nothing to remove */
        if(c->count==WL3_MO_LEDGER_MAX) {for(i=0;i<c->count && c->e[i].extra;++i);if(i==c->count)return 0;}
        else ++c->count;
        strcpy_s(c->e[i].key,WL3_MO_KEY_MAX,key);c->e[i].extra=0;
    }
    v=c->e[i].extra+delta;c->e[i].extra=v<0?0:v>10000?10000:v;return 1;
}
size_t wl3_mo_campaign_format(const wl3_mo_campaign *c,char *out,size_t cap) {
    size_t n=0;int i,w;
    if(!c || !out || cap<64 || c->lw<WL3_MO_LW_OFF || c->lw>WL3_MO_LW_LOCKED || c->count<0 || c->count>WL3_MO_LEDGER_MAX)return 0;
    w=sprintf_s(out,cap,"<wl3mpOptions>v=1;lw=%d;",c->lw);if(w<0)return 0;n=(size_t)w;
    for(i=0;i<c->count;++i) {
        if(!c->e[i].extra || !valid_key(c->e[i].key))continue;
        w=sprintf_s(out+n,cap-n,"x=%s:%d;",c->e[i].key,c->e[i].extra);if(w<0)return 0;n+=(size_t)w;
    }
    w=sprintf_s(out+n,cap-n,"</wl3mpOptions>");if(w<0)return 0;return n+(size_t)w;
}
static const char open_tag[]="<wl3mpOptions>",close_tag[]="</wl3mpOptions>";
static size_t find16(const uint16_t *t,size_t from,size_t to,const char *needle) {
    size_t n=strlen(needle),i,j;
    if(to<n)return (size_t)-1;
    for(i=from;i+n<=to;++i) {for(j=0;j<n && t[i+j]==(uint16_t)(unsigned char)needle[j];++j);if(j==n)return i;}
    return (size_t)-1;
}
int wl3_mo_campaign_parse(const uint16_t *t,size_t length,size_t window,wl3_mo_campaign *out) {
    size_t from,a,b,i;char body[2048],*p,*ctx=NULL;int version=0,lw=-1;wl3_mo_campaign c;
    if(!out)return 0;memset(out,0,sizeof(*out));
    if(!t || !length)return 0;
    from=length>window?length-window:0;
    a=find16(t,from,length,open_tag);if(a==(size_t)-1)return 0;a+=strlen(open_tag);
    b=find16(t,a,length,close_tag);if(b==(size_t)-1 || b-a>=sizeof(body))return 0;
    for(i=a;i<b;++i){if(t[i]<0x20 || t[i]>0x7E || t[i]=='<' || t[i]=='>')return 0;body[i-a]=(char)t[i];}
    body[b-a]=0;memset(&c,0,sizeof(c));
    for(p=strtok_s(body,";",&ctx);p;p=strtok_s(NULL,";",&ctx)) {
        char key[WL3_MO_KEY_MAX+1],extra;int v=0;
        if(!strncmp(p,"v=",2)){if(sscanf_s(p+2,"%d%c",&version,&extra,1)!=1)return 0;}
        else if(!strncmp(p,"lw=",3)){if(sscanf_s(p+3,"%d%c",&lw,&extra,1)!=1)return 0;}
        else if(!strncmp(p,"x=",2)) {
            char *colon=strchr(p+2,':');size_t k;
            if(!colon || (k=(size_t)(colon-(p+2)))<2 || k>=WL3_MO_KEY_MAX)return 0;
            memcpy(key,p+2,k);key[k]=0;if(sscanf_s(colon+1,"%d%c",&v,&extra,1)!=1 || v<0 || v>10000 || !valid_key(key))return 0;
            if(!wl3_mo_ledger_add(&c,key,v))return 0;
        }
        /* unknown fields are ignored for forward compatibility */
    }
    if(version!=1 || lw<WL3_MO_LW_OFF || lw>WL3_MO_LW_LOCKED)return 0;
    c.lw=lw;*out=c;return 1;
}
