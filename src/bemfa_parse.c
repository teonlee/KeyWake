// KeyWake — Bemfa message parsing, shared by firmware and host tests.
// SPDX-License-Identifier: Apache-2.0
#include "bemfa_parse.h"

#include <ctype.h>
#include <string.h>

static int eq_ci(const char *a, const char *b) {
  if (!a || !b) return 0;
  while (*a && *b) {
    if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
    ++a;
    ++b;
  }
  return *a == 0 && *b == 0;
}

int kw_bemfa_msg(const char *line, char *out, size_t cap) {
  if (!line || !out || cap == 0) return 0;
  out[0] = 0;
  const char *p = line;
  while (*p) {
    const char *amp = strchr(p, '&');
    size_t seglen = amp ? (size_t)(amp - p) : strlen(p);
    if (seglen >= 4 && (p[0] == 'm' || p[0] == 'M') &&
        (p[1] == 's' || p[1] == 'S') && (p[2] == 'g' || p[2] == 'G') && p[3] == '=') {
      size_t n = seglen - 4;
      if (n >= cap) n = cap - 1;
      memcpy(out, p + 4, n);
      out[n] = 0;
      while (n && (out[n - 1] == '\r' || out[n - 1] == '\n' || out[n - 1] == ' ')) {
        out[--n] = 0;
      }
      return n > 0;
    }
    if (!amp) break;
    p = amp + 1;
  }
  return 0;
}

int kw_bemfa_is_trigger(const char *msg, const char *keyword) {
  if (!msg || !msg[0]) return 0;
  if (keyword && keyword[0]) return eq_ci(msg, keyword);
  return eq_ci(msg, "on") || eq_ci(msg, "unlock") || eq_ci(msg, "wake");
}

int kw_bemfa_topic_ok(const char *topic) {
  size_t n = topic ? strlen(topic) : 0;
  if (n < 1 || n > 32) return 0;
  for (size_t i = 0; i < n; ++i) {
    unsigned char c = (unsigned char)topic[i];
    if (!isalnum(c) && c != '_' && c != '-') return 0;
  }
  return 1;
}

int kw_bemfa_uid_ok(const char *uid) {
  size_t n = uid ? strlen(uid) : 0;
  if (n < 8 || n > 64) return 0;
  for (size_t i = 0; i < n; ++i) {
    if (!isalnum((unsigned char)uid[i])) return 0;
  }
  return 1;
}
