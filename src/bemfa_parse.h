// KeyWake — Bemfa message parsing.
// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

int kw_bemfa_msg(const char *line, char *out, size_t cap);
int kw_bemfa_is_trigger(const char *msg, const char *keyword);
int kw_bemfa_topic_ok(const char *topic);
int kw_bemfa_uid_ok(const char *uid);

#ifdef __cplusplus
}
#endif
