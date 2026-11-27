/* plate_resync (t46-clone-sensor): decision table, one-shot suppression rule and plate identification. Never touches game code. */
#define WL3_PLATE_RESYNC_LOGIC_ONLY
#include "../src/features/plate_resync.c"
#include <stdio.h>
static int errors;
#define ASSERT(x) do { if(!(x)) {printf("FAIL plate_resync line %d: %s\n",__LINE__,#x); ++errors;} } while(0)

int main(void) {
    /* identification */
    ASSERT(wl3_plate_trigger_index("TriggerExperiment1")==1);
    ASSERT(wl3_plate_trigger_index("TriggerExperiment2")==2);
    ASSERT(wl3_plate_trigger_index("Trigger")==0);
    ASSERT(wl3_plate_trigger_index("TRIG_PressurePlate_GasGuantlet")==0);
    ASSERT(wl3_plate_trigger_index(NULL)==0);
    ASSERT(wl3_plate_switch_index("INT_Switch_1 (Under scene)")==1);
    ASSERT(wl3_plate_switch_index("INT_Switch_2 (Under scene)")==2);
    ASSERT(wl3_plate_switch_index("INT_Switch_PictureHider")==0);
    ASSERT(wl3_plate_switch_index("INT_Switch_Hidden_Plate")==0);
    ASSERT(wl3_plate_id_index("83b08073-28a1-4150-bc58-8655950cfc5d")==1);
    ASSERT(wl3_plate_id_index("0c129cce-d8f1-42fb-9f81-66942b184b57")==2);
    ASSERT(wl3_plate_id_index("prefix_0c129cce-d8f1-42fb-9f81-66942b184b57")==2);
    ASSERT(wl3_plate_id_index("00000000-0000-0000-0000-000000000000")==0);
    ASSERT(wl3_plate_id_index(NULL)==0);
    /* decision: (server,type,connected,trigger,switch,id,occupants,active) - at most one toggle per load */
    ASSERT(wl3_plate_resync_decide(1,5,1,1,1,1,0,1)==WL3_PLATE_RESET);     /* saved ON, nobody on it: one reset toggle */
    ASSERT(wl3_plate_resync_decide(1,5,1,2,2,2,0,1)==WL3_PLATE_RESET);
    ASSERT(wl3_plate_resync_decide(1,5,1,1,1,1,1,1)==WL3_PLATE_SUPPRESS);  /* saved ON, occupied: skip vanilla's re-toggle */
    ASSERT(wl3_plate_resync_decide(1,5,1,2,2,2,3,1)==WL3_PLATE_SUPPRESS);
    ASSERT(wl3_plate_resync_decide(1,5,1,1,1,1,1,0)==WL3_PLATE_KEEP);      /* saved off, occupied: vanilla toggles ON once */
    ASSERT(wl3_plate_resync_decide(1,5,1,2,2,2,0,0)==WL3_PLATE_KEEP);      /* saved off, empty: nothing */
    ASSERT(wl3_plate_resync_decide(1,5,1,1,1,1,-1,1)==WL3_PLATE_ANOMALY);  /* measurement failed: vanilla */
    ASSERT(wl3_plate_resync_decide(0,5,1,1,1,1,0,1)==WL3_PLATE_NOT_OURS);  /* guests never act */
    ASSERT(wl3_plate_resync_decide(1,4,1,1,1,1,0,1)==WL3_PLATE_NOT_OURS);  /* other trigger types */
    ASSERT(wl3_plate_resync_decide(1,5,2,1,1,1,0,1)==WL3_PLATE_NOT_OURS);  /* other wiring */
    ASSERT(wl3_plate_resync_decide(1,5,1,1,2,2,0,1)==WL3_PLATE_NOT_OURS);  /* plate 1 wired to switch 2 */
    ASSERT(wl3_plate_resync_decide(1,5,1,1,1,0,0,1)==WL3_PLATE_NOT_OURS);  /* name matches but GUID does not */
    ASSERT(wl3_plate_resync_decide(1,5,1,0,0,0,0,1)==WL3_PLATE_NOT_OURS);  /* any other scene's plate */
    ASSERT(wl3_plate_resync_decide(1,5,1,3,3,3,0,1)==WL3_PLATE_NOT_OURS);
    /* consume: (armed,same,now,deadline,numInTrigger) */
    ASSERT(wl3_plate_consume(1,1,1000,6000,1));    /* the load-time enter */
    ASSERT(wl3_plate_consume(1,1,6000,6000,2));
    ASSERT(!wl3_plate_consume(1,1,6001,6000,1));   /* expired */
    ASSERT(!wl3_plate_consume(1,1,1000,6000,0));   /* an exit (became empty) is never skipped */
    ASSERT(!wl3_plate_consume(1,0,1000,6000,1));   /* another plate */
    ASSERT(!wl3_plate_consume(0,1,1000,6000,1));   /* not armed */
    if(errors){printf("plate_resync: %d failure(s)\n",errors);return 1;}
    printf("PASS plate_resync decision table (reset/suppress/keep, at most one toggle per load), one-shot suppression rule, plate identification\n");
    return 0;
}
