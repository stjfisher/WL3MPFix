/* Included by the runtime and its offline tests; no managed dependencies. */
#ifdef CONV_LOGIC_EMBED
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <math.h>
enum { CONV_SUGGEST=8, CONV_AUTHORITY=9, CONV_JOIN=10, CONV_LEAVE=11, CONV_RESYNC=12 };
/* t18 resync reasons (packet value): manual key, response-without-move watchdog,
 * and the holder's report of its node in answer to a host query. */
enum { CONV_RESYNC_MANUAL=1, CONV_RESYNC_STUCK=2, CONV_RESYNC_REPORT=3 };
typedef struct {
    unsigned members, waiting, replies, successes;
    int authority, choice, request, suggestion[3];
    unsigned suggested;
} conv_seats;
static int conv_index(int faction) { return faction==0?0:faction==1?1:faction==232?2:-1; }
static int conv_faction(int index) { return index==0?0:index==1?1:index==2?232:-1; }
static unsigned conv_bit(int index) { return index>=0 && index<3 ? 1u<<(unsigned)index : 0; }
static int conv_count(unsigned mask) { return (int)((mask&1)+((mask>>1)&1)+((mask>>2)&1)); }
static int conv_next(unsigned mask,int after) {
    int i; for(i=1;i<=3;++i) { int n=(after+i+3)%3;if(mask&conv_bit(n))return n; } return -1;
}
static void conv_init(conv_seats *s,int initiator) {
    memset(s,0,sizeof(*s));s->members=conv_bit(initiator);s->authority=initiator;s->choice=-1;
}
static bool conv_transfer(conv_seats *s,int source,int target) {
    if(source!=s->authority || target==source || !(s->members&conv_bit(target)))return false;
    s->authority=target;s->choice=-1;return true;
}
static void conv_remove(conv_seats *s,int seat) {
    s->members&=~conv_bit(seat);s->suggested&=~conv_bit(seat);
    if(s->authority==seat)s->authority=conv_next(s->members,seat);
    if(!(s->members&conv_bit(s->choice)))s->choice=-1;
}
/* Request v1: 0x5, source seat (2), target seat (2), original request (24). */
#ifdef CONV_LEGACY_TEST
static int conv_request(int request,int source,int target) {
    if(request<=0 || request>0xffffff || !conv_bit(source) || !conv_bit(target) || source==target)return 0;
    return (int)(0x50000000u|((unsigned)source<<26)|((unsigned)target<<24)|(unsigned)request);
}
static bool conv_unpack_request(int wire,int *request,int *source,int *target) {
    unsigned w=(unsigned)wire;
    if((w>>28)!=5)return false;
    *source=(int)((w>>26)&3);*target=(int)((w>>24)&3);*request=(int)(w&0xffffff);
    return *request!=0 && conv_bit(*source) && conv_bit(*target) && *source!=*target;
}
/* Control/suggestion v1: opcode (4), source seat (2), signed value (26). */
static bool conv_pack(int kind,int source,int value,int *wire) {
    if(kind<8 || kind>11 || !conv_bit(source) || value< -33554432 || value>33554431)return false;
    *wire=(int)(((unsigned)kind<<28)|((unsigned)source<<26)|((unsigned)value&0x3ffffff));return true;
}
static bool conv_unpack(int wire,int *kind,int *source,int *value) {
    unsigned w=(unsigned)wire;*kind=(int)(w>>28);*source=(int)((w>>26)&3);
    *value=(int)(w&0x3ffffff);if(w&0x2000000)*value-=0x4000000;
    return *kind>=8 && *kind<=11 && conv_bit(*source);
}
#endif /* Old codecs exist only to regression-test rejection of legacy carriers. */
/* t28 suggestion avatars (presentation only). conv_avatar_render writes an n*n
 * RGBA32 image, rows bottom-up like a Unity texture: a disc showing the player's
 * Steam avatar (src: sw*sh RGBA32, bottom-up, box-filtered) or, when src is NULL,
 * filled with `fill`, inside a ring of `ring` colour ring_px wide (the player
 * colour). Outside the disc is transparent; the outer edge is anti-aliased. */
static void conv_avatar_render(unsigned char *out,int n,const unsigned char *src,int sw,int sh,
                               const unsigned char ring[4],const unsigned char fill[4],int ring_px) {
    int x,y;float c=(float)(n-1)*0.5f,radius=(float)n*0.5f;
    for(y=0;y<n;++y)for(x=0;x<n;++x) {
        float dx=(float)x-c,dy=(float)y-c,d=sqrtf(dx*dx+dy*dy),a=radius-d;unsigned char px[4],*o=out+((size_t)y*(size_t)n+(size_t)x)*4;
        if(a<=0.0f) {o[0]=o[1]=o[2]=o[3]=0;continue;}
        if(a>1.0f)a=1.0f;
        if(d>radius-(float)ring_px)memcpy(px,ring,4);
        else if(src && sw>0 && sh>0) {
            int x0=x*sw/n,x1=(x+1)*sw/n,y0=y*sh/n,y1=(y+1)*sh/n,i,j;unsigned sum[4]={0,0,0,0},count=0;
            if(x1<=x0)x1=x0+1;if(y1<=y0)y1=y0+1;
            for(j=y0;j<y1 && j<sh;++j)for(i=x0;i<x1 && i<sw;++i) {
                const unsigned char *s=src+((size_t)j*(size_t)sw+(size_t)i)*4;sum[0]+=s[0];sum[1]+=s[1];sum[2]+=s[2];sum[3]+=s[3];++count;
            }
            if(!count)count=1;
            for(i=0;i<3;++i)px[i]=(unsigned char)(sum[i]/count);px[3]=255; /* avatars are opaque */
        } else memcpy(px,fill,4);
        o[0]=px[0];o[1]=px[1];o[2]=px[2];o[3]=(unsigned char)((float)px[3]*a+0.5f);
    }
}
/* The fallback letter: the first letter or digit of the display name, upper
 * case. The game's own fallback name "Player N" (direct connect, GOG, harness)
 * shows N instead: every such guest would otherwise get the same "P". */
static char conv_avatar_initial(const char *name,int number) {
    const char *p;
    if(name && !strncmp(name,"Player ",7) && name[7]>='1' && name[7]<='9' && !name[8])return name[7];
    for(p=name;p && *p;++p) {
        char ch=*p;
        if(ch>='a' && ch<='z')return (char)(ch-'a'+'A');
        if((ch>='A' && ch<='Z') || (ch>='0' && ch<='9'))return ch;
    }
    return number>=1 && number<=9?(char)('0'+number):'?';
}
/* Duplicate/unsolicited replies never advance a request. */
static bool conv_reply(conv_seats *s,int request,int target,bool success) {
    unsigned bit=conv_bit(target);
    if(request!=s->request || !(s->waiting&bit) || (s->replies&bit))return false;
    s->replies|=bit;if(success)s->successes|=bit;
    return s->replies==s->waiting;
}
#else
typedef int conv_logic_embedded_translation_unit;
#endif
