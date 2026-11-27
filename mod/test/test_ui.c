#include "../src/features/ui_api.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static int revive_is(int old_state,int new_state,int hp,int pending,wl3_ui_revive_reason refresh,int wait_for_hp) {
    wl3_ui_revive_step step=wl3_ui_revive_refresh(old_state,new_state,hp,pending);
    return step.refresh==refresh && step.wait_for_hp==wait_for_hp;
}
static void revive_pending_table(void) {
    static char pcs[WL3_UI_REVIVE_SLOTS+1];wl3_ui_revive_pending t;const uint64_t now=1000,wait=WL3_UI_REVIVE_WAIT_MS;int i;
    memset(&t,0,sizeof(t));
    assert(!wl3_ui_revive_pending_has(&t,&pcs[0],now));
    assert(wl3_ui_revive_pending_set(&t,&pcs[0],now) && wl3_ui_revive_pending_has(&t,&pcs[0],now));
    assert(wl3_ui_revive_pending_has(&t,&pcs[0],now+wait-1) && !wl3_ui_revive_pending_has(&t,&pcs[0],now+wait));
    assert(wl3_ui_revive_pending_set(&t,&pcs[0],now+wait-1));
    assert(wl3_ui_revive_pending_has(&t,&pcs[0],now+2*wait-2) && !wl3_ui_revive_pending_has(&t,&pcs[0],now+2*wait-1));
    wl3_ui_revive_pending_clear(&t,&pcs[0]);assert(!wl3_ui_revive_pending_has(&t,&pcs[0],now+wait));
    assert(!wl3_ui_revive_pending_set(&t,NULL,now) && !wl3_ui_revive_pending_has(&t,NULL,now));
    memset(&t,0,sizeof(t));
    for(i=0;i<WL3_UI_REVIVE_SLOTS;i++)assert(wl3_ui_revive_pending_set(&t,&pcs[i],now+(uint64_t)i));
    assert(!wl3_ui_revive_pending_set(&t,&pcs[WL3_UI_REVIVE_SLOTS],now) && !wl3_ui_revive_pending_has(&t,&pcs[WL3_UI_REVIVE_SLOTS],now));
    assert(wl3_ui_revive_pending_set(&t,&pcs[2],now+1) && wl3_ui_revive_pending_has(&t,&pcs[2],now+wait));
    for(i=0;i<WL3_UI_REVIVE_SLOTS;i++)assert(wl3_ui_revive_pending_has(&t,&pcs[i],now+WL3_UI_REVIVE_SLOTS));
    wl3_ui_revive_pending_clear(&t,&pcs[3]);
    assert(wl3_ui_revive_pending_set(&t,&pcs[WL3_UI_REVIVE_SLOTS],now) && !wl3_ui_revive_pending_has(&t,&pcs[3],now));
    assert(!wl3_ui_revive_pending_set(&t,&pcs[3],now+1) && wl3_ui_revive_pending_set(&t,&pcs[3],now+wait));
    assert(!wl3_ui_revive_pending_has(&t,&pcs[0],now+wait) && wl3_ui_revive_pending_has(&t,&pcs[3],now+wait));
    puts("PASS ui revive pending table: a waiting PC expires after the wait unless set again, a full table refuses a new PC until a slot clears or expires");
}
int main(void) {
    const int players[3]={0,1,232};unsigned mask;int l,p,f;
    for(l=0;l<3;l++)for(mask=0;mask<8;mask++) {
        int a=wl3_ui_panel_owner(players[l],mask,0),b=wl3_ui_panel_owner(players[l],mask,1);
        if(mask!=7){assert(a==-1 && b==-1);continue;}
        assert(a!=b && a!=players[l] && b!=players[l]);
        for(p=0;p<3;p++) {
            int visible=wl3_ui_panel_accepts(a,players[p])+wl3_ui_panel_accepts(b,players[p]);
            assert(visible==(p!=l));
        }
        for(f=2;f<232;f++)assert(!wl3_ui_panel_accepts(a,f) && !wl3_ui_panel_accepts(b,f));
    }
    assert(wl3_ui_panel_owner(-1,7,0)==-1);
    assert(wl3_ui_panel_owner(88,7,0)==-1);
    assert(wl3_ui_panel_owner(0,7,2)==-1);
    assert(wl3_ui_panel_owner(0,7,-1)==-1);
    assert(!wl3_ui_panel_accepts(-1,-1));
    for(l=0;l<3;l++) {
        char out[280];const char *uid=NULL;
        assert(wl3_ui_inventory_encode(players[l],"item-guid:1",out,sizeof(out)));
        assert(wl3_ui_inventory_decode(out,&uid)==players[l]);assert(!strcmp(uid,"item-guid:1"));
        assert(!wl3_ui_inventory_encode(players[l],"item",out,3));
    }
    {const char *uid=NULL;char out[280];assert(wl3_ui_inventory_decode("WL3UI1:2:uid",&uid)==-1);assert(wl3_ui_inventory_decode("WL3UI1:232x:uid",&uid)==-1);assert(wl3_ui_inventory_decode("ordinary-uid",&uid)==-1);assert(!wl3_ui_inventory_encode(88,"uid",out,sizeof(out)));}
    puts("PASS ui inventory sender envelope round-trip; malformed/NPC/truncated prefixes rejected");
    puts("PASS ui every local faction sees both distinct remote owners exactly once; NPCs excluded; two-player clone gate");
    {const char *names[]={"Host","Player 2","Player 3"};char out[100];
    assert(wl3_ui_format_waiting(4,names,out,sizeof(out)) && !strcmp(out,"Waiting for Player 3..."));
    assert(wl3_ui_format_waiting(6,names,out,sizeof(out)) && !strcmp(out,"Waiting for Player 2, Player 3..."));
    assert(wl3_ui_format_waiting(1,names,out,sizeof(out)) && !strcmp(out,"Waiting for Host..."));
    assert(!wl3_ui_format_waiting(0,names,out,sizeof(out)));assert(!wl3_ui_format_waiting(8,names,out,sizeof(out)));assert(!wl3_ui_format_waiting(7,names,out,8));}
    puts("PASS ui waiting exact masks, multiple names, empty/invalid/truncated inputs");
    {unsigned decoded_mask,m;int c,decoded;unsigned char wire[6]={'U','W',1,0,0,0};
    for(c=0;c<WL3_UI_WAIT_COUNT;c++)for(m=0;m<8;m++){wire[3]=(unsigned char)c;wire[4]=(unsigned char)m;assert(wl3_ui_wait_decode(wire,5,&decoded,&decoded_mask));assert(decoded==c && decoded_mask==m);}
    assert(!wl3_ui_wait_decode(wire,4,&decoded,&decoded_mask));assert(!wl3_ui_wait_decode(wire,6,&decoded,&decoded_mask));wire[2]=2;assert(!wl3_ui_wait_decode(wire,5,&decoded,&decoded_mask));wire[2]=1;wire[3]=WL3_UI_WAIT_COUNT;assert(!wl3_ui_wait_decode(wire,5,&decoded,&decoded_mask));wire[3]=0;wire[4]=8;assert(!wl3_ui_wait_decode(wire,5,&decoded,&decoded_mask));}
    puts("PASS ui waiting wire schema exhaustive contexts/masks; truncated/extra/version/invalid bits rejected");
    {/* t20: other player's movement indicator. Asset values from the live probe
        testdata/runs/20261009-175008-613329 (CenterDetail _TintColor, decal emission). */
     const float cube[4]={0.5882f,0.9137f,0.0353f,0.6471f},decal[4]={19.5765f,52.2039f,0.251f,0.6588f};
     const float center[4]={0.316f,0.6779f,1.0f,1.0f},valid[4]={0.3758f,0.9889f,1.0f,1.0f},amber[4]={0.90f,0.65f,0.27f,1.0f},host[4]={0.4706f,0.7255f,0.8353f,1.0f},black[4]={0};
     float out[4];int i;
     assert(wl3_ui_indicator_greenish(cube) && wl3_ui_indicator_greenish(decal));
     assert(!wl3_ui_indicator_greenish(center) && !wl3_ui_indicator_greenish(valid) && !wl3_ui_indicator_greenish(amber) && !wl3_ui_indicator_greenish(host) && !wl3_ui_indicator_greenish(black) && !wl3_ui_indicator_greenish(NULL));
     wl3_ui_indicator_tint(cube,NULL,0,out);for(i=0;i<4;i++)assert(out[i]==cube[i]);
     wl3_ui_indicator_tint(decal,NULL,1,out);for(i=0;i<4;i++)assert(out[i]==decal[i]);
     wl3_ui_indicator_tint(cube,amber,0,out);
     assert(out[3]==cube[3] && out[0]>0.913f && out[0]<0.915f && out[1]/out[0]>0.721f && out[1]/out[0]<0.723f && out[2]/out[0]>0.299f && out[2]/out[0]<0.301f);
     {/* Through the measured screen response remotePartyColor stays green (A itself
         always keeps the exact asset bytes). */
      const float green[4]={0.5882f,0.9137f,0.0353f,0.9922f};
      wl3_ui_indicator_tint(decal,green,1,out);
      assert(out[1]>48.5f && out[1]<49.6f && out[0]>14.3f && out[0]<15.3f && out[2]>0.7f && out[2]<0.85f && out[3]==decal[3] && wl3_ui_indicator_greenish(out));}
     wl3_ui_indicator_tint(decal,amber,1,out); /* about (44.73,12.97,0.78): screen target (0.851,0.654,0.356), hue 36 */
     assert(out[3]==decal[3] && out[0]>44.2f && out[0]<45.3f && out[1]>12.6f && out[1]<13.4f && out[2]>0.7f && out[2]<0.85f && !wl3_ui_indicator_greenish(out));
     wl3_ui_indicator_tint(decal,host,1,out); /* about (1.06,17.36,40.57): screen target (0.356,0.702,0.851), hue 198 */
     assert(out[0]>1.0f && out[0]<1.12f && out[1]>16.9f && out[1]<17.8f && out[2]>40.0f && out[2]<41.2f && !wl3_ui_indicator_greenish(out));
     wl3_ui_indicator_tint(cube,black,0,out);for(i=0;i<4;i++)assert(out[i]==cube[i]);
     wl3_ui_indicator_tint(decal,black,1,out);for(i=0;i<4;i++)assert(out[i]==decal[i]);
     puts("PASS ui movement indicator: green asset inputs only, A/vanilla keep asset bytes, LDR hue scaling, HDR screen-calibrated owner colours keep alpha");}
    {const int none[1]={0},one[1]={1},b[1]={232},npc[1]={88},both[2]={1,232},twice[2]={232,232},own[2]={0,232};
     assert(wl3_ui_indicator_owner(0,232,NULL,0)==232 && wl3_ui_indicator_owner(0,1,NULL,0)==1);
     assert(wl3_ui_indicator_owner(1,0,NULL,0)==0 && wl3_ui_indicator_owner(232,0,NULL,0)==0 && wl3_ui_indicator_owner(232,1,NULL,0)==1);
     assert(wl3_ui_indicator_owner(0,0,none,1)==-1 && wl3_ui_indicator_owner(0,88,npc,1)==-1 && wl3_ui_indicator_owner(0,-1,NULL,0)==-1);
     assert(wl3_ui_indicator_owner(0,-1,one,1)==1 && wl3_ui_indicator_owner(0,88,b,1)==232 && wl3_ui_indicator_owner(0,-1,twice,2)==232);
     assert(wl3_ui_indicator_owner(0,-1,both,2)==-1 && wl3_ui_indicator_owner(232,-1,own,2)==0 && wl3_ui_indicator_owner(232,232,b,1)==-1);
     puts("PASS ui movement indicator owner: current non-local player turn, zone scan, NPC/own/ambiguous turns unknown");}
    {int from,to,hp,was;
     /* A doctor raises a bled-out PC at 0 hp; its heal arrives by Pc.Heal_Client or a later state sync. */
     assert(revive_is(3,0,0,0,WL3_UI_REVIVE_REVIVED,1));
     assert(revive_is(0,0,70,1,WL3_UI_REVIVE_HP_RESTORED,0));
     assert(revive_is(0,0,70,0,WL3_UI_REVIVE_NONE,0));
     /* Pc.Heal_Client's own revive sets hp first. */
     assert(revive_is(3,0,40,0,WL3_UI_REVIVE_REVIVED,0));
     assert(revive_is(1,0,40,0,WL3_UI_REVIVE_REVIVED,0));
     assert(revive_is(3,0,40,1,WL3_UI_REVIVE_REVIVED,0));
     /* A heal that leaves hp below 1 keeps waiting; going down again drops the wait. */
     assert(revive_is(1,0,0,0,WL3_UI_REVIVE_REVIVED,1));
     assert(revive_is(0,0,0,1,WL3_UI_REVIVE_NONE,1));
     assert(revive_is(0,0,5,1,WL3_UI_REVIVE_HP_RESTORED,0));
     assert(revive_is(3,0,-3,0,WL3_UI_REVIVE_REVIVED,1));
     assert(revive_is(0,1,-3,1,WL3_UI_REVIVE_NONE,0));
     assert(revive_is(1,1,10,0,WL3_UI_REVIVE_NONE,0));
     /* Nothing else refreshes or waits: transitions ending in 1-3, alive staying alive, dead (2) to alive. */
     for(from=0;from<4;from++)for(to=1;to<4;to++)for(hp=-1;hp<=70;hp+=71)for(was=0;was<2;was++)
         assert(revive_is(from,to,hp,was,WL3_UI_REVIVE_NONE,0));
     for(hp=-1;hp<=70;hp+=71){assert(revive_is(0,0,hp,0,WL3_UI_REVIVE_NONE,0));assert(revive_is(2,0,hp,0,WL3_UI_REVIVE_NONE,0));}
     puts("PASS ui revive refresh: unconscious/incapacitated to alive refreshes as a revive, below 1 hp once more as hp restored, no other transition");}
    revive_pending_table();
    return 0;
}

