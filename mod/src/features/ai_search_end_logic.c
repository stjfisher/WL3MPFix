#include "ai_search_end_logic.h"

/* States 0 to 4 are the search's first step and its four resumes; MoveNext returns false for any other. */
wl3_ase_verdict wl3_ase_decide(wl3_ase_step step) {
    if(step.state<0 || step.state>4 || !step.has_mob)return WL3_ASE_RUN;
    return step.zone==WL3_ASE_ZONE_IN_COMBAT?WL3_ASE_RUN:WL3_ASE_END;
}

/* What the base game's own release at the end of the square loop returns (VA 0x18117885A-0x181178A0E). */
const wl3_ase_scratch wl3_ase_scratch_lists[WL3_ASE_SCRATCH_LISTS]={
    {0xC8,0x18,false,"<canUseAbilitiesResults>5__9","canUseAbilityScratchpad"},
    {0xD8,0x20,false,"<abilityCosts>5__10","abilityCostsScratchpad"},
    {0x90,0x00,true,"<allNodes>5__5","allNodesScratchpad"},
    {0xA0,0x08,false,"<allNodePositions>5__6","allNodePositionsScratchpad"},
    {0xB0,0x10,false,"<allNodeCosts>5__7","allNodeCostsScratchpad"},
    {0xE8,0x28,true,"<nodePathCostPairs>5__11","nodePathCostPairScratchpad"},
};

bool wl3_ase_latch_first(wl3_ase_latch *latch,const void *search) {
    if(!latch || !search)return false;
    for(unsigned i=0;i<WL3_ASE_LATCH;++i)if(latch->search[i]==search)return false;
    latch->search[latch->next]=search;latch->next=(latch->next+1u)%WL3_ASE_LATCH;
    return true;
}
void wl3_ase_latch_forget(wl3_ase_latch *latch,const void *search) {
    if(!latch || !search)return;
    for(unsigned i=0;i<WL3_ASE_LATCH;++i)if(latch->search[i]==search)latch->search[i]=NULL;
}

unsigned wl3_ase_budget(wl3_ase_line kind) {
    static const unsigned budget[WL3_ASE_LINE_KINDS]={50u,50u};
    return kind<WL3_ASE_LINE_KINDS?budget[kind]:0u;
}
bool wl3_ase_admit(unsigned written[WL3_ASE_LINE_KINDS],wl3_ase_line kind) {
    if(!written || kind>=WL3_ASE_LINE_KINDS || written[kind]>=wl3_ase_budget(kind))return false;
    ++written[kind];
    return true;
}
