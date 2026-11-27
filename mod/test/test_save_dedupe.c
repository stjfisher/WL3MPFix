#define WL3_SAVE_DEDUPE_LOGIC_ONLY
#include "../src/features/save_dedupe.c"
#include <stdio.h>
#include <stdlib.h>
static int errors;
#define CHECK(x) do {if(!(x)){printf("FAIL save_dedupe line %d: %s\n",__LINE__,#x);++errors;}}while(0)
static size_t prefix(const char *s,int type,int perceived) {
    uint16_t text[8192];size_t i,n=strlen(s);
    CHECK(n<8192);if(n>=8192)return 0;
    for(i=0;i<n;++i)text[i]=(unsigned char)s[i];
    return wl3_save_dedupe_prefix(text,n,type,perceived);
}
/* Exact complete session-7 Autosave1 records, ar_m2001_AmbushSite:
 * df6c023f-c9a8-401b-9564-4414dcea3d7e (unlocked) and
 * 6c3e4674-0a37-4c20-a995-54a56efeb34f (disarmed), both depth 16. */
#define SD_H8 "<mod>8</mod><perceived>True</perceived>"
#define SD_H13 "<mod>13</mod><perceived>True</perceived>"
static const char real_unlocked[]=SD_H8 SD_H8 SD_H8 SD_H8 SD_H8 SD_H8 SD_H8 SD_H8
    SD_H8 SD_H8 SD_H8 SD_H8 SD_H8 SD_H8 SD_H8 SD_H8 "<locked>False</locked>";
static const char real_disarmed[]=SD_H13 SD_H13 SD_H13 SD_H13 SD_H13 SD_H13 SD_H13 SD_H13
    SD_H13 SD_H13 SD_H13 SD_H13 SD_H13 SD_H13 SD_H13 SD_H13 "<trapped>False</trapped>";
#undef SD_H8
#undef SD_H13
int main(int argc,char **argv) {
    /* Real session-7 record shapes: locked, disarmed, powered, alarmed, hidden.
     * Complete real records (including depth 14/17) are exercised via --batch. */
    const char *locked="<mod>8</mod><perceived>True</perceived><locked>True</locked>";
    const char *trap="<mod>13</mod><trapped>False</trapped>";
    const char *power="<mod>11</mod><mod>11</mod><powered>True</powered>";
    const char *alarm="<mod>2</mod><perceived>True</perceived><mod>2</mod><perceived>True</perceived><alarmed>False</alarmed>";
    uint16_t bounded[]={'<','m','o','d','>','6','<','/','m','o','d','>'};
    CHECK(prefix(locked,8,1)==39);CHECK(prefix(trap,13,0)==13);
    CHECK(prefix(power,11,0)==26);CHECK(prefix(alarm,2,1)==78);
    CHECK(prefix(real_unlocked,8,1)==624);CHECK(!strcmp(real_unlocked+624,"<locked>False</locked>"));
    CHECK(prefix(real_disarmed,13,1)==640);CHECK(!strcmp(real_disarmed+640,"<trapped>False</trapped>"));
    CHECK(wl3_save_dedupe_prefix(bounded,12,6,0)==12);
    CHECK(wl3_save_dedupe_prefix(bounded,11,6,0)==0);
    CHECK(wl3_save_dedupe_prefix(NULL,12,6,0)==0);
    CHECK(prefix("<mod>6</mod>",6,0)==12);
    CHECK(prefix("<locked>True</locked>",8,1)==0); /* already-normalized tail */
    CHECK(prefix("<mod>8</mod><mod>9</mod><locked>True</locked>",8,0)==0);
    CHECK(prefix("<mod>8</mod><perceived>True</perceived><mod>8</mod><locked>True</locked>",8,1)==0);
    CHECK(prefix("<mod>8</mod><perceived>False</perceived><locked>True</locked>",8,1)==0);
    CHECK(prefix("<mod>8</mod><locked>True</locked><perceived>True</perceived>",8,1)==0);
    CHECK(prefix("<mod>8</mod><locked>Maybe</locked>",8,0)==0);
    CHECK(prefix("<mod>8</mod><locked>True</locked><locked>False</locked>",8,0)==0);
    CHECK(prefix("<mod>8</mod><new>state</new>",8,0)==0);
    CHECK(prefix("<mod>8</mod><locked>True",8,0)==0);
    CHECK(prefix("<mod>0</mod><type>old</type>",0,0)==0);
    CHECK(prefix("<mod>99999999999999999999</mod>",8,0)==0);
    CHECK(prefix("<mod>8</mod>",9,0)==0);CHECK(prefix("<mod>8</mod>",8,1)==0);
    CHECK(prefix(" <mod>8</mod>",8,0)==0);CHECK(prefix("",8,0)==0);
    if(argc==2 && !strcmp(argv[1],"--batch")) {
        char line[8192];
        while(fgets(line,sizeof(line),stdin)) {
            char *s,*next;int type=(int)strtol(line,&next,10),perceived;
            if(*next!='\t')return 2;
            perceived=(int)strtol(next+1,&s,10);if(*s++!='\t')return 2;
            s[strcspn(s,"\r\n")]=0;
            printf("%zu\n",prefix(s,type,perceived));
        }
    } else printf("save_dedupe: %s\n",errors?"FAIL":"PASS");
    return errors?1:0;
}
