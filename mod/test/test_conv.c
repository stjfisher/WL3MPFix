#include <assert.h>
#include <stdio.h>
#define CONV_LOGIC_EMBED
#define CONV_LEGACY_TEST
#include "../src/features/conv_logic.c"
int main(void) {
    conv_seats a,b;int s,t,wire,req,source,target,kind,value,i;
    assert(conv_index(232)==2 && conv_index(2)==-1 && conv_faction(2)==232);
    for(s=0;s<3;++s)for(t=0;t<3;++t)if(s!=t) {
        wire=conv_request(12345,s,t);assert(conv_unpack_request(wire,&req,&source,&target));
        assert(req==12345 && source==s && target==t);
    }
    assert(!conv_request(0,0,1) && !conv_request(0x1000000,0,1));
    assert(!conv_unpack_request(1,&req,&source,&target));
    for(s=0;s<3;++s)for(i=8;i<=11;++i) {
        assert(conv_pack(i,s,-1,&wire));assert(conv_unpack(wire,&kind,&source,&value));
        assert(kind==i && source==s && value==-1);
        assert(conv_pack(i,s,33554431,&wire));assert(conv_unpack(wire,&kind,&source,&value) && value==33554431);
        assert(conv_pack(i,s,-33554432,&wire));assert(conv_unpack(wire,&kind,&source,&value) && value==-33554432);
    }
    assert(!conv_pack(8,3,0,&wire) && !conv_pack(8,0,33554432,&wire));
    assert(!conv_unpack(0,&kind,&source,&value));
    conv_init(&a,0);conv_init(&b,2);a.members=7;
    assert(conv_count(a.members)==3 && conv_count(b.members)==1);
    assert(conv_next(6,0)==1 && conv_next(6,1)==2 && conv_next(6,2)==1 && conv_next(0,0)==-1);
    assert(!conv_transfer(&a,1,2));assert(conv_transfer(&a,0,2));assert(conv_transfer(&a,2,1));
    assert(a.authority==1 && b.authority==2);a.suggested=6;a.suggestion[1]=3;a.suggestion[2]=5;
    assert(a.suggestion[1]!=a.suggestion[2]);conv_remove(&a,1);assert(a.members==5 && a.authority==2 && a.suggested==4);
    conv_remove(&a,1);assert(conv_count(a.members)==2);conv_remove(&a,2);assert(a.authority==0);
    a.request=22;a.waiting=6;
    assert(!conv_reply(&a,23,1,true));assert(!conv_reply(&a,22,0,true));
    assert(!conv_reply(&a,22,2,true));assert(!conv_reply(&a,22,2,true));
    assert(conv_reply(&a,22,1,false));assert(a.successes==4 && a.replies==6);
    puts("PASS conversation target codec, independent seats, headcount, chosen authority, suggestions and reply quorum");
    /* t28 suggestion avatars: initial and pixels. */
    assert(conv_avatar_initial("Pat Rover",1)=='P' && conv_avatar_initial("xan",2)=='X');
    assert(conv_avatar_initial("Player 3",3)=='3' && conv_avatar_initial("Player 2",2)=='2');
    assert(conv_avatar_initial("Player 12",1)=='P' && conv_avatar_initial("  _9lives",1)=='9');
    assert(conv_avatar_initial("",2)=='2' && conv_avatar_initial(NULL,0)=='?' && conv_avatar_initial("**",3)=='3');
    {
        static unsigned char out[16*16*4],src[32*32*4];const unsigned char ring[4]={200,100,50,255},fill[4]={10,20,30,255};
        int x,y;
        for(i=0;i<32*32;++i){src[i*4]=(unsigned char)(i%32<16?250:5);src[i*4+1]=7;src[i*4+2]=9;src[i*4+3]=255;}
        conv_avatar_render(out,16,NULL,0,0,ring,fill,2);
        /* corners transparent, centre = fill, edge = ring colour, alpha 255 inside */
        assert(out[3]==0 && out[(15*16+15)*4+3]==0);
        assert(out[(8*16+8)*4]==10 && out[(8*16+8)*4+1]==20 && out[(8*16+8)*4+3]==255);
        assert(out[(8*16+0)*4]==200 && out[(8*16+0)*4+1]==100);
        conv_avatar_render(out,16,src,32,32,ring,fill,2);
        /* left half of the source is bright red, right half dark: box filter keeps it */
        assert(out[(8*16+4)*4]==250 && out[(8*16+11)*4]==5 && out[(8*16+4)*4+3]==255);
        assert(out[(8*16+15)*4]==200); /* ring on top of the image */
        for(y=0;y<16;++y)for(x=0;x<16;++x) {float dx=(float)x-7.5f,dy=(float)y-7.5f;if(dx*dx+dy*dy>8.0f*8.0f)assert(out[(y*16+x)*4+3]==0);}
    }
    puts("PASS t28 suggestion avatar initial (name, generic 'Player N' -> N) and disc/ring/box-filter pixels");
    return 0;
}
