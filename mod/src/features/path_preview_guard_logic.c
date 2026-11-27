#include "path_preview_guard_logic.h"
#include "log_cap.h"

wl3_ppg_verdict wl3_ppg_decide(bool has_path) { return has_path ? WL3_PPG_ADD_PATH : WL3_PPG_SKIP_PATH; }

/* A hover preview runs every frame, so a repeat of the site's last line writes nothing. The time keeps a reload, which leaves the sites without hits for
 * longer, from silencing a line when the same net ids come back. */
wl3_ppg_line wl3_ppg_admit(wl3_ppg_lines *site, uint32_t user_net, uint32_t target_net, uint64_t now, unsigned budget) {
    bool repeat = site->lines && site->user_net == user_net && site->target_net == target_net &&
                  now - site->last_hit < WL3_PPG_REPEAT_MS;
    wl3_log_cap_verdict verdict;
    site->last_hit = now;
    if (repeat) return WL3_PPG_QUIET;
    verdict = wl3_log_cap_admit(site->lines, budget);
    if (verdict == WL3_LOG_CAP_DROP) return WL3_PPG_QUIET;
    site->user_net = user_net;
    site->target_net = target_net;
    ++site->lines;
    return verdict == WL3_LOG_CAP_WRITE_LAST ? WL3_PPG_WRITE_LAST : WL3_PPG_WRITE;
}
