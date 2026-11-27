/* Shared formation extension for authored waypoint lists. Kept pure for tests. */
#ifdef WL3_STAGING_POLICY
#include <math.h>
#include <stdbool.h>
typedef struct {float x,y,z;} stage_vec;
static bool stage_position(stage_vec first,stage_vec last,stage_vec right,int extra,stage_vec *out) {
    float dx=last.x-first.x,dz=last.z-first.z,len=sqrtf(dx*dx+dz*dz);
    if(!out || extra<1 || extra>4 || !isfinite(first.x) || !isfinite(first.y) || !isfinite(first.z) ||
       !isfinite(last.x) || !isfinite(last.y) || !isfinite(last.z))return false;
    if(!isfinite(len) || len<0.75f || len>3.0f) {
        dx=right.x;dz=right.z;len=sqrtf(dx*dx+dz*dz);
        if(!isfinite(len) || len<0.01f){dx=1;dz=0;len=1;}
        dx=dx*1.5f/len;dz=dz*1.5f/len;
    }
    out->x=last.x+dx*(float)extra;out->y=last.y;out->z=last.z+dz*(float)extra;
    return isfinite(out->x) && isfinite(out->z);
}
#else
typedef int script_staging_policy_translation_unit;
#endif
