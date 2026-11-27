#include "combat_phase_camera_logic.h"

static bool player_faction(int faction) { return faction == 0 || faction == 1 || faction == 232; }

int wl3_cam_owner(wl3_cam_unit unit) {
    return unit.present && unit.pc && player_faction(unit.faction) ? unit.faction : WL3_CAM_NO_OWNER;
}
wl3_cam_involved wl3_cam_involve(wl3_cam_involved involved, int local, wl3_cam_unit unit) {
    int owner = wl3_cam_owner(unit);
    if (owner == WL3_CAM_NO_OWNER) return involved;
    if (owner == local) involved.yours = true;
    else involved.others = true;
    return involved;
}

const char *wl3_cam_verdict_name(wl3_cam_verdict verdict) {
    switch (verdict) {
    case WL3_CAM_BASE: return "base";
    case WL3_CAM_REFUSE: return "refused";
    case WL3_CAM_REFUSE_PACED: return "refused, paced";
    }
    return "?";
}
const char *wl3_cam_arm_name(wl3_cam_arm arm) {
    switch (arm) {
    case WL3_CAM_ARM_RULE: return "rule";
    case WL3_CAM_ARM_GUESTS: return "guests";
    case WL3_CAM_ARM_PACED: return "paced";
    case WL3_CAM_ARM_OFF: return "off";
    case WL3_CAM_ARMS: break;
    }
    return "?";
}

wl3_cam_verdict wl3_cam_follow(bool phase, int local, wl3_cam_unit unit) {
    int owner = wl3_cam_owner(unit);
    return phase && owner != WL3_CAM_NO_OWNER && owner != local ? WL3_CAM_REFUSE : WL3_CAM_BASE;
}

wl3_cam_follows wl3_cam_followed(wl3_cam_follow_fields camera) {
    if (camera.state == WL3_CAM_STATE_FOLLOW) {
        if (camera.following_mob) return camera.has_mob ? WL3_CAM_FOLLOWS_MOB : WL3_CAM_FOLLOWS_NOTHING;
        return camera.following_object && camera.has_object ? WL3_CAM_FOLLOWS_OBJECT : WL3_CAM_FOLLOWS_NOTHING;
    }
    if (camera.state != WL3_CAM_STATE_SNAP) return WL3_CAM_FOLLOWS_NOTHING;
    if (camera.has_center) return WL3_CAM_FOLLOWS_SUBJECT;
    if (camera.has_mob) return WL3_CAM_FOLLOWS_MOB;
    return camera.has_object ? WL3_CAM_FOLLOWS_OBJECT : WL3_CAM_FOLLOWS_NOTHING;
}

wl3_cam_verdict wl3_cam_frame(int local, wl3_cam_arm arm, wl3_cam_unit attacker, wl3_cam_involved targets) {
    bool host = local == 0, turret = attacker.present && !attacker.pc && player_faction(attacker.faction);
    wl3_cam_involved all = wl3_cam_involve(targets, local, attacker);
    /* the owners: turret shots frame every camera as in the base game */
    if (turret || arm == WL3_CAM_ARM_OFF || (arm == WL3_CAM_ARM_GUESTS && host) || all.yours || !all.others) return WL3_CAM_BASE;
    return arm == WL3_CAM_ARM_PACED && host ? WL3_CAM_REFUSE_PACED : WL3_CAM_REFUSE;
}

wl3_cam_framing wl3_cam_framing_finished(wl3_cam_framing_facts facts) {
    if (facts.local == 0 && facts.strike_window && facts.selected_in_phase) return WL3_CAM_FRAMING_DONE;
    if (facts.pacing) return WL3_CAM_FRAMING_HELD;
    return facts.attack_in_phase ? WL3_CAM_FRAMING_NO_WAIT : WL3_CAM_FRAMING_BASE;
}

static uint64_t open_run(const wl3_cam_wait_clock *c, uint64_t now_ms) { return c->open && now_ms >= c->open_since_ms ? now_ms - c->open_since_ms : 0; }
void wl3_cam_wait_close(wl3_cam_wait_clock *c, uint64_t now_ms) {
    c->closed_ms += open_run(c, now_ms);
    c->open = false;
}
void wl3_cam_wait_sample(wl3_cam_wait_clock *c, bool base_false, uint64_t now_ms) {
    if (!base_false) {
        wl3_cam_wait_close(c, now_ms);
        return;
    }
    if (!c->open) {
        c->open = true;
        c->open_since_ms = now_ms;
    }
}
uint64_t wl3_cam_wait_ms(const wl3_cam_wait_clock *c, uint64_t now_ms) { return c->closed_ms + open_run(c, now_ms); }
