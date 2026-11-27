#pragma once

typedef enum { WL3_LOG_CAP_DROP, WL3_LOG_CAP_WRITE, WL3_LOG_CAP_WRITE_LAST } wl3_log_cap_verdict;

/* written = lines this session so far; the caller counts a line only when the verdict isn't DROP. */
static inline wl3_log_cap_verdict wl3_log_cap_admit(unsigned written, unsigned limit) {
    if (written >= limit) return WL3_LOG_CAP_DROP;
    return written + 1u == limit ? WL3_LOG_CAP_WRITE_LAST : WL3_LOG_CAP_WRITE;
}
