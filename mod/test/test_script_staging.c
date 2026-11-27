#define WL3_STAGING_POLICY
#include "../src/features/script_staging_policy.c"
#include <assert.h>
#include <stdio.h>
int main(void) {
    stage_vec p,a={-48,29.99f,-61.5f},b={-46.5f,29.99f,-61.5f},r={1,0,0};
    assert(stage_position(a,b,r,1,&p));assert(p.x==-45 && p.y==b.y && p.z==b.z);
    assert(stage_position(a,b,r,4,&p));assert(p.x==-40.5f);
    a=b;assert(stage_position(a,b,r,1,&p));assert(p.x==-45);
    a.x=-1000;assert(stage_position(a,b,r,1,&p));assert(p.x==-45); /* distant authored two-shot */
    a=b;r=(stage_vec){0,0,1};assert(stage_position(a,b,r,1,&p));assert(p.z==-60);
    a.x=NAN;assert(!stage_position(a,b,r,1,&p));
    assert(!stage_position(b,b,r,0,&p));assert(!stage_position(b,b,r,5,&p));
    puts("PASS script staging: authored spacing, four extra slots, degenerate/distant anchors, finite and bounded inputs");return 0;
}
