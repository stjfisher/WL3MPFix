/* two_way_los: the pure rules, and the real detours (Mob.IsTargetVisible, the turn message, landed attacks, the frame
 * tick) driven against fake game functions. The computed reverse leg is held against model_game_visible, the game's
 * IsTargetVisible as disassembled at 0x180828E60, on the same fakes.
 * Usage: test_two_way_los [GameAssembly.dll]: with the DLL, every hook window must equal the image's bytes. */
#define WL3_LOS_TEST_STUBS
#include "../src/features/two_way_los_logic.c"
#include "../src/features/two_way_los.c"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>

static int errors,checks;
#define CHECK(x) do { ++checks; if(!(x)) {printf("FAIL two_way_los line %d: %s\n",__LINE__,#x); ++errors;} } while(0)

/* ---- framework / mod-options / transport stubs ---------------------------------------------------------------- */
static int active=1,local_test=1,local=232,option=1,option_available=1,peers_capable=1,net_owed,net_ticks,broadcasts;
static wl3_los_net_state net_state=WL3_LOS_NET_READY;
static unsigned char broadcast_payload[16];
static uint32_t sent_zones[32];
static size_t broadcast_len;
static char log_lines[16][512];
static int logs;
static wl3_config config={3,1,1,0};
static uint32_t next_handle=1;
static int handles_live;
int wl3_feature_active(const wl3_feature *f) {(void)f;return active;}
void wl3_log(const char *fmt,...) {va_list a;va_start(a,fmt);vsnprintf(log_lines[logs%16],sizeof(log_lines[0]),fmt,a);va_end(a);++logs;}
int wl3_local_test(void) {return local_test;}
const wl3_config *wl3_settings(void) {return &config;}
int wl3_local_faction(void) {return local;}
bool wl3_is_player_faction(int f) {return f==0 || f==1 || f==232;}
int wl3_mo_value(int o) {return o==WL3_MO_TWO_WAY_LOS && option;}
int wl3_mo_available(int o) {return o==WL3_MO_TWO_WAY_LOS && option_available;}
int wl3_mo_peer_capable(void) {return peers_capable;}
wl3_los_net_state wl3_los_net_status(void) {return net_state;}
int wl3_los_net_owed(void) {return net_owed;}
void wl3_los_net_tick(uint64_t now_ms) {(void)now_ms;++net_ticks;}
void wl3_los_net_broadcast(const unsigned char *p,size_t n) {
    uint32_t id=0;
    if(broadcasts<32 && wl3_los_decode(p,n,&id,NULL))sent_zones[broadcasts]=id;
    ++broadcasts;broadcast_len=n;memcpy(broadcast_payload,p,n<16?n:16);
}
uint32_t wl3_gc_handle(Il2CppObject *o,int pinned) {(void)pinned;if(!o)return 0;++handles_live;return next_handle++;}
void wl3_gc_free(uint32_t h) {if(h)--handles_live;}
void *wl3_ui_call(void *o,const char *name,int argc,void **args) {(void)o;(void)name;(void)argc;(void)args;return NULL;}
void wl3_ui_utf8(void *s,char *out,size_t size) {(void)s;if(size)strcpy_s(out,size,"unit");}
static const char *last_log(void) {return logs?log_lines[(logs-1)%16]:"";}
static int logged_since(int mark,const char *text) {
    int i;
    for(i=mark;i<logs;++i)if(i>=logs-16 && strstr(log_lines[i%16],text))return 1;
    return 0;
}

/* ---- fake game objects --------------------------------------------------------------------------------------- */
typedef struct { uint64_t q[0x600/8]; } object;
static object shooter,target,door,zone_a,zone_b,renderer,attacker_go,astar_obj,fight_zones[WL3_LOS_FIGHTS+1];
static object shooter_eye_tr,target_eye_tr,shooter_tr,target_tr,square_shooter,square_target,square_west;
#define TRANSFORM_POSITION 0x20u
#define TRANSFORM_LOCAL 0x30u
#define NODE_X 0x10u
#define NODE_Z 0x14u
#define NODE_Y 0x18u
static void set_ptr(object *o,unsigned off,void *p) {memcpy((unsigned char *)o+off,&p,sizeof(p));}
static void set_int(object *o,unsigned off,int v) {memcpy((unsigned char *)o+off,&v,sizeof(v));}
static void set_float(object *o,unsigned off,float v) {memcpy((unsigned char *)o+off,&v,sizeof(v));}
static void set_byte(object *o,unsigned off,unsigned char v) {((unsigned char *)o)[off]=v;}
static void make_alive(object *o,int on) {set_ptr(o,OBJECT_NATIVE,on?(void *)o:NULL);}
static wl3_los_v3 v3(float x,float y,float z) {wl3_los_v3 v;v.x=x;v.y=y;v.z=z;return v;}
static void set_v3(object *o,unsigned off,wl3_los_v3 v) {memcpy((unsigned char *)o+off,&v,sizeof(v));}
static wl3_los_v3 get_v3(const void *o,unsigned off) {wl3_los_v3 v;memcpy(&v,(const unsigned char *)o+off,sizeof(v));return v;}
static wl3_los_v3 above(wl3_los_v3 p,float height) {p.y+=height;return p;}

#define FLOOR 27.0f
#define TARGET_EYE_HEIGHT 1.0f
/* Unequal to the target's, so a leg that passes one unit's eye height for the other's fails. */
#define SHOOTER_EYE_HEIGHT 1.25f
static void make_square(object *s,int x,int z) {set_int(s,NODE_X,x);set_int(s,NODE_Z,z);set_float(s,NODE_Y,FLOOR);}
static wl3_los_v3 floor_of(const object *s) {
    int x,z;float y;memcpy(&x,(const unsigned char *)s+NODE_X,4);memcpy(&z,(const unsigned char *)s+NODE_Z,4);memcpy(&y,(const unsigned char *)s+NODE_Y,4);
    return v3((float)x*1.5f,y,(float)z*1.5f);
}

static struct { int ray_hit,square,in_combat_shooter,in_combat_target,astar,npc_attacker,pc_target,pc_shooter; float trim_shooter,trim_target; } world;
static int sight[2][2]; /* [direction: 0 shooter -> target, 1 target -> shooter][corner] */
static int door_sight;
static int host=1,multiplayer=1;
static uint64_t clock_ms=1000;
typedef struct { void *self,*target;wl3_los_v3 at;bool corner;const MethodInfo *method; } visible_call;
static visible_call original_calls[8];
static int original_count;
static struct { wl3_los_v3 origin,direction;float length;int mask,count; } ray;
static struct { void *viewer,*mob,*target_node,*parent;float sight;int count; } square;
static int hit_range_calls,turn_calls,damage_calls,frame_calls;

static uint64_t cost_now,cost_original_ticks;
static bool fake_original(void *self,void *t,wl3_los_v3 at,bool corner,const MethodInfo *m) {
    if(original_count<8){visible_call c={self,t,at,corner,m};original_calls[original_count]=c;}
    ++original_count;cost_now+=cost_original_ticks;
    if(!t)return true;   /* the game's first check: no target, visible */
    if(t==&door)return door_sight!=0;
    /* The game's peek needs the seen unit's Mob.currentSquare (0x180829361), never the viewer's. */
    return sight[self==&target][corner && F(void *,t,MOB_CURRENT_SQUARE)?1:0]!=0;
}
static wl3_los_v3 fake_position(void *t,const MethodInfo *m) {(void)m;return get_v3(t,TRANSFORM_POSITION);}
static wl3_los_v3 fake_local_position(void *t,const MethodInfo *m) {(void)m;return get_v3(t,TRANSFORM_LOCAL);}
/* Unity's getters on a destroyed or NULL object raise (or fault) in the game, so the fakes count such calls. */
static int dead_object_calls,dead_object_calls_total;
static void *fake_transform(void *mob,const MethodInfo *m) {
    (void)m;
    if(!alive(mob)){++dead_object_calls;++dead_object_calls_total;return NULL;}
    return mob==&shooter?(void *)&shooter_tr:mob==&target?(void *)&target_tr:NULL;
}
static bool fake_in_combat(void *mob,const MethodInfo *m) {(void)m;return mob==&shooter?world.in_combat_shooter!=0:mob==&target?world.in_combat_target!=0:false;}
static object *const squares[]={&square_shooter,&square_target,&square_west};
static int grid_walks;
/* As CombatAStar.GetNodeByPosition: the exact square first, the walk over the grid only when there is none. */
static void *fake_node(void *astar,wl3_los_v3 at,bool closest,const MethodInfo *m) {
    int x=(int)floorf(at.x/1.5f+0.5f),z=(int)floorf(at.z/1.5f+0.5f);size_t i,best=0;float d,best_d=1e30f;(void)m;
    if(astar!=&astar_obj)return NULL;
    for(i=0;i<WL3_COUNT(squares);++i)if(F(int,squares[i],NODE_X)==x && F(int,squares[i],NODE_Z)==z)return squares[i];
    if(!closest)return NULL;
    ++grid_walks;
    for(i=0;i<WL3_COUNT(squares);++i) {
        wl3_los_v3 f=floor_of(squares[i]);d=(f.x-at.x)*(f.x-at.x)+(f.z-at.z)*(f.z-at.z);
        if(d<best_d){best_d=d;best=i;}
    }
    return squares[best];
}
static wl3_los_v3 fake_node_position(void *node,const MethodInfo *m) {(void)m;return floor_of(node);}
static bool fake_square(void *viewer,void *mob,void *t,float h,void *parent,const MethodInfo *m) {
    (void)m;square.viewer=viewer;square.mob=mob;square.target_node=t;square.sight=h;square.parent=parent;++square.count;
    return world.square!=0;
}
static bool fake_raycast(wl3_los_v3 o,wl3_los_v3 d,float len,int mask,const MethodInfo *m) {
    (void)m;ray.origin=o;ray.direction=d;ray.length=len;ray.mask=mask;++ray.count;return world.ray_hit!=0;
}
static bool fake_server(const MethodInfo *m) {(void)m;return host!=0;}
static bool fake_multiplayer(const MethodInfo *m) {(void)m;return multiplayer!=0;}
static float fake_hit_range(void *mob) {++hit_range_calls;return mob==&shooter?world.trim_shooter:world.trim_target;}
static void *fake_astar(void) {return world.astar?(void *)&astar_obj:NULL;}
static int fake_is_mob(void *o) {return o==&shooter || o==&target;}
static int fake_is_npc(void *o) {return o==&shooter && world.npc_attacker;}
static int fake_is_pc(void *o) {return (o==&target && world.pc_target) || (o==&shooter && world.pc_shooter);}
static void *fake_mob_of(void *go) {return go==&attacker_go?(void *)&shooter:NULL;}
static uint32_t fake_net_id(void *z) {
    uintptr_t at=(uintptr_t)z,first=(uintptr_t)&fight_zones[0],end=(uintptr_t)&fight_zones[WL3_COUNT(fight_zones)];
    if(!alive(z)){++dead_object_calls;++dead_object_calls_total;return 0;}
    if(at>=first && at<end)return 600u+(uint32_t)((at-first)/sizeof(object));
    return z==&zone_a?501u:z==&zone_b?502u:0u;
}
static void *fake_zone_of(uint32_t id) {return id==501u?(void *)&zone_a:id==502u?(void *)&zone_b:NULL;}
static uint64_t fake_now(void) {return clock_ms;}
static void fake_turn(void *z,int f,bool first,const MethodInfo *m) {(void)z;(void)f;(void)first;(void)m;++turn_calls;}
static void fake_damage(void *t,void *r,void *tr,const MethodInfo *m) {(void)t;(void)r;(void)tr;(void)m;++damage_calls;}
static void fake_frame(void *f,float dt,const MethodInfo *m) {(void)f;(void)dt;(void)m;++frame_calls;}

static wl3_los_v3 shooter_eye(void) {return fake_position(&shooter_eye_tr,NULL);}
static wl3_los_v3 target_eye(void) {return fake_position(&target_eye_tr,NULL);}
static wl3_los_v3 west_floor(void) {return floor_of(&square_west);}
static wl3_los_v3 west_eye(void) {return above(west_floor(),SHOOTER_EYE_HEIGHT);}
static wl3_los_v3 off_grid_eye(void) {return v3(floor_of(&square_west).x-1.5f,FLOOR+SHOOTER_EYE_HEIGHT,floor_of(&square_west).z);}
static void clear_records(void) {grid_walks=0;original_count=0;memset(&ray,0,sizeof(ray));memset(&square,0,sizeof(square));hit_range_calls=0;}
static void reset_fights(void) {
    size_t i;
    for(i=0;i<WL3_LOS_FIGHTS;++i)if(fights.f[i].zone)wl3_gc_free(fights.f[i].root);
    memset(&fights,0,sizeof(fights));memset(&lines,0,sizeof(lines));memset(&square_lines,0,sizeof(square_lines));
    memset(&session,0,sizeof(session));
    session_read=0;next_prune=0;next_resend=0;
}
static void stand(object *mob,object *eye,object *body,object *on,float eye_height) {
    set_v3(body,TRANSFORM_POSITION,floor_of(on));
    set_v3(eye,TRANSFORM_POSITION,above(floor_of(on),eye_height));set_v3(eye,TRANSFORM_LOCAL,v3(0,eye_height,0));
    set_ptr(mob,MOB_CURRENT_SQUARE,on);set_byte(mob,MOB_MOVING,0);
}
static void setup(void) {
    reset_fights();clear_records();
    memset(&world,0,sizeof(world));memset(sight,0,sizeof(sight));
    world.in_combat_shooter=world.in_combat_target=world.astar=1;
    active=1;local_test=1;local=232;option=1;option_available=1;unavailable_reported=0;peers_capable=1;net_state=WL3_LOS_NET_READY;net_owed=0;host=1;multiplayer=1;door_sight=0;test_bypass=0;probing=0;
    configured_rule=WL3_LOS_CONFIGURED_RULE;cost_observer=NULL;
    make_square(&square_shooter,23,12);make_square(&square_target,24,8);make_square(&square_west,22,12);
    stand(&shooter,&shooter_eye_tr,&shooter_tr,&square_shooter,SHOOTER_EYE_HEIGHT);
    stand(&target,&target_eye_tr,&target_tr,&square_target,TARGET_EYE_HEIGHT);
    set_ptr(&shooter,TARGET_CENTER,&shooter_eye_tr);set_ptr(&target,TARGET_CENTER,&target_eye_tr);
    set_ptr(&shooter,MOB_ZONE,&zone_a);set_ptr(&target,MOB_ZONE,&zone_a);
    set_int(&shooter,MOB_SQUARE_SHAPE,0);set_int(&target,MOB_SQUARE_SHAPE,0);
    set_int(&target,MOB_FACTION,232);set_int(&shooter,MOB_FACTION,2);set_byte(&shooter,MOB_STATE,0);set_byte(&target,MOB_STATE,0);
    make_alive(&shooter,1);make_alive(&target,1);make_alive(&door,1);make_alive(&shooter_eye_tr,1);make_alive(&target_eye_tr,1);
    make_alive(&zone_a,1);make_alive(&zone_b,1);
    visible_original=fake_original;turn_original=fake_turn;damage_original=fake_damage;frame_original=fake_frame;
    game.position=fake_position;game.local_position=fake_local_position;game.transform=fake_transform;game.in_combat=fake_in_combat;
    game.node=fake_node;game.node_position=fake_node_position;game.square_visible=fake_square;game.raycast=fake_raycast;
    game.is_server=fake_server;game.multiplayer=fake_multiplayer;game.hit_range=fake_hit_range;game.astar=fake_astar;
    game.is_mob=fake_is_mob;game.is_npc=fake_is_npc;game.is_pc=fake_is_pc;game.mob_of=fake_mob_of;game.net_id=fake_net_id;
    game.zone_of=fake_zone_of;game.now=fake_now;
}
static void set_sight(int forward,int forward_straight,int reverse,int reverse_straight) {
    sight[0][1]=forward;sight[0][0]=forward_straight;sight[1][1]=reverse;sight[1][0]=reverse_straight;
}
static bool call_visible(void *t,wl3_los_v3 at,bool corner) {
    clear_records();return visible_detour(&shooter,t,at,corner,(const MethodInfo *)(uintptr_t)0x77);
}
static wl3_los_fight *fight_a(void) {return wl3_los_fight_find(&fights,&zone_a);}
static void frame(void) {frame_detour(NULL,0.016f,NULL);}
static float distance_between(wl3_los_v3 a,wl3_los_v3 b) {
    float x=a.x-b.x,y=a.y-b.y,z=a.z-b.z;return sqrtf(x*x+y*y+z*z);
}

/* ---- the game's IsTargetVisible for a mob target, from the disassembly at 0x180828E60 ----------------------------
 * Float arithmetic in the game's order: d = targetEye - position (op_Subtraction), |d| = sqrt((y*y + x*x) + z*z) in
 * double (Vector3.Magnitude, 0x1829A50A0), dir = d / |d| (op_Division), |d| -= hit range when the target's squareShape
 * != 0, origin = position - dir * 0.2f, length = |d| + 0.2f. Corner leg (allowCorner and both in combat): targetSquare
 * = target.currentSquare (none: refused), or the node at the target's eye while target.moving; shooter node =
 * GetNodeByPosition(position, false); SquareVisible(shooterNode, this, targetSquare, this.targetCenter.localPosition.y,
 * target.transform). No CombatAStar instance there: the game throws, written -1. */
static wl3_los_ray game_ray(wl3_los_v3 position,wl3_los_v3 eye,float hit_range) {
    wl3_los_ray r;wl3_los_v3 d=v3(eye.x-position.x,eye.y-position.y,eye.z-position.z),step;
    float distance=(float)sqrt((double)(d.y*d.y+d.x*d.x+d.z*d.z));
    memset(&r,0,sizeof(r));
    if(!(distance>0.0f))return r;
    r.direction=v3(d.x/distance,d.y/distance,d.z/distance);
    distance-=hit_range;
    if(!(distance>0.0f))return r;
    step=v3(r.direction.x*0.2f,r.direction.y*0.2f,r.direction.z*0.2f);
    r.origin=v3(position.x-step.x,position.y-step.y,position.z-step.z);
    r.length=distance+0.2f;r.cast=1;
    return r;
}
static void *eye_transform(void *mob) {return F(void *,mob,TARGET_CENTER);}
static int model_game_visible(void *self,void *t,wl3_los_v3 at,int corner) {
    wl3_los_v3 te=fake_position(eye_transform(t),NULL);void *target_square,*self_node;
    wl3_los_ray r=game_ray(at,te,F(int,t,MOB_SQUARE_SHAPE)?fake_hit_range(t):0.0f);
    if(!r.cast || !fake_raycast(r.origin,r.direction,r.length,WL3_LOS_RAY_MASK,NULL))return 1;
    if(!corner || !fake_in_combat(self,NULL) || !fake_in_combat(t,NULL))return 0;
    if(!(target_square=F(void *,t,MOB_CURRENT_SQUARE)))return 0;
    if(!fake_astar())return -1;
    if(F(unsigned char,t,MOB_MOVING))target_square=fake_node(fake_astar(),te,false,NULL);
    self_node=fake_node(fake_astar(),at,false,NULL);
    if(!self_node || !target_square)return 0;
    return fake_square(self_node,self,target_square,fake_local_position(eye_transform(self),NULL).y,fake_transform(t,NULL),NULL);
}
static int ray_bits(const wl3_los_ray *a,const wl3_los_ray *b) {
    return a->cast==b->cast && (!a->cast || (!memcmp(&a->origin,&b->origin,sizeof(a->origin)) &&
        !memcmp(&a->direction,&b->direction,sizeof(a->direction)) && !memcmp(&a->length,&b->length,sizeof(a->length))));
}
static int ray_cast_is(wl3_los_ray want) {
    wl3_los_ray got;memset(&got,0,sizeof(got));got.origin=ray.origin;got.direction=ray.direction;got.length=ray.length;got.cast=1;
    return ray.count==1 && ray.mask==WL3_LOS_RAY_MASK && want.cast && ray_bits(&got,&want);
}

/* ---- pure rules ----------------------------------------------------------------------------------------------- */
static void or_and_and_are_symmetric(void) {
    int a,b;
    for(a=0;a<2;++a)for(b=0;b<2;++b) {
        CHECK(wl3_los_verdict(WL3_LOS_OR,a,b)==wl3_los_verdict(WL3_LOS_OR,b,a) && wl3_los_verdict(WL3_LOS_OR,a,b)==(a || b));
        CHECK(wl3_los_verdict(WL3_LOS_AND,a,b)==wl3_los_verdict(WL3_LOS_AND,b,a) && wl3_los_verdict(WL3_LOS_AND,a,b)==(a && b));
    }
}
static void straight_and_off_keep_the_forward_verdict(void) {
    int a,b;
    for(a=0;a<2;++a)for(b=0;b<2;++b)CHECK(wl3_los_verdict(WL3_LOS_STRAIGHT,a,b)==a && wl3_los_verdict(WL3_LOS_OFF,a,b)==a);
}
static void unknown_reverse_keeps_forward(wl3_los_rule r) {int a;for(a=0;a<2;++a)CHECK(wl3_los_verdict(r,a,-1)==a);}
static void or_only_adds_and_only_removes(wl3_los_rule r) {
    int a,b;
    for(a=0;a<2;++a)for(b=0;b<2;++b)
        if(r==WL3_LOS_OR || r==WL3_LOS_SHADOW)CHECK(!a || wl3_los_verdict(r,a,b));else CHECK(a || !wl3_los_verdict(r,a,b));
}
static void reverse_asked_only_when_it_changes_the_verdict(wl3_los_rule r) {
    int a,applies;
    for(a=0;a<2;++a)for(applies=0;applies<2;++applies)
        CHECK(wl3_los_needs_reverse(r,a,applies)==(applies && wl3_los_verdict(r,a,0)!=wl3_los_verdict(r,a,1)));
}
static void shadow_answers_the_forward_result(void) {
    int a,b;wl3_los_rule r;
    for(r=WL3_LOS_OFF;r<=WL3_LOS_RULE_LAST;r=(wl3_los_rule)(r+1))
        CHECK(wl3_los_counts_attacks(r)==(r!=WL3_LOS_OFF && r!=WL3_LOS_SHADOW));
    for(a=0;a<2;++a)for(b=0;b<2;++b) {
        CHECK(wl3_los_verdict(WL3_LOS_SHADOW,a,b)==wl3_los_verdict(WL3_LOS_OR,a,b) && wl3_los_answer(WL3_LOS_SHADOW,a,b)==a);
        CHECK(wl3_los_needs_reverse(WL3_LOS_SHADOW,a,b)==wl3_los_needs_reverse(WL3_LOS_OR,a,b));
        for(r=WL3_LOS_OFF;r<WL3_LOS_SHADOW;r=(wl3_los_rule)(r+1))CHECK(wl3_los_answer(r,a,b)==b);
    }
}
static void test_rules(void) {
    wl3_los_rule r,back;wl3_los_net_state t;
    or_and_and_are_symmetric();straight_and_off_keep_the_forward_verdict();
    for(r=WL3_LOS_OFF;r<=WL3_LOS_RULE_LAST;r=(wl3_los_rule)(r+1)) {
        unknown_reverse_keeps_forward(r);or_only_adds_and_only_removes(r);reverse_asked_only_when_it_changes_the_verdict(r);
        CHECK(wl3_los_forward_corner(r,0)==0 && wl3_los_forward_corner(r,1)==(r!=WL3_LOS_STRAIGHT));
        CHECK(wl3_los_rule_parse(wl3_los_rule_name(r),&back) && back==r);
    }
    CHECK(!wl3_los_rule_parse("either",&r) && !wl3_los_rule_parse(NULL,&r));
    CHECK(wl3_los_reverse_applies(1,0) && !wl3_los_reverse_applies(0,0) && !wl3_los_reverse_applies(1,1));
    CHECK(!wl3_los_downed(WL3_LOS_ALIVE) && wl3_los_downed(WL3_LOS_UNCONSCIOUS) && !wl3_los_downed(WL3_LOS_DEAD) &&
          wl3_los_downed(WL3_LOS_INCAPACITATED) && !wl3_los_downed(4));
    CHECK(wl3_los_latch(1,1,WL3_LOS_OR)==WL3_LOS_OR && wl3_los_latch(1,1,WL3_LOS_AND)==WL3_LOS_AND);
    CHECK(wl3_los_latch(1,1,WL3_LOS_STRAIGHT)==WL3_LOS_STRAIGHT);
    CHECK(wl3_los_latch(0,1,WL3_LOS_OR)==WL3_LOS_OFF && wl3_los_latch(1,0,WL3_LOS_OR)==WL3_LOS_OFF);
    CHECK(wl3_los_latch(1,1,(wl3_los_rule)(WL3_LOS_RULE_LAST+1))==WL3_LOS_OFF);
    CHECK(wl3_los_effective(WL3_LOS_AND,1)==WL3_LOS_AND && wl3_los_effective(WL3_LOS_AND,0)==WL3_LOS_OFF);
    CHECK(wl3_los_effective((wl3_los_rule)(WL3_LOS_RULE_LAST+1),1)==WL3_LOS_OFF);
    shadow_answers_the_forward_result();
    CHECK(wl3_los_capability_of(1,1,WL3_LOS_NET_READY)==WL3_LOS_CAPABLE && wl3_los_capability_of(1,0,WL3_LOS_NET_UNAVAILABLE)==WL3_LOS_CAPABLE);
    CHECK(wl3_los_capability_of(0,0,WL3_LOS_NET_READY)==WL3_LOS_PEER_WITHOUT_OPTIONS);
    CHECK(wl3_los_capability_of(0,1,WL3_LOS_NET_GUEST_UNPROVEN)==WL3_LOS_PEER_WITHOUT_OPTIONS);
    for(t=WL3_LOS_NET_UNAVAILABLE;t<=WL3_LOS_NET_3P_INACTIVE;t=(wl3_los_net_state)(t+1))
        CHECK(wl3_los_capability_of(1,1,t)==WL3_LOS_TRANSPORT_NOT_READY);
    printf("PASS two_way_los rules: or/and symmetric both ways, or only adds and and only removes shots, straight and off "
           "keep the forward verdict, reverse asked only when it can change the verdict and only for another mob, unknown "
           "reverse keeps forward, shadow computes or's verdict and answers the forward result, latch, session capability and its "
           "cause; downed is unconscious or incapacitated\n");
}
static void test_ray(void) {
    static const float offsets[]={-4.5f,-3.0f,-1.5f,0.0f,1.5f,3.0f,4.5f,6.0f},heights[]={0.0f,TARGET_EYE_HEIGHT,SHOOTER_EYE_HEIGHT};
    const wl3_los_v3 eye=above(floor_of(&square_target),TARGET_EYE_HEIGHT);size_t i,j,k,mismatches=0,cases=0;
    float trims[3];
    make_square(&square_target,24,8);
    for(i=0;i<WL3_COUNT(offsets);++i)for(j=0;j<WL3_COUNT(offsets);++j)for(k=0;k<WL3_COUNT(heights);++k) {
        wl3_los_v3 to=v3(eye.x+offsets[i],FLOOR+heights[k],eye.z+offsets[j]);size_t t;
        trims[0]=0.0f;trims[1]=0.5f;trims[2]=distance_between(eye,to)+1.0f;
        for(t=0;t<WL3_COUNT(trims);++t) {
            wl3_los_ray mine=wl3_los_sight_ray(eye,to,trims[t]),game_s=game_ray(eye,to,trims[t]);
            ++cases;if(!ray_bits(&mine,&game_s))++mismatches;
        }
    }
    CHECK(!mismatches && cases==WL3_COUNT(offsets)*WL3_COUNT(offsets)*WL3_COUNT(heights)*3);
    CHECK(!wl3_los_sight_ray(eye,eye,0).cast);
    CHECK(wl3_los_same_point(eye,eye) && !wl3_los_same_point(eye,above(eye,1.0f)));
    printf("PASS two_way_los sight ray: bit for bit the game's Vector3 arithmetic (subtraction, double-sqrt magnitude, "
           "division, 0.2 m tail, hit-range trim) over %zu points and trims, no cast when nothing is left\n",cases);
}
static void tally_rows(void) {
    static const struct { wl3_los_pair_legs legs; } rows[]={
        {{1,1,1,1}},{{1,0,0,0}},{{0,0,1,1}},{{1,0,1,0}},{{0,0,0,0}},{{1,1,0,0}},{{1,0,1,1}},{{1,0,0,0}}};
    wl3_los_tally t;size_t i;
    memset(&t,0,sizeof(t));
    for(i=0;i<WL3_COUNT(rows);++i)wl3_los_tally_add(&t,rows[i].legs);
    CHECK(t.pairs==8 && t.sight==7 && t.one_way==4 && t.one_way_straight==3);
    CHECK(t.sight_both==3 && t.sight_straight==4 && t.corner_only_directions==5);
    wl3_los_tally_add(NULL,rows[0].legs);
    printf("PASS two_way_los los_matrix tallies over hand-built rows: pairs, sight either way, one-way, straight one-way, "
           "sight both ways, straight sight, directions only the corner peek gives\n");
}
static void handshake_in_time_is_not_reported(wl3_los_session *s,uint64_t t) {
    CHECK(wl3_los_session_step(s,1,t)==WL3_LOS_SESSION_SAME && wl3_los_session_step(s,0,t)==WL3_LOS_SESSION_SAME);
    CHECK(wl3_los_session_step(s,0,t+WL3_LOS_MIXED_REPORT_MS-1)==WL3_LOS_SESSION_SAME);
    CHECK(wl3_los_session_step(s,1,t+WL3_LOS_MIXED_REPORT_MS)==WL3_LOS_SESSION_SAME);
}
static void lasting_incapable_peer_is_reported_once(wl3_los_session *s,uint64_t t) {
    CHECK(wl3_los_session_step(s,0,t)==WL3_LOS_SESSION_SAME);
    CHECK(wl3_los_session_step(s,0,t+WL3_LOS_MIXED_REPORT_MS)==WL3_LOS_SESSION_TURNED_OFF);
    CHECK(wl3_los_session_step(s,0,t+2*WL3_LOS_MIXED_REPORT_MS)==WL3_LOS_SESSION_SAME);
    CHECK(wl3_los_session_step(s,1,t+3*WL3_LOS_MIXED_REPORT_MS)==WL3_LOS_SESSION_TURNED_ON);
    CHECK(wl3_los_session_step(s,1,t+4*WL3_LOS_MIXED_REPORT_MS)==WL3_LOS_SESSION_SAME);
}
static void test_session(void) {
    wl3_los_session s;
    memset(&s,0,sizeof(s));
    handshake_in_time_is_not_reported(&s,5000);
    lasting_incapable_peer_is_reported_once(&s,5000+4*WL3_LOS_MIXED_REPORT_MS);
    printf("PASS two_way_los session line: incapable peers reported once after the handshake time, comeback reported\n");
}
static void test_wire(void) {
    unsigned char p[WL3_LOS_MESSAGE_SIZE],q[WL3_LOS_MESSAGE_SIZE],proof[WL3_LOS_PROOF_SIZE],bad[WL3_LOS_PROOF_SIZE];
    uint32_t id;wl3_los_rule r,got;size_t i;
    for(r=WL3_LOS_OFF;r<=WL3_LOS_RULE_LAST;r=(wl3_los_rule)(r+1)) {
        wl3_los_encode(p,0x89ABCDEFu,r);
        CHECK(wl3_los_decode(p,sizeof(p),&id,&got) && id==0x89ABCDEFu && got==r);
    }
    wl3_los_encode(p,501,WL3_LOS_OR);
    CHECK(!wl3_los_decode(p,sizeof(p)-1,&id,&got) && !wl3_los_decode(NULL,sizeof(p),&id,&got));
    for(i=0;i<3;++i){memcpy(q,p,sizeof(q));q[i]^=0x40;CHECK(!wl3_los_decode(q,sizeof(q),&id,&got));}
    memcpy(q,p,sizeof(q));q[3]=(unsigned char)(WL3_LOS_RULE_LAST+1);CHECK(!wl3_los_decode(q,sizeof(q),&id,&got));
    wl3_los_encode(q,0,WL3_LOS_OR);CHECK(!wl3_los_decode(q,sizeof(q),&id,&got));
    wl3_los_encode_proof(proof);CHECK(wl3_los_decode_proof(proof,sizeof(proof)) && !wl3_los_decode_proof(proof,sizeof(proof)-1));
    for(i=0;i<sizeof(proof);++i){memcpy(bad,proof,sizeof(bad));bad[i]^=0x40;CHECK(!wl3_los_decode_proof(bad,sizeof(bad)));}
    printf("PASS two_way_los fight message 0x7EA7: every rule and a full 32-bit zone round trip; wrong length, magic, "
           "version, rule or zone 0 refused; proof 0x7EA8 round trip, any other byte or length refused\n");
}
static void test_table_and_lines(void) {
    wl3_los_fights t;wl3_los_fight ev,*f;object zones[WL3_LOS_FIGHTS+1];size_t i;wl3_los_lines l;uint64_t now=100;
    memset(&t,0,sizeof(t));
    for(i=0;i<WL3_LOS_FIGHTS;++i)CHECK((f=wl3_los_fight_add(&t,&zones[i],(uint32_t)i+1,(uint32_t)(600+i),WL3_LOS_OR,&ev))!=NULL && !ev.zone);
    CHECK(!wl3_los_fight_add(&t,&zones[2],99,1,WL3_LOS_AND,&ev));
    CHECK(wl3_los_fight_find(&t,&zones[3])->net_id==603);
    f=wl3_los_fight_add(&t,&zones[WL3_LOS_FIGHTS],50,700,WL3_LOS_AND,&ev);
    CHECK(f && ev.zone==&zones[0] && ev.root==1 && !wl3_los_fight_find(&t,&zones[0]) && f->rule==WL3_LOS_AND);
    wl3_los_fight_remove(&t,wl3_los_fight_find(&t,&zones[3]));
    CHECK(!wl3_los_fight_find(&t,&zones[3]) && !wl3_los_fight_find(&t,NULL));
    CHECK(wl3_los_fight_add(&t,&zones[3],9,603,WL3_LOS_OR,&ev) && !ev.zone);
    memset(&l,0,sizeof(l));
    CHECK(wl3_los_line_allowed(&l,now) && !wl3_los_line_allowed(&l,now+WL3_LOS_LINE_GAP_MS-1) && l.dropped==1);
    CHECK(wl3_los_line_allowed(&l,now+WL3_LOS_LINE_GAP_MS));
    for(i=0;i<2*WL3_LOS_LINE_TOTAL;++i){now+=WL3_LOS_LINE_GAP_MS;(void)wl3_los_line_allowed(&l,now+WL3_LOS_LINE_GAP_MS);}
    CHECK(l.written==WL3_LOS_LINE_TOTAL);
    printf("PASS two_way_los fight table (find, a zone once, oldest evicted and handed back, remove, slot reuse) and line limits\n");
}

/* ---- the IsTargetVisible detour: routing ---------------------------------------------------------------------- */
static void test_off_paths(void) {
    struct { const char *what; } cases[]={{"option off"},{"feature inactive"},{"bypass"},{"session incapable"},{"guest, no message"},{"no fight"}};
    size_t k;int a,c,before;
    for(k=0;k<WL3_COUNT(cases);++k)for(a=0;a<2;++a)for(c=0;c<2;++c) {
        bool r;
        setup();set_sight(a,a,!a,!a);
        switch(k) {
        case 0:option=0;break;
        case 1:active=0;break;
        case 2:test_bypass=1;break;
        case 3:peers_capable=0;break;
        case 4:host=0;break;
        default:set_ptr(&shooter,MOB_ZONE,NULL);set_ptr(&target,MOB_ZONE,NULL);break;
        }
        before=errors;r=call_visible(&target,shooter_eye(),c!=0);
        CHECK(r==(sight[0][c]!=0) && original_count==1 && !ray.count && !square.count);
        CHECK(original_calls[0].self==&shooter && original_calls[0].target==&target && original_calls[0].corner==(c!=0));
        CHECK(original_calls[0].method==(const MethodInfo *)(uintptr_t)0x77 && wl3_los_same_point(original_calls[0].at,shooter_eye()));
        if(errors>before)printf("FAIL two_way_los off path: %s (forward %d, corner %d)\n",cases[k].what,a,c);
    }
    printf("PASS two_way_los off paths (option off, inactive, bypass, incapable session, guest without a message, no fight): "
           "the original's own answer with the caller's arguments, nothing else run\n");
}
static void or_at_live_eye_uses_the_reversed_game_call(void) {
    wl3_los_fight *f;bool r;
    setup();set_sight(0,0,1,0);
    r=call_visible(&target,shooter_eye(),true);f=fight_a();
    CHECK(r && f && f->rule==WL3_LOS_OR && original_count==2);
    if(!f)return;
    CHECK(original_calls[1].self==&target && original_calls[1].target==&shooter && original_calls[1].corner);
    CHECK(wl3_los_same_point(original_calls[1].at,target_eye()) && !ray.count && !square.count);
    CHECK(f->c.calls==1 && f->c.forward_failed==1 && f->c.opened==1 && f->c.reverse_game==1 && !f->c.reverse_computed);
}
static void or_skips_the_reverse_when_forward_passes(void) {
    setup();set_sight(1,1,0,0);
    CHECK(call_visible(&target,shooter_eye(),true) && original_count==1);
    set_sight(0,0,0,0);
    CHECK(!call_visible(&target,shooter_eye(),true) && original_count==2 && fight_a()->c.opened==0);
}
static void caller_corner_flag_goes_both_ways(void) {
    setup();set_sight(0,0,1,0);
    CHECK(!call_visible(&target,shooter_eye(),false) && original_count==2 && !original_calls[1].corner);
}
static void reversed_call_without_grid_has_no_peek(void) {
    setup();set_sight(0,0,1,0);world.astar=0;
    (void)call_visible(&target,shooter_eye(),true);
    CHECK(original_count==2 && !original_calls[1].corner);
}
static void test_or_live_eye(void) {
    or_at_live_eye_uses_the_reversed_game_call();or_skips_the_reverse_when_forward_passes();
    caller_corner_flag_goes_both_ways();reversed_call_without_grid_has_no_peek();
    printf("PASS two_way_los or at the shooter's own eye: the reversed game call (target at its eye, caller's corner flag), "
           "only when the forward test refuses; counters\n");
}
static void computed_leg_at_an_eye_level_square(void) {
    wl3_los_fight *f;bool r;
    setup();set_sight(0,0,1,1);world.ray_hit=1;world.square=1;
    r=call_visible(&target,west_eye(),true);f=fight_a();
    CHECK(r && original_count==1 && f);
    if(!f)return;
    CHECK(f->c.reverse_computed==1 && !f->c.reverse_game && f->c.opened==1);
    CHECK(ray_cast_is(game_ray(target_eye(),west_eye(),0.0f)) && square.count==1 && square.viewer==&square_target);
    CHECK(square.mob==&target && square.target_node==&square_west && square.parent==&shooter_tr && square.sight==TARGET_EYE_HEIGHT);
    world.square=0;
    CHECK(!call_visible(&target,west_eye(),true) && square.count==1);
}
static void computed_leg_at_a_floor_point_looks_at_the_eye_there(void) {
    setup();set_sight(0,0,1,1);world.ray_hit=1;world.square=1;
    CHECK(call_visible(&target,west_floor(),true) && original_count==1 && fight_a()->c.reverse_computed==1);
    CHECK(ray_cast_is(game_ray(target_eye(),west_eye(),0.0f)));
    CHECK(square.count==1 && square.target_node==&square_west && square.viewer==&square_target);
    setup();world.ray_hit=1;
    (void)call_visible(&target,above(west_floor(),TARGET_EYE_HEIGHT/2),true);
    CHECK(ray_cast_is(game_ray(target_eye(),above(west_floor(),TARGET_EYE_HEIGHT/2),0.0f)));
}
static void clear_straight_ray_needs_no_peek(void) {
    setup();set_sight(0,0,1,1);world.ray_hit=0;
    CHECK(call_visible(&target,west_eye(),true) && ray.count==1 && !square.count);
}
static void reverse_peek_follows_the_callers_flag_and_combat(void) {
    setup();set_sight(0,0,1,1);world.ray_hit=1;world.square=1;
    CHECK(!call_visible(&target,west_eye(),false) && !square.count);
    world.in_combat_target=0;
    CHECK(!call_visible(&target,west_eye(),true) && !square.count);
}
static void computed_leg_without_grid_is_unknown(void) {
    setup();set_sight(0,0,1,1);world.ray_hit=1;world.astar=0;
    CHECK(!call_visible(&target,west_eye(),true) && fight_a()->c.reverse_unknown==1);
}
static void large_shooter_is_reached_short_of_its_eye(void) {
    setup();set_sight(0,0,1,1);world.ray_hit=1;world.trim_shooter=0.75f;set_int(&shooter,MOB_SQUARE_SHAPE,1);
    (void)call_visible(&target,west_eye(),true);
    CHECK(hit_range_calls==1 && ray_cast_is(game_ray(target_eye(),west_eye(),world.trim_shooter)));
}
static void shooter_within_its_hit_range_is_visible_without_a_ray(void) {
    setup();set_sight(0,0,0,0);world.ray_hit=1;set_int(&shooter,MOB_SQUARE_SHAPE,1);
    world.trim_shooter=distance_between(target_eye(),west_eye())+1.0f;
    CHECK(call_visible(&target,west_eye(),true) && !ray.count && fight_a()->c.reverse_computed==1);
}
static void computed_leg_off_the_grid_takes_the_closest_square(void) {
    setup();set_sight(0,0,1,1);world.ray_hit=1;world.square=1;
    CHECK(call_visible(&target,off_grid_eye(),true) && grid_walks==1 && square.count==1 && square.target_node==&square_west);
    (void)call_visible(&target,west_eye(),true);CHECK(!grid_walks);
}
static void test_or_computed_leg(void) {
    computed_leg_off_the_grid_takes_the_closest_square();
    computed_leg_at_an_eye_level_square();computed_leg_at_a_floor_point_looks_at_the_eye_there();
    clear_straight_ray_needs_no_peek();reverse_peek_follows_the_callers_flag_and_combat();computed_leg_without_grid_is_unknown();
    large_shooter_is_reached_short_of_its_eye();shooter_within_its_hit_range_is_visible_without_a_ray();
    printf("PASS two_way_los or at another point: straight ray from the target's eye to the point (to the eye a unit "
           "there would have at a square's floor point), then SquareVisible from the target's node at its eye height to "
           "the point's node (the closest square when no square is there, searched only then) with the shooter's transform; "
           "corner flag, combat and grid conditions as the game's; trim, and no ray inside the hit range\n");
}

/* ---- the computed leg against the game's reversed call --------------------------------------------------------- */
typedef struct { int verdict,squares;wl3_los_ray ray;void *viewer,*mob,*node,*parent;float sight; } leg;
static leg recorded(int verdict) {
    leg l;memset(&l,0,sizeof(l));
    l.verdict=verdict;l.ray.cast=ray.count;l.ray.origin=ray.origin;l.ray.direction=ray.direction;l.ray.length=ray.length;
    l.squares=square.count;l.viewer=square.viewer;l.mob=square.mob;l.node=square.target_node;l.parent=square.parent;l.sight=square.sight;
    return l;
}
static int same_leg(const leg *a,const leg *b) {
    return a->verdict==b->verdict && ray_bits(&a->ray,&b->ray) && a->squares==b->squares &&
        (!a->squares || (a->viewer==b->viewer && a->mob==b->mob && a->node==b->node && a->parent==b->parent &&
                         !memcmp(&a->sight,&b->sight,sizeof(a->sight))));
}
static leg computed_at(wl3_los_v3 at,int corner) {clear_records();return recorded(wl3_los_reverse_computed(&shooter,&target,at,corner));}
static leg game_call_from_the_target(int corner) {clear_records();return recorded(model_game_visible(&target,&shooter,target_eye(),corner));}
static void set_outcomes(int hit,int sq,int combat,int trim,int grid) {
    world.ray_hit=hit;world.square=sq;world.in_combat_shooter=combat&1;world.in_combat_target=(combat>>1)&1;world.astar=grid;
    set_int(&shooter,MOB_SQUARE_SHAPE,trim!=0);
    world.trim_shooter=trim==0?0.0f:trim==1?0.5f:distance_between(target_eye(),shooter_eye())+distance_between(target_eye(),west_eye());
}
typedef enum { AT_OWN_EYE_STANDING, AT_OWN_EYE_MOVING, AT_OWN_EYE_VIEWER_MOVING, AT_OWN_EYE_OFF_GRID, AT_SQUARE_EYE, AT_SQUARE_FLOOR } where;
static int agrees(where w,int hit,int sq,int combat,int corner,int trim,int grid) {
    leg computed,game_leg;
    setup();set_outcomes(hit,sq,combat,trim,grid);
    if(w==AT_OWN_EYE_MOVING){set_ptr(&shooter,MOB_CURRENT_SQUARE,&square_west);set_byte(&shooter,MOB_MOVING,1);}
    if(w==AT_OWN_EYE_VIEWER_MOVING){set_ptr(&target,MOB_CURRENT_SQUARE,&square_west);set_byte(&target,MOB_MOVING,1);}
    if(w==AT_OWN_EYE_OFF_GRID){set_v3(&shooter_eye_tr,TRANSFORM_POSITION,off_grid_eye());set_ptr(&shooter,MOB_CURRENT_SQUARE,&square_west);}
    if(w<=AT_OWN_EYE_OFF_GRID)computed=computed_at(shooter_eye(),corner);
    else {
        computed=computed_at(w==AT_SQUARE_EYE?west_eye():west_floor(),corner);
        stand(&shooter,&shooter_eye_tr,&shooter_tr,&square_west,SHOOTER_EYE_HEIGHT);
    }
    game_leg=game_call_from_the_target(corner);
    return same_leg(&computed,&game_leg);
}
static size_t disagreements(where w,size_t *cases) {
    int hit,sq,combat,corner,trim,grid;size_t n=0;
    for(hit=0;hit<2;++hit)for(sq=0;sq<2;++sq)for(combat=0;combat<4;++combat)for(corner=0;corner<2;++corner)for(trim=0;trim<3;++trim)
    for(grid=w==AT_SQUARE_FLOOR;grid<2;++grid) {   /* a floor point comes from a grid node, so it has a grid */
        ++*cases;if(!agrees(w,hit,sq,combat,corner,trim,grid))++n;
    }
    return n;
}
static void game_call_reads_current_square_not_the_node_at_the_eye(void) {
    setup();world.ray_hit=1;set_ptr(&shooter,MOB_CURRENT_SQUARE,&square_west);
    (void)game_call_from_the_target(1);
    CHECK(square.count==1 && square.target_node==&square_west);
    (void)computed_at(shooter_eye(),1);
    CHECK(square.count==1 && square.target_node==&square_shooter);
}
static void test_agreement_with_game_call(void) {
    size_t cases=0;
    CHECK(!disagreements(AT_OWN_EYE_STANDING,&cases));
    CHECK(!disagreements(AT_OWN_EYE_MOVING,&cases));
    CHECK(!disagreements(AT_OWN_EYE_VIEWER_MOVING,&cases));
    CHECK(!disagreements(AT_OWN_EYE_OFF_GRID,&cases));
    CHECK(!disagreements(AT_SQUARE_EYE,&cases));
    CHECK(!disagreements(AT_SQUARE_FLOOR,&cases));
    game_call_reads_current_square_not_the_node_at_the_eye();
    printf("PASS two_way_los computed reverse leg = the game's reversed IsTargetVisible (disassembly model, float) with the "
           "shooter standing on the point's square (currentSquare = the node at its eye), moving, or off the grid on the "
           "closest square, and the viewer standing or moving, with and without a combat grid: %zu cases at the shooter's own eye, at another square's eye and at "
           "that square's floor point; same verdict, ray bit for bit, SquareVisible arguments; a shooter whose "
           "currentSquare isn't the node at its eye is where the two part\n",cases);
}

/* ---- and, straight, targets ------------------------------------------------------------------------------------ */
static void and_needs_both_ways(void) {
    wl3_los_fight *f;bool r;
    setup();configured_rule=WL3_LOS_AND;set_sight(1,1,0,0);
    r=call_visible(&target,shooter_eye(),true);f=fight_a();
    CHECK(!r && f && f->rule==WL3_LOS_AND && original_count==2 && f->c.closed==1);
    set_sight(1,1,1,1);CHECK(call_visible(&target,shooter_eye(),true) && original_count==2);
    set_sight(0,0,1,1);CHECK(!call_visible(&target,shooter_eye(),true) && original_count==1);
}
static int same_calls(const visible_call *a,const visible_call *b,int n) {
    int i;
    for(i=0;i<n && i<8;++i)
        if(a[i].self!=b[i].self || a[i].target!=b[i].target || !wl3_los_same_point(a[i].at,b[i].at) || a[i].corner!=b[i].corner ||
           a[i].method!=b[i].method)return 0;
    return 1;
}
static void shadow_runs_or_and_answers_the_forward_result(void) {
    static const int at_west[]={0,1};
    int bits,w,before;
    for(w=0;w<2;++w)for(bits=0;bits<32;++bits) {
        wl3_los_counters or_counts;visible_call or_calls[8];int or_count,or_rays,or_squares;bool or_answer,answer;
        wl3_los_v3 at=at_west[w]?west_eye():shooter_eye();wl3_los_fight *f;
        before=errors;
        setup();set_sight(bits&1,(bits>>1)&1,(bits>>2)&1,(bits>>3)&1);world.ray_hit=1;world.square=(bits>>4)&1;
        or_answer=call_visible(&target,at,true);f=fight_a();
        CHECK(f);
        if(!f)return;
        or_counts=f->c;or_count=original_count;memcpy(or_calls,original_calls,sizeof(or_calls));
        or_rays=ray.count;or_squares=square.count;
        setup();configured_rule=WL3_LOS_SHADOW;set_sight(bits&1,(bits>>1)&1,(bits>>2)&1,(bits>>3)&1);world.ray_hit=1;
        world.square=(bits>>4)&1;
        answer=call_visible(&target,at,true);f=fight_a();
        CHECK(f);
        if(!f)return;
        CHECK(f->rule==WL3_LOS_SHADOW && answer==(sight[0][1]!=0));
        CHECK(!memcmp(&f->c,&or_counts,sizeof(or_counts)) && original_count==or_count && ray.count==or_rays && square.count==or_squares);
        CHECK(same_calls(original_calls,or_calls,or_count));
        if(or_answer!=answer)CHECK(f->c.opened==1);
        if(errors>before)printf("FAIL two_way_los shadow against or: %s, sight bits %d\n",w?"another square":"own eye",bits);
    }
}
static void straight_peeks_neither_way(void) {
    int a,b,c;
    setup();configured_rule=WL3_LOS_STRAIGHT;
    for(a=0;a<2;++a)for(b=0;b<2;++b)for(c=0;c<2;++c) {
        set_sight(a,b,1,1);
        CHECK(call_visible(&target,shooter_eye(),c!=0)==(b!=0) && original_count==1 && !original_calls[0].corner);
    }
}
static void doors_stay_one_way(void) {
    setup();set_sight(0,0,1,1);door_sight=0;set_ptr(&door,TARGET_CENTER,&target_eye_tr);   /* doors have a target centre too */
    CHECK(!call_visible(&door,shooter_eye(),true) && original_count==1);
    configured_rule=WL3_LOS_AND;reset_fights();door_sight=1;
    CHECK(call_visible(&door,shooter_eye(),true) && original_count==1);
}
static void a_unit_and_itself_stay_one_way(void) {
    setup();set_sight(0,0,1,1);
    CHECK(!visible_detour(&shooter,&shooter,shooter_eye(),true,NULL));
}
static void shooter_outside_the_fight_follows_its_targets(void) {
    setup();set_sight(0,0,1,0);set_ptr(&shooter,MOB_ZONE,NULL);
    CHECK(call_visible(&target,shooter_eye(),true) && fight_a());
}
static void destroyed_target_keeps_the_forward_result(void) {
    setup();configured_rule=WL3_LOS_AND;set_sight(1,1,0,0);make_alive(&target,0);
    CHECK(call_visible(&target,shooter_eye(),true) && original_count==1 && !ray.count && !fight_a()->c.reverse_unknown);
}
static void destroyed_target_eye_is_unknown(void) {
    setup();configured_rule=WL3_LOS_AND;set_sight(1,1,0,0);make_alive(&target_eye_tr,0);
    CHECK(call_visible(&target,shooter_eye(),true) && original_count==1 && fight_a()->c.reverse_unknown==1);
}
static void destroyed_shooter_eye_takes_the_computed_leg(void) {
    setup();configured_rule=WL3_LOS_AND;set_sight(1,1,0,0);make_alive(&shooter_eye_tr,0);world.ray_hit=1;
    CHECK(!call_visible(&target,shooter_eye(),true) && original_count==1 && fight_a()->c.reverse_computed==1);
}
static bool call_from_the_target(bool corner) {
    clear_records();return visible_detour(&target,&shooter,target_eye(),corner,(const MethodInfo *)(uintptr_t)0x77);
}
static void square_less_unit_gets_the_same_verdict_in_either_role(void) {
    static const wl3_los_rule rules[]={WL3_LOS_OR,WL3_LOS_AND};
    object *const square_less[]={&target,&shooter};
    size_t k,u;int bits,before;
    for(k=0;k<WL3_COUNT(rules);++k)for(u=0;u<WL3_COUNT(square_less);++u)for(bits=0;bits<16;++bits) {
        bool asked,asking;
        setup();configured_rule=rules[k];set_ptr(square_less[u],MOB_CURRENT_SQUARE,NULL);
        set_sight(bits&1,(bits>>1)&1,(bits>>2)&1,(bits>>3)&1);
        before=errors;asked=call_visible(&target,shooter_eye(),true);asking=call_from_the_target(true);
        CHECK(asked==asking);
        if(errors>before)printf("FAIL two_way_los role swap: rule %s, %s without a square, sight bits %d\n",
            wl3_los_rule_name(rules[k]),u?"shooter":"target",bits);
    }
}
static void square_less_units_are_counted_at_entry(void) {
    static const wl3_los_rule rules[]={WL3_LOS_OFF,WL3_LOS_OR,WL3_LOS_AND,WL3_LOS_STRAIGHT,WL3_LOS_SHADOW};
    wl3_los_fight *f;size_t k;int forward,mark;
    for(k=0;k<WL3_COUNT(rules);++k)for(forward=0;forward<2;++forward) {
        setup();configured_rule=rules[k];set_sight(forward,forward,1,1);set_ptr(&target,MOB_CURRENT_SQUARE,NULL);
        (void)call_visible(&target,shooter_eye(),true);f=fight_a();
        CHECK(f && f->c.square_less_target_calls==1 && !f->c.square_less_shooter_calls);
        CHECK(f && f->c.calls==(rules[k]!=WL3_LOS_OFF));
        if(rules[k]==WL3_LOS_OFF)CHECK(original_count==1 && original_calls[0].corner && !ray.count && !square.count);
    }
    setup();set_ptr(&shooter,MOB_CURRENT_SQUARE,NULL);(void)call_visible(&target,shooter_eye(),true);
    f=fight_a();CHECK(f && f->c.square_less_shooter_calls==1 && !f->c.square_less_target_calls);
    setup();set_ptr(&target,MOB_CURRENT_SQUARE,NULL);world.in_combat_target=0;(void)call_visible(&target,shooter_eye(),true);
    f=fight_a();CHECK(f && !f->c.square_less_target_calls);
    setup();set_ptr(&shooter,MOB_CURRENT_SQUARE,NULL);world.in_combat_shooter=0;(void)call_visible(&target,shooter_eye(),true);
    f=fight_a();CHECK(f && !f->c.square_less_shooter_calls);
    setup();set_ptr(&target,MOB_CURRENT_SQUARE,NULL);(void)call_visible(&target,shooter_eye(),true);
    f=fight_a();
    if(!f)return;
    clock_ms+=WL3_LOS_LINE_GAP_MS;mark=logs;wl3_los_probe(1);(void)call_visible(&target,shooter_eye(),true);wl3_los_probe(0);
    CHECK(f->c.square_less_target_calls==1 && logs==mark);
}
static void square_less_line_names_both_units_and_the_reverse_peek(void) {
    int mark;
    setup();set_sight(0,0,1,0);set_ptr(&target,MOB_CURRENT_SQUARE,NULL);set_byte(&target,MOB_STATE,1);set_int(&target,MOB_FACTION,5);
    world.square=1;
    mark=logs;
    CHECK(call_visible(&target,shooter_eye(),true) && original_count==2 && original_calls[1].corner);
    CHECK(logs==mark+2 && logged_since(mark,"latched") && strstr(last_log(),"null_square"));
    CHECK(strstr(last_log(),"mobState 1, square 0, inCombat 1"));
    CHECK(strstr(last_log(),"rule=or corner=1 forward=0 reverse=1 reverse_peek=1") && square.count==1);
    CHECK(square.viewer==&square_target && square.target_node==&square_shooter);
    mark=logs;(void)call_visible(&target,shooter_eye(),true);
    CHECK(logs==mark && !square.count && fight_a()->c.square_less_target_calls==2);
    clock_ms+=WL3_LOS_LINE_GAP_MS;world.square=0;mark=logs;(void)call_visible(&target,west_eye(),true);
    CHECK(logs==mark+1 && strstr(last_log(),"reverse_peek=0"));
    clock_ms+=WL3_LOS_LINE_GAP_MS;world.in_combat_shooter=0;mark=logs;(void)call_visible(&target,shooter_eye(),true);
    CHECK(logs==mark+1 && strstr(last_log(),"reverse_peek=-1"));
    setup();configured_rule=WL3_LOS_OFF;set_ptr(&target,MOB_CURRENT_SQUARE,NULL);mark=logs;
    (void)call_visible(&target,shooter_eye(),true);
    CHECK(logged_since(mark,"null_square") && strstr(last_log(),"rule=off corner=1 forward=0 reverse=-1 reverse_peek=-1"));
    setup();set_sight(1,1,0,0);set_ptr(&shooter,MOB_CURRENT_SQUARE,NULL);mark=logs;
    (void)call_visible(&target,shooter_eye(),true);
    CHECK(logs==mark+2 && strstr(last_log(),"square 0, inCombat 1) at") && strstr(last_log(),"forward=1 reverse=-1 reverse_peek=-1"));
    make_alive(&zone_a,0);frame();
    CHECK(strstr(last_log(),"zone=501 ended") && strstr(last_log(),"square_less_target_calls=0 square_less_shooter_calls=1"));
}
static void square_less_line_survives_a_destroyed_target(void) {
    static const wl3_los_rule rules[]={WL3_LOS_OFF,WL3_LOS_OR};
    size_t k;int mark;
    for(k=0;k<WL3_COUNT(rules);++k) {
        setup();configured_rule=rules[k];set_sight(0,0,1,1);set_ptr(&shooter,MOB_CURRENT_SQUARE,NULL);make_alive(&target,0);
        dead_object_calls=0;mark=logs;
        (void)call_visible(&target,shooter_eye(),true);
        CHECK(!dead_object_calls && logged_since(mark,"null_square"));
        CHECK(strstr(last_log(),"-> target  (netId -1, mobState -1, square -1, inCombat -1) at (0.00,0.00,0.00)"));
        setup();configured_rule=rules[k];set_ptr(&shooter,MOB_CURRENT_SQUARE,NULL);dead_object_calls=0;
        (void)visible_detour(&shooter,NULL,shooter_eye(),true,NULL);
        CHECK(!dead_object_calls && strstr(last_log(),"-> target  (netId -1"));
    }
}
static void reverse_peek_follows_the_game_at_the_live_eye(void) {
    setup();set_sight(0,0,0,0);set_ptr(&target,MOB_CURRENT_SQUARE,NULL);world.square=1;
    set_ptr(&shooter,MOB_CURRENT_SQUARE,&square_west);
    (void)call_visible(&target,shooter_eye(),true);
    CHECK(strstr(last_log(),"reverse_peek=1") && square.count==1 && square.target_node==&square_west);
    clock_ms+=WL3_LOS_LINE_GAP_MS;set_byte(&shooter,MOB_MOVING,1);
    (void)call_visible(&target,shooter_eye(),true);
    CHECK(strstr(last_log(),"reverse_peek=1") && square.count==1 && square.target_node==&square_shooter);
    clock_ms+=WL3_LOS_LINE_GAP_MS;set_ptr(&shooter,MOB_CURRENT_SQUARE,NULL);
    (void)call_visible(&target,shooter_eye(),true);
    CHECK(strstr(last_log(),"reverse=0 reverse_peek=-1") && !square.count);
    clock_ms+=WL3_LOS_LINE_GAP_MS;set_ptr(&shooter,MOB_CURRENT_SQUARE,&square_shooter);set_byte(&shooter,MOB_MOVING,0);
    set_v3(&target_eye_tr,TRANSFORM_POSITION,off_grid_eye());
    (void)call_visible(&target,shooter_eye(),true);
    CHECK(strstr(last_log(),"reverse_peek=-1") && !square.count);
}
static void computed_leg_peeks_to_a_square_less_target(void) {
    setup();set_sight(0,0,0,0);set_ptr(&target,MOB_CURRENT_SQUARE,NULL);world.ray_hit=1;world.square=1;
    square_lines.written=WL3_LOS_LINE_TOTAL;
    CHECK(call_visible(&target,west_eye(),true) && ray.count==1 && square.count==1 && square.target_node==&square_west);
    CHECK(fight_a() && fight_a()->c.reverse_computed==1 && fight_a()->c.square_less_target_calls==1);
}
static void test_and_straight_and_targets(void) {
    and_needs_both_ways();shadow_runs_or_and_answers_the_forward_result();straight_peeks_neither_way();doors_stay_one_way();a_unit_and_itself_stay_one_way();
    shooter_outside_the_fight_follows_its_targets();destroyed_target_keeps_the_forward_result();
    destroyed_target_eye_is_unknown();destroyed_shooter_eye_takes_the_computed_leg();
    square_less_unit_gets_the_same_verdict_in_either_role();square_less_units_are_counted_at_entry();
    square_less_line_names_both_units_and_the_reverse_peek();square_less_line_survives_a_destroyed_target();
    reverse_peek_follows_the_game_at_the_live_eye();computed_leg_peeks_to_a_square_less_target();
    printf("PASS two_way_los and needs both ways; shadow makes the same calls and counts as or and answers the forward "
           "result; straight peeks neither way and never asks the reverse; doors, objects and "
           "self stay one-way; a destroyed target keeps the forward result, a destroyed target eye is an unknown reverse, a "
           "destroyed shooter eye takes the computed leg; a unit without a square gets the same verdict in either role under or "
           "and and, and is counted at entry under every rule (off included, whatever the forward result), shooter and "
           "target apart, in a fight and not by probes, with a rate-limited line giving the reverse leg's peek on its own (to the shooter's currentSquare at its live eye, as "
           "the game's call peeks; -1 without a node) and touching no destroyed or NULL unit; the computed leg peeks to a "
           "target without a square\n");
}

/* ---- downed party units --------------------------------------------------------------------------------------- */
static void a_downed_party_target_lends_no_sight(void) {
    static const unsigned char downed[]={WL3_LOS_UNCONSCIOUS,WL3_LOS_INCAPACITATED};size_t i;wl3_los_fight *f;
    for(i=0;i<WL3_COUNT(downed);++i) {
        setup();set_sight(0,0,1,1);world.ray_hit=1;world.square=1;set_byte(&target,MOB_STATE,downed[i]);
        CHECK(!call_visible(&target,shooter_eye(),true) && original_count==1 && original_calls[0].self==&shooter);
        f=fight_a();
        if(!f){CHECK(f);return;}
        CHECK(f->c.downed_calls==1 && !f->c.reverse_game && !f->c.reverse_computed && !f->c.opened && f->c.forward_failed==1);
        CHECK(!call_visible(&target,west_eye(),true) && !ray.count && !square.count && f->c.downed_calls==2);
    }
    setup();set_sight(0,0,1,1);
    CHECK(call_visible(&target,shooter_eye(),true) && fight_a()->c.reverse_game==1 && !fight_a()->c.downed_calls);
    setup();set_sight(0,0,1,1);world.pc_target=1;set_int(&target,MOB_FACTION,5);set_byte(&target,MOB_STATE,WL3_LOS_UNCONSCIOUS);
    CHECK(!call_visible(&target,shooter_eye(),true) && fight_a()->c.downed_calls==1);
    setup();set_sight(0,0,1,1);set_int(&target,MOB_FACTION,5);set_byte(&target,MOB_STATE,WL3_LOS_UNCONSCIOUS);
    CHECK(call_visible(&target,shooter_eye(),true) && fight_a()->c.reverse_game==1 && !fight_a()->c.downed_calls);
    setup();set_sight(1,1,1,1);set_byte(&target,MOB_STATE,WL3_LOS_UNCONSCIOUS);
    CHECK(call_visible(&target,shooter_eye(),true) && original_count==1 && !fight_a()->c.downed_calls);
}
static void a_downed_party_shooter_gets_the_one_way_test(void) {
    setup();set_sight(0,0,1,1);set_int(&shooter,MOB_FACTION,232);set_int(&target,MOB_FACTION,2);
    set_byte(&shooter,MOB_STATE,WL3_LOS_INCAPACITATED);
    CHECK(!call_visible(&target,shooter_eye(),true) && original_count==1 && fight_a()->c.downed_calls==1);
    setup();set_sight(0,0,1,1);world.pc_shooter=1;set_int(&target,MOB_FACTION,2);set_byte(&shooter,MOB_STATE,WL3_LOS_UNCONSCIOUS);
    CHECK(!call_visible(&target,shooter_eye(),true) && original_count==1 && fight_a()->c.downed_calls==1);
    setup();set_sight(0,0,1,1);set_int(&target,MOB_FACTION,2);set_byte(&shooter,MOB_STATE,WL3_LOS_UNCONSCIOUS);
    CHECK(call_visible(&target,shooter_eye(),true) && original_count==2 && !fight_a()->c.downed_calls);
}
static void at_a_floor_point_a_downed_pair_is_one_way_too(void) {
    setup();set_sight(0,0,1,1);world.ray_hit=1;world.square=1;
    CHECK(call_visible(&target,west_floor(),true) && fight_a()->c.reverse_computed==1 && !fight_a()->c.downed_calls);
    setup();set_sight(0,0,1,1);world.ray_hit=1;world.square=1;set_byte(&target,MOB_STATE,WL3_LOS_UNCONSCIOUS);
    CHECK(!call_visible(&target,west_floor(),true) && original_count==1 && !ray.count && !square.count);
    CHECK(!fight_a()->c.reverse_computed && fight_a()->c.downed_calls==1);
    setup();set_sight(0,0,1,1);world.ray_hit=1;world.square=1;set_int(&shooter,MOB_FACTION,232);set_int(&target,MOB_FACTION,2);
    set_byte(&shooter,MOB_STATE,WL3_LOS_INCAPACITATED);
    CHECK(!call_visible(&target,west_floor(),true) && !ray.count && !square.count && fight_a()->c.downed_calls==1);
}
static void a_downed_party_unit_is_a_downed_pc_or_player_faction_mob(void) {
    setup();
    CHECK(!wl3_los_downed_party(&target) && !wl3_los_downed_party(NULL));
    set_byte(&target,MOB_STATE,WL3_LOS_UNCONSCIOUS);set_int(&target,MOB_FACTION,232);CHECK(wl3_los_downed_party(&target));
    set_int(&target,MOB_FACTION,5);CHECK(!wl3_los_downed_party(&target));
    world.pc_target=1;CHECK(wl3_los_downed_party(&target));
    set_byte(&target,MOB_STATE,WL3_LOS_DEAD);CHECK(!wl3_los_downed_party(&target));
    set_byte(&target,MOB_STATE,WL3_LOS_INCAPACITATED);CHECK(wl3_los_downed_party(&target));
}
static void the_fight_line_counts_the_downed_calls(void) {
    setup();set_sight(0,0,1,1);set_byte(&target,MOB_STATE,WL3_LOS_INCAPACITATED);
    (void)call_visible(&target,shooter_eye(),true);(void)call_visible(&target,west_eye(),true);
    make_alive(&zone_a,0);frame();
    CHECK(strstr(last_log(),"zone=501 ended") && strstr(last_log(),"square_less_shooter_calls=0 downed_calls=2"));
}
static void test_downed(void) {
    a_downed_party_target_lends_no_sight();a_downed_party_shooter_gets_the_one_way_test();
    at_a_floor_point_a_downed_pair_is_one_way_too();a_downed_party_unit_is_a_downed_pc_or_player_faction_mob();
    the_fight_line_counts_the_downed_calls();
    printf("PASS two_way_los downed party units: a pair with an unconscious or incapacitated party unit (a Pc or a unit of "
           "a player faction) on either side makes no reverse leg, so the shooter's one-way test decides, and is counted "
           "(downed_calls, in the fight's line), at an eye-level point and at a square's floor point (the hit chance's "
           "step-out and the cover lean) alike, where a standing pair gets its computed leg; a downed unit of another "
           "faction keeps the rule, and so does a pair whose forward test passes; wl3_los_downed_party takes a downed Pc "
           "or player-faction mob, not a dead, standing or other-faction one\n");
}

/* ---- latch, fight messages, guests ---------------------------------------------------------------------------- */
static void option_is_read_once_per_fight(void) {
    setup();set_sight(0,0,1,0);
    CHECK(call_visible(&target,shooter_eye(),true));
    option=0;CHECK(call_visible(&target,shooter_eye(),true));
    set_ptr(&shooter,MOB_ZONE,&zone_b);set_ptr(&target,MOB_ZONE,&zone_b);
    CHECK(!call_visible(&target,shooter_eye(),true) && wl3_los_fight_find(&fights,&zone_b)->rule==WL3_LOS_OFF);
    option=1;CHECK(!call_visible(&target,shooter_eye(),true));
}
static int sent(uint32_t *id,wl3_los_rule *r) {return wl3_los_decode(broadcast_payload,broadcast_len,id,r);}
static void turn_change_sends_the_latched_rule(void) {
    uint32_t id;wl3_los_rule r;
    setup();configured_rule=WL3_LOS_AND;broadcasts=0;turn_calls=0;
    turn_detour(&zone_a,232,true,NULL);
    CHECK(turn_calls==1 && broadcasts==1 && sent(&id,&r) && id==501 && r==WL3_LOS_AND);
    configured_rule=WL3_LOS_OR;turn_detour(&zone_a,0,false,NULL);
    CHECK(broadcasts==2 && sent(&id,&r) && r==WL3_LOS_AND);
    peers_capable=0;turn_detour(&zone_a,1,false,NULL);CHECK(turn_calls==3 && broadcasts==2);
    host=0;peers_capable=1;turn_detour(&zone_b,1,false,NULL);CHECK(broadcasts==2 && !wl3_los_fight_find(&fights,&zone_b));
}
static int sent_both_zones(int first) {
    return broadcasts==first+2 && ((sent_zones[first]==501 && sent_zones[first+1]==502) || (sent_zones[first]==502 && sent_zones[first+1]==501));
}
static void host_resends_every_live_fight(void) {
    uint32_t id;wl3_los_rule r;
    setup();configured_rule=WL3_LOS_AND;turn_detour(&zone_a,0,true,NULL);turn_detour(&zone_b,0,true,NULL);broadcasts=0;
    frame();CHECK(sent_both_zones(0) && sent(&id,&r) && r==WL3_LOS_AND);
    frame();clock_ms+=WL3_LOS_RESEND_MS-1;frame();CHECK(broadcasts==2);
    clock_ms+=1;frame();CHECK(sent_both_zones(2));
    peers_capable=0;clock_ms+=WL3_LOS_RESEND_MS;frame();CHECK(broadcasts==4);
    peers_capable=1;make_alive(&zone_b,0);broadcasts=0;resend_fights();CHECK(broadcasts==1 && sent_zones[0]==501);
    make_alive(&zone_a,0);broadcasts=0;resend_fights();CHECK(!broadcasts);
    setup();host=0;turn_detour(&zone_a,0,true,NULL);broadcasts=0;
    {unsigned char p[WL3_LOS_MESSAGE_SIZE];wl3_los_encode(p,501,WL3_LOS_OR);receive_fight(p,sizeof(p));}
    frame();clock_ms+=WL3_LOS_RESEND_MS;frame();CHECK(!broadcasts && fight_a());
}
static void guest_follows_only_the_host(void) {
    unsigned char p[WL3_LOS_MESSAGE_SIZE];
    setup();host=0;set_sight(0,0,1,0);
    CHECK(!call_visible(&target,shooter_eye(),true) && !fight_a());
    wl3_los_encode(p,501,WL3_LOS_OR);p[2]=2;receive_fight(p,sizeof(p));CHECK(!fight_a());
    wl3_los_encode(p,999,WL3_LOS_OR);receive_fight(p,sizeof(p));CHECK(!fight_a());
    wl3_los_encode(p,501,WL3_LOS_OR);receive_fight(p,sizeof(p));
    CHECK(fight_a() && fight_a()->rule==WL3_LOS_OR && call_visible(&target,shooter_eye(),true));
    option=0;CHECK(call_visible(&target,shooter_eye(),true));
    wl3_los_encode(p,501,WL3_LOS_AND);receive_fight(p,sizeof(p));
    CHECK(fight_a()->rule==WL3_LOS_AND && !call_visible(&target,shooter_eye(),true));
    setup();wl3_los_encode(p,501,WL3_LOS_AND);receive_fight(p,sizeof(p));
    CHECK(!fight_a());
}
static void mixed_session_turns_the_rule_off_within_the_reread(void) {
    setup();set_sight(0,0,1,0);
    CHECK(call_visible(&target,shooter_eye(),true));
    peers_capable=0;clock_ms+=WL3_LOS_SESSION_REREAD_MS-1;
    CHECK(call_visible(&target,shooter_eye(),true));
    clock_ms+=1;
    CHECK(!call_visible(&target,shooter_eye(),true) && original_count==1);
    peers_capable=1;net_state=WL3_LOS_NET_GUEST_UNPROVEN;clock_ms+=WL3_LOS_SESSION_REREAD_MS;
    CHECK(!call_visible(&target,shooter_eye(),true) && original_count==1);
    net_state=WL3_LOS_NET_READY;clock_ms+=WL3_LOS_SESSION_REREAD_MS;
    CHECK(call_visible(&target,shooter_eye(),true) && original_count==2);
}
static void owed_guests_get_the_rules_at_the_next_housekeeping_tick(void) {
    setup();turn_detour(&zone_a,0,true,NULL);frame();broadcasts=0;
    clock_ms+=WL3_LOS_HOUSEKEEPING_MS;frame();CHECK(!broadcasts);
    net_owed=1;clock_ms+=WL3_LOS_HOUSEKEEPING_MS;frame();CHECK(broadcasts==1 && sent_zones[0]==501);
    frame();CHECK(broadcasts==1);
    setup();host=0;net_owed=1;
    {unsigned char p[WL3_LOS_MESSAGE_SIZE];wl3_los_encode(p,501,WL3_LOS_OR);receive_fight(p,sizeof(p));}
    broadcasts=0;frame();clock_ms+=WL3_LOS_HOUSEKEEPING_MS;frame();CHECK(fight_a() && !broadcasts);
}
static void test_latch_and_guest(void) {
    option_is_read_once_per_fight();turn_change_sends_the_latched_rule();host_resends_every_live_fight();
    guest_follows_only_the_host();mixed_session_turns_the_rule_off_within_the_reread();
    owed_guests_get_the_rules_at_the_next_housekeeping_tick();
    printf("PASS two_way_los per-fight latch (option read once per fight), turn messages and periodic re-sends of every live "
           "fight's latched rule only to capable peers and only from the host (two fights: both each period), a guest owed a "
           "send gets it at the next housekeeping tick, guests follow only the host's message and never their own option, "
           "mixed session or unready transport off within the re-read period and back on after it\n");
}
static void probes_count_nothing_and_latch_nothing(void) {
    wl3_los_fight *f;wl3_los_counters before;int mark;
    setup();set_sight(0,0,1,0);mark=logs;wl3_los_probe(1);
    CHECK(call_visible(&target,shooter_eye(),true) && original_count==2 && !fight_a() && !handles_live && !logged_since(mark,"latched"));
    CHECK(wl3_los_rule_for(&shooter,&target)==WL3_LOS_OR && !fight_a());
    option=0;CHECK(wl3_los_rule_for(&shooter,&target)==WL3_LOS_OFF && !call_visible(&target,shooter_eye(),true));option=1;
    wl3_los_probe(0);(void)call_visible(&target,shooter_eye(),true);
    f=fight_a();CHECK(f);
    if(!f)return;
    before=f->c;
    wl3_los_probe(1);(void)call_visible(&target,shooter_eye(),true);(void)call_visible(&target,west_eye(),true);
    CHECK(!memcmp(&f->c,&before,sizeof(before)));
    wl3_los_probe(0);(void)call_visible(&target,shooter_eye(),true);
    CHECK(f->c.calls==before.calls+1);
    setup();host=0;wl3_los_probe(1);
    CHECK(!call_visible(&target,shooter_eye(),true) && original_count==1 && wl3_los_rule_for(&shooter,&target)==WL3_LOS_OFF);
    wl3_los_probe(0);
    printf("PASS two_way_los probe calls (los_matrix): the verdict of the latched rule, or of the rule a host's latch would "
           "give, with no counter moved and no fight latched; a guest without the host's message stays one-way\n");
}

/* ---- landed attacks ----------------------------------------------------------------------------------------------- */
static object result,target_result;
static void attack_setup(void) {
    setup();world.npc_attacker=1;world.pc_target=1;set_sight(0,0,1,0);
    memset(&result,0,sizeof(result));memset(&target_result,0,sizeof(target_result));
    set_ptr(&result,RESULT_ATTACKER,&attacker_go);make_alive(&attacker_go,1);set_byte(&target_result,TARGET_RESULT_HIT,1);
    set_ptr(&shooter,NPC_RENDERER,&renderer);make_alive(&renderer,1);set_byte(&renderer,RENDERER_VISIBLE,0);
    damage_calls=0;
}
static void land(void) {damage_detour(&target,&result,&target_result,NULL);}
static void host_counts_npc_attacks_by_line(void) {
    wl3_los_fight *f;int mark;
    attack_setup();(void)call_visible(&target,shooter_eye(),true);f=fight_a();mark=logs;
    land();
    CHECK(damage_calls==1 && f->c.ai_attacks==1 && f->c.ai_attacks_reverse_only==1 && !f->c.ai_attacks_no_line && f->c.undrawn_attacks==1);
    CHECK(logs==mark+1 && strstr(last_log(),"undrawn enemy") && strstr(last_log(),"forward=0") && strstr(last_log(),"reverse=1") &&
          strstr(last_log(),"hit=1"));
    land();
    CHECK(f->c.undrawn_attacks==2 && logs==mark+1);
    clock_ms+=WL3_LOS_LINE_GAP_MS;set_sight(0,0,0,0);land();
    CHECK(logs==mark+2 && f->c.ai_attacks_no_line==1 && f->c.ai_attacks_reverse_only==2 && strstr(last_log(),"dropped=1"));
}
static void drawn_attacker_is_counted_without_a_line(void) {
    wl3_los_fight *f;int mark;
    attack_setup();(void)call_visible(&target,shooter_eye(),true);f=fight_a();set_byte(&renderer,RENDERER_VISIBLE,1);mark=logs;
    land();
    CHECK(logs==mark && f->c.ai_attacks==1 && !f->c.undrawn_attacks);
}
static void status_damage_is_not_an_attack(void) {
    wl3_los_fight *f;
    attack_setup();(void)call_visible(&target,shooter_eye(),true);f=fight_a();set_byte(&result,RESULT_FROM_STATUS,1);
    land();
    CHECK(!f->c.ai_attacks && !f->c.undrawn_attacks && damage_calls==1);
}
static void another_players_character_gets_no_line_here(void) {
    wl3_los_fight *f;int mark;
    attack_setup();(void)call_visible(&target,shooter_eye(),true);f=fight_a();local=1;mark=logs;clock_ms+=WL3_LOS_LINE_GAP_MS;
    land();
    CHECK(logs==mark && !f->c.undrawn_attacks && f->c.ai_attacks==1);
}
static void guests_count_no_ai_attacks(void) {
    unsigned char p[WL3_LOS_MESSAGE_SIZE];wl3_los_fight *f;int mark;
    attack_setup();host=0;wl3_los_encode(p,501,WL3_LOS_OR);receive_fight(p,sizeof(p));f=fight_a();mark=logs;clock_ms+=WL3_LOS_LINE_GAP_MS;
    land();
    CHECK(logs==mark+1 && !f->c.ai_attacks && f->c.undrawn_attacks==1);
}
static void player_attacks_are_not_counted(void) {
    wl3_los_fight *f;int mark;
    attack_setup();(void)call_visible(&target,shooter_eye(),true);f=fight_a();world.npc_attacker=0;mark=logs;clock_ms+=WL3_LOS_LINE_GAP_MS;
    land();
    CHECK(logs==mark && !f->c.ai_attacks && !f->c.undrawn_attacks);
}
static void rule_off_counts_no_ai_attacks_but_keeps_the_line(void) {
    wl3_los_fight *f;int mark;
    attack_setup();option=0;(void)call_visible(&target,shooter_eye(),true);f=fight_a();mark=logs;clock_ms+=WL3_LOS_LINE_GAP_MS;
    land();
    CHECK(f && f->rule==WL3_LOS_OFF && !f->c.ai_attacks && !f->c.ai_attacks_reverse_only && f->c.undrawn_attacks==1);
    CHECK(logs==mark+1 && strstr(last_log(),"rule=off"));
}
static void shadow_counts_no_ai_attacks(void) {
    wl3_los_fight *f;
    attack_setup();configured_rule=WL3_LOS_SHADOW;world.pc_target=0;(void)call_visible(&target,shooter_eye(),true);f=fight_a();
    clear_records();land();
    CHECK(f && f->rule==WL3_LOS_SHADOW && !f->c.ai_attacks && !original_count);
}
static void test_attacks(void) {
    host_counts_npc_attacks_by_line();drawn_attacker_is_counted_without_a_line();status_damage_is_not_an_attack();
    another_players_character_gets_no_line_here();guests_count_no_ai_attacks();player_attacks_are_not_counted();
    rule_off_counts_no_ai_attacks_but_keeps_the_line();shadow_counts_no_ai_attacks();
    printf("PASS two_way_los landed attacks: host counts NPC attacks by line (reverse only, none) under a rule, never under "
           "off or for a player's attack; every peer logs a rate-limited line for an undrawn attacker of a local character, "
           "off included; status damage and other players' characters skipped\n");
}

/* ---- drawn units: share-sight through the hook, the rule they follow, the attack observer ----------------------- */
static int expected_share(wl3_los_rule rule,int f,int fs,int r,int rs) {
    switch(rule) {
    case WL3_LOS_OR:return f || r;
    case WL3_LOS_AND:return f && r;
    case WL3_LOS_STRAIGHT:return fs || rs;
    case WL3_LOS_OFF:
    default:return 0;
    }
}
static int shares_now(void) {return wl3_los_shares_sight(&target,&shooter,target_eye(),shooter_eye(),wl3_los_sight_rule(&shooter));}
static void shares_sight_follows_the_rule_for_every_leg(wl3_los_rule rule) {
    int legs,before=errors;
    for(legs=0;legs<16;++legs) {
        int f=legs&1,fs=(legs>>1)&1,r=(legs>>2)&1,rs=(legs>>3)&1;
        setup();configured_rule=rule;set_sight(f,fs,r,rs);
        CHECK(wl3_los_sight_rule(&shooter)==rule && shares_now()==expected_share(rule,f,fs,r,rs));
        CHECK(!fight_a() && !handles_live && !probing);
    }
    if(errors>before)printf("FAIL two_way_los shares sight under %s\n",wl3_los_rule_name(rule));
}
static void shares_sight_moves_no_counter(void) {
    wl3_los_fight *f;wl3_los_counters before;
    setup();set_sight(0,0,1,0);(void)call_visible(&target,shooter_eye(),true);f=fight_a();
    CHECK(f);
    if(!f)return;
    before=f->c;
    CHECK(shares_now() && !memcmp(&f->c,&before,sizeof(before)) && !probing);
}
static void sight_rule_is_off_where_the_hook_returns_the_base_game(void) {
    unsigned char p[WL3_LOS_MESSAGE_SIZE];
    setup();option=0;CHECK(wl3_los_sight_rule(&shooter)==WL3_LOS_OFF);
    setup();peers_capable=0;CHECK(wl3_los_sight_rule(&shooter)==WL3_LOS_OFF);
    setup();test_bypass=1;CHECK(wl3_los_sight_rule(&shooter)==WL3_LOS_OFF);
    setup();active=0;CHECK(wl3_los_sight_rule(&shooter)==WL3_LOS_OFF);
    setup();set_ptr(&shooter,MOB_ZONE,NULL);CHECK(wl3_los_sight_rule(&shooter)==WL3_LOS_OFF);
    setup();host=0;CHECK(wl3_los_sight_rule(&shooter)==WL3_LOS_OFF);
    wl3_los_encode(p,501,WL3_LOS_AND);receive_fight(p,sizeof(p));CHECK(wl3_los_sight_rule(&shooter)==WL3_LOS_AND);
    setup();set_sight(1,1,1,1);
    CHECK(!wl3_los_shares_sight(&target,&shooter,target_eye(),shooter_eye(),WL3_LOS_OFF) && !original_count);
    setup();configured_rule=WL3_LOS_SHADOW;
    CHECK(wl3_los_rule_for(&shooter,NULL)==WL3_LOS_SHADOW && wl3_los_sight_rule(&shooter)==WL3_LOS_OFF);
}
static void shares_sight_matches_the_hook_either_way_for_a_square_less_unit(void) {
    static const wl3_los_rule rules[]={WL3_LOS_OR,WL3_LOS_AND,WL3_LOS_STRAIGHT};
    object *const square_less[]={&target,&shooter};
    size_t k,u;int bits,before;
    for(k=0;k<WL3_COUNT(rules);++k)for(u=0;u<WL3_COUNT(square_less);++u)for(bits=0;bits<16;++bits) {
        int either;
        setup();configured_rule=rules[k];set_ptr(square_less[u],MOB_CURRENT_SQUARE,NULL);
        set_sight(bits&1,(bits>>1)&1,(bits>>2)&1,(bits>>3)&1);
        before=errors;
        either=call_visible(&target,shooter_eye(),true) || call_from_the_target(true);
        CHECK(shares_now()==either);
        if(errors>before)printf("FAIL two_way_los drawn units with a square-less %s: rule %s, sight bits %d\n",
            u?"enemy":"party unit",wl3_los_rule_name(rules[k]),bits);
    }
}
static int count_since(int mark,const char *text) {
    int i,n=0;
    for(i=mark;i<logs;++i)if(i>=logs-16 && strstr(log_lines[i%16],text))++n;
    return n;
}
static void without_its_provider_the_option_is_unavailable_and_the_rule_off(void) {
    int mark;
    setup();option_available=0;set_sight(0,0,1,1);
    CHECK(wl3_los_sight_rule(&shooter)==WL3_LOS_OFF);
    CHECK(!call_visible(&target,shooter_eye(),true) && original_count==1);
    mark=logs;frame();frame();
    CHECK(count_since(mark,"option is unavailable")==1);
    setup();mark=logs;frame();CHECK(!count_since(mark,"option is unavailable"));
}
static void *observed_attacker,*observed_target;
static int observed;
static void observer(void *attacker,void *t) {observed_attacker=attacker;observed_target=t;++observed;}
static void attack_observer_gets_every_npc_attack(void) {
    attack_setup();wl3_los_set_attack_observer(observer);observed=0;
    land();
    CHECK(observed==1 && observed_attacker==&shooter && observed_target==&target);
    set_byte(&result,RESULT_FROM_STATUS,1);land();CHECK(observed==1);
    set_byte(&result,RESULT_FROM_STATUS,0);world.npc_attacker=0;land();CHECK(observed==1);
    world.npc_attacker=1;active=0;land();CHECK(observed==1 && damage_calls==4);
    wl3_los_set_attack_observer(NULL);
}
static void test_drawn_units_api(void) {
    shares_sight_follows_the_rule_for_every_leg(WL3_LOS_OR);
    shares_sight_follows_the_rule_for_every_leg(WL3_LOS_AND);
    shares_sight_follows_the_rule_for_every_leg(WL3_LOS_STRAIGHT);
    shares_sight_moves_no_counter();sight_rule_is_off_where_the_hook_returns_the_base_game();
    shares_sight_matches_the_hook_either_way_for_a_square_less_unit();
    without_its_provider_the_option_is_unavailable_and_the_rule_off();
    attack_observer_gets_every_npc_attack();
    printf("PASS two_way_los drawn units' share-sight through the hooked test: or = either way, and = both ways, straight "
           "= either straight ray, for all 16 base legs; as probes (no counter, no latch, probe flag restored); the same "
           "answer as the hooked test either way when either unit has no grid square, under or, and and straight; the "
           "rule is off with the option off or unavailable (its provider inactive, one line), a mixed session, bypass, "
           "shadow, the feature inactive, outside fights and on a guest without the host's message; the attack observer "
           "gets every NPC attack that lands, not status damage or a player's attack\n");
}

/* ---- frame tick and local-test switches ------------------------------------------------------------------------- */
static void ended_fight_is_logged_and_released(void) {
    setup();(void)call_visible(&target,shooter_eye(),true);
    CHECK(fight_a() && handles_live==1);
    frame_calls=0;net_ticks=0;make_alive(&zone_a,0);
    frame();
    CHECK(frame_calls==1 && net_ticks==1 && !fight_a() && handles_live==0 && strstr(last_log(),"zone=501 ended"));
}
static void housekeeping_runs_each_period(void) {
    setup();net_ticks=0;
    frame();frame();CHECK(net_ticks==1);
    clock_ms+=WL3_LOS_HOUSEKEEPING_MS-1;frame();CHECK(net_ticks==1);
    clock_ms+=1;frame();CHECK(net_ticks==2);
}
static void evicted_fight_is_logged_and_released(void) {
    size_t i;int mark;
    setup();mark=logs;
    for(i=0;i<WL3_COUNT(fight_zones);++i){make_alive(&fight_zones[i],1);turn_detour(&fight_zones[i],0,true,NULL);}
    CHECK(handles_live==WL3_LOS_FIGHTS && logged_since(mark,"zone=600 evicted:") && !wl3_los_fight_find(&fights,&fight_zones[0]));
    CHECK(wl3_los_fight_find(&fights,&fight_zones[WL3_LOS_FIGHTS]));
}
static int session_line_after_report_delay(void) {
    int mark=logs;
    clock_ms+=WL3_LOS_SESSION_REREAD_MS;frame();
    clock_ms+=WL3_LOS_MIXED_REPORT_MS;frame();
    return mark;
}
static void session_lines_name_the_cause(void) {
    static const struct { wl3_los_net_state state; const char *text; } causes[]={
        {WL3_LOS_NET_UNAVAILABLE,"transport is unavailable"},{WL3_LOS_NET_HANDLER_NOT_REGISTERED,"isn't registered yet"},
        {WL3_LOS_NET_GUEST_UNPROVEN,"hasn't answered"},{WL3_LOS_NET_3P_INACTIVE,"three-player fight message (two_way_los_3p)"}};
    int mark;size_t i;
    setup();frame();peers_capable=0;mark=session_line_after_report_delay();
    CHECK(logs==mark+1 && strstr(last_log(),"off this session") && strstr(last_log(),"options wire"));
    peers_capable=1;clock_ms+=WL3_LOS_SESSION_REREAD_MS;frame();
    CHECK(logs==mark+2 && strstr(last_log(),"on again"));
    for(i=0;i<WL3_COUNT(causes);++i) {
        setup();frame();net_state=causes[i].state;mark=session_line_after_report_delay();
        CHECK(logs==mark+1 && strstr(last_log(),"off this session") && strstr(last_log(),causes[i].text));
    }
    setup();frame();multiplayer=0;net_state=WL3_LOS_NET_UNAVAILABLE;mark=session_line_after_report_delay();
    CHECK(logs==mark && wl3_los_session_capable());
}
static void unit_fields_for_the_matrix(void) {
    wl3_los_node_id n;
    setup();
    CHECK(wl3_los_unit_square(&shooter,&n) && n.x==23 && n.z==12 && n.y==FLOOR);
    CHECK(wl3_los_node_at(target_eye(),0,&n) && n.x==24 && n.z==8 && !wl3_los_node_at(off_grid_eye(),0,&n));
    CHECK(wl3_los_node_at(off_grid_eye(),1,&n) && n.x==22 && n.z==12 && grid_walks==1);
    CHECK(wl3_los_unit_state(&shooter)==0);set_byte(&shooter,MOB_STATE,3);CHECK(wl3_los_unit_state(&shooter)==3);
    set_ptr(&shooter,MOB_CURRENT_SQUARE,NULL);CHECK(!wl3_los_unit_square(&shooter,&n));
    CHECK(wl3_los_unit_moving(&shooter)==0);set_byte(&shooter,MOB_MOVING,1);CHECK(wl3_los_unit_moving(&shooter)==1);
    world.astar=0;CHECK(!wl3_los_node_at(target_eye(),0,&n));
    make_alive(&shooter,0);CHECK(wl3_los_unit_state(&shooter)==-1 && wl3_los_unit_moving(&shooter)==-1);
}
static void local_test_switches(void) {
    setup();local_test=0;CHECK(!wl3_los_test_bypass(1) && !test_bypass && wl3_los_test_rule(WL3_LOS_AND)<0);
    CHECK(wl3_los_test_rule(WL3_LOS_SHADOW)<0 && configured_rule==WL3_LOS_CONFIGURED_RULE);
    config.debug_hooks=0;local_test=1;CHECK(wl3_los_test_rule(WL3_LOS_SHADOW)<0 && configured_rule==WL3_LOS_CONFIGURED_RULE);
    CHECK(!wl3_los_test_bypass(1) && !test_bypass);config.debug_hooks=1;
    CHECK(wl3_los_test_rule(WL3_LOS_SHADOW)==WL3_LOS_SHADOW && configured_rule==WL3_LOS_SHADOW);
    (void)call_visible(&target,shooter_eye(),true);CHECK(fight_a() && fight_a()->rule==WL3_LOS_SHADOW);
    reset_fights();
    CHECK(wl3_los_test_bypass(1)==1 && wl3_los_test_bypass(-1)==1 && wl3_los_test_bypass(0)==0);
    CHECK(wl3_los_test_rule(WL3_LOS_STRAIGHT)==WL3_LOS_STRAIGHT && wl3_los_test_rule(-1)==WL3_LOS_STRAIGHT);
    set_sight(1,0,1,1);CHECK(!call_visible(&target,shooter_eye(),true) && !original_calls[0].corner);
    CHECK(wl3_los_base_visible(&shooter,&target,shooter_eye(),1)==1);
    active=0;CHECK(wl3_los_base_visible(&shooter,&target,shooter_eye(),1)==-1);
    CHECK(wl3_los_probe(1)==0 && wl3_los_probe(1)==1 && wl3_los_probe(0)==1 && wl3_los_probe(0)==0);
}
static void test_tick_and_debug(void) {
    ended_fight_is_logged_and_released();housekeeping_runs_each_period();evicted_fight_is_logged_and_released();
    session_lines_name_the_cause();local_test_switches();unit_fields_for_the_matrix();
    printf("PASS two_way_los frame tick (ended and evicted fights logged and released, housekeeping each period, session "
           "off/on lines naming each cause, single player needs no transport) and the local-test bypass, rule and probe "
           "switches (bypass and rule refused outside local tests, probe returns the state it replaces)\n");
}

/* ---- hook windows against the image -------------------------------------------------------------------------- */
static int read_image(FILE *f,uint32_t rva,unsigned char *out,size_t n) {
    unsigned char header[4096];uint32_t pe,count,optional,i;
    if(_fseeki64(f,0,SEEK_SET) || fread(header,1,sizeof(header),f)!=sizeof(header))return 0;
    pe=*(uint32_t *)(header+0x3c);count=*(uint16_t *)(header+pe+6);optional=*(uint16_t *)(header+pe+20);
    for(i=0;i<count;i++) {
        unsigned char *s=header+pe+24+optional+40*i;uint32_t vsize=*(uint32_t *)(s+8),va=*(uint32_t *)(s+12),raw=*(uint32_t *)(s+20);
        if(rva>=va && rva+n<=va+vsize)return !_fseeki64(f,(long long)raw+(rva-va),SEEK_SET) && fread(out,1,n,f)==n;
    }
    return 0;
}
/* ---- the cost observer (los_cost) ---------------------------------------------------------------------------- */
typedef struct { void *shooter,*target;int probe;wl3_los_leg leg;uint64_t ticks;int result; } leg_seen;
static leg_seen legs_seen[8];
static uint64_t cost_reads,fog_start_seen;
static int legs_count,fog_begun,fog_ended,frames_at_begin,frames_at_end,turns_count,turn_faction_seen;
static void *fog_object_seen,*turn_zone_seen;
static uint64_t cost_clock(void) {++cost_reads;return cost_now+=10;}
static void cost_leg(void *s,void *t,int probe,wl3_los_leg leg,uint64_t ticks,int answer) {
    if(legs_count<8){leg_seen x;x.shooter=s;x.target=t;x.probe=probe;x.leg=leg;x.ticks=ticks;x.result=answer;legs_seen[legs_count]=x;}
    ++legs_count;
}
static uint64_t cost_fog_begin(void *fow) {++fog_begun;fog_object_seen=fow;frames_at_begin=frame_calls;return 4242;}
static void cost_fog_end(void *fow,uint64_t start) {(void)fow;++fog_ended;fog_start_seen=start;frames_at_end=frame_calls;}
static void cost_turn(void *zone,int faction) {++turns_count;turn_zone_seen=zone;turn_faction_seen=faction;}
static const wl3_los_cost_observer cost_fake={cost_clock,cost_leg,cost_fog_begin,cost_fog_end,cost_turn};
static void observe_costs(void) {
    wl3_los_set_cost_observer(&cost_fake);cost_reads=0;legs_count=0;fog_begun=fog_ended=turns_count=0;cost_original_ticks=7;
}
static void without_an_observer_no_clock_is_read(void) {
    setup();cost_reads=0;set_sight(0,0,1,0);
    (void)call_visible(&target,shooter_eye(),true);frame();turn_detour(&zone_a,2,false,NULL);
    CHECK(!cost_reads && original_count==2 && !legs_count && !fog_begun && !turns_count);
}
static void each_leg_is_timed_around_the_game_call(void) {
    setup();observe_costs();set_sight(0,0,1,0);
    CHECK(call_visible(&target,shooter_eye(),true) && legs_count==2 && cost_reads==4);
    CHECK(legs_seen[0].shooter==&shooter && legs_seen[0].target==&target && !legs_seen[0].probe);
    CHECK(legs_seen[0].leg==WL3_LOS_LEG_FORWARD && legs_seen[0].ticks==17 && legs_seen[0].result==0);
    CHECK(legs_seen[1].leg==WL3_LOS_LEG_REVERSE && legs_seen[1].ticks==17 && legs_seen[1].result==1);
    set_sight(1,1,0,0);legs_count=0;
    CHECK(call_visible(&target,shooter_eye(),true) && legs_count==1 && legs_seen[0].result==1);
    setup();observe_costs();set_sight(0,0,1,1);world.ray_hit=1;world.square=1;
    CHECK(call_visible(&target,west_eye(),true) && legs_count==2 && legs_seen[1].leg==WL3_LOS_LEG_REVERSE);
    CHECK(legs_seen[1].result==1 && legs_seen[1].ticks==10);
    setup();observe_costs();(void)call_visible(&door,shooter_eye(),true);
    CHECK(legs_count==1 && legs_seen[0].target==&door);
}
static void off_bypass_and_probes_are_timed_too(void) {
    int was;
    setup();observe_costs();option=0;set_sight(0,0,1,0);
    CHECK(!call_visible(&target,shooter_eye(),true) && legs_count==1 && legs_seen[0].leg==WL3_LOS_LEG_FORWARD && legs_seen[0].ticks==17);
    setup();observe_costs();test_bypass=1;set_sight(0,0,1,0);
    CHECK(!call_visible(&target,shooter_eye(),true) && legs_count==1 && original_count==1 && !legs_seen[0].probe);
    setup();observe_costs();set_sight(0,0,1,0);
    was=wl3_los_probe(1);(void)call_visible(&target,shooter_eye(),true);(void)wl3_los_probe(was);
    CHECK(legs_count==2 && legs_seen[0].probe && legs_seen[1].probe);
    setup();observe_costs();active=0;
    (void)call_visible(&target,shooter_eye(),true);
    CHECK(!legs_count && !cost_reads && original_count==1);
}
static void the_fog_tick_is_timed_around_managed_update(void) {
    setup();observe_costs();
    frame_detour(&renderer,0.016f,NULL);
    CHECK(fog_begun==1 && fog_ended==1 && fog_object_seen==&renderer && fog_start_seen==4242);
    CHECK(frames_at_end==frames_at_begin+1);
    active=0;frame();
    CHECK(fog_begun==2 && fog_ended==2);
}
static void the_hosts_turn_changes_are_reported(void) {
    setup();observe_costs();
    turn_detour(&zone_a,2,false,NULL);
    CHECK(turns_count==1 && turn_zone_seen==&zone_a && turn_faction_seen==2);
    host=0;turn_detour(&zone_a,1,false,NULL);host=1;
    active=0;turn_detour(&zone_a,1,false,NULL);active=1;
    turn_detour(NULL,1,false,NULL);
    CHECK(turns_count==1);
}
static void test_cost_observer(void) {
    without_an_observer_no_clock_is_read();each_leg_is_timed_around_the_game_call();off_bypass_and_probes_are_timed_too();
    the_fog_tick_is_timed_around_managed_update();the_hosts_turn_changes_are_reported();
    wl3_los_set_cost_observer(NULL);
    printf("PASS two_way_los cost observer: with none set no clock is read; each leg (the base test, and the reverse leg "
           "only when the rule asks for it, at the live eye or computed) is reported with its span around the game's call, "
           "its answer and the probe flag, under every rule, under bypass and for doors; ManagedUpdate's original runs "
           "between fog_begin and fog_end; the host's turn changes are reported, a guest's and an inactive feature's not\n");
}

static void test_sites(const char *path) {
    FILE *f=NULL;size_t i;unsigned char bytes[64];
    if(!path){printf("SKIP two_way_los hook windows: no GameAssembly.dll given\n");return;}
    if(fopen_s(&f,path,"rb") || !f){printf("FAIL two_way_los: cannot open %s\n",path);++errors;return;}
    for(i=0;i<WL3_COUNT(hooks);++i) {
        const wl3_site *s=&hooks[i].site;
        CHECK(s->length<=sizeof(bytes) && hooks[i].stolen>=5 && hooks[i].stolen<=s->length && !s->mask && !s->fixup_count);
        CHECK(read_image(f,s->rva,bytes,s->length) && !memcmp(bytes,s->expected,s->length));
    }
    fclose(f);
    printf("PASS two_way_los hook windows: %zu sites (IsTargetVisible, CallRpcSelectNextGroup, Mob.TakeDamage_Client, "
           "FOWSystem.ManagedUpdate) match the image byte for byte\n",WL3_COUNT(hooks));
}

int main(int argc,char **argv) {
    test_rules();test_ray();test_session();test_wire();test_table_and_lines();tally_rows();
    test_off_paths();test_or_live_eye();test_or_computed_leg();test_agreement_with_game_call();
    test_and_straight_and_targets();test_downed();test_latch_and_guest();probes_count_nothing_and_latch_nothing();test_attacks();
    test_tick_and_debug();test_drawn_units_api();test_cost_observer();
    test_sites(argc>1?argv[1]:NULL);
    reset_fights();
    CHECK(!dead_object_calls_total);
    if(errors){printf("two_way_los tests: %d failures of %d checks\n",errors,checks);return 1;}
    printf("PASS two_way_los: %d checks\n",checks);
    return 0;
}
