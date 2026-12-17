#pragma once
#include <string>

namespace m3::utf8 {

inline int step(const std::string& s, int i, unsigned* cp) {
  unsigned char c = (unsigned char)s[i];
  int len = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1;
  if (i + len > (int)s.size()) len = (int)s.size() - i;
  unsigned v = len == 1 ? c : c & (0x7F >> len);
  for (int k = 1; k < len; k++) v = (v << 6) | (s[i + k] & 0x3F);
  *cp = v;
  return i + len;
}

// End of the user-perceived character that starts at `i`: emoji sequences, flags and combining marks stay whole.
inline int nextCluster(const std::string& s, int i) {
  int n = (int)s.size();
  if (i >= n) return n;
  unsigned cp, nx;
  i = step(s, i, &cp);
  bool flag = cp >= 0x1F1E6 && cp <= 0x1F1FF;
  while (i < n) {
    int j = step(s, i, &nx);
    if (flag && nx >= 0x1F1E6 && nx <= 0x1F1FF) { flag = false; i = j; continue; }
    if (nx == 0x200D) { i = j < n ? step(s, j, &nx) : j; continue; }
    bool extends = nx == 0xFE0F || nx == 0x20E3 || (nx >= 0x0300 && nx <= 0x036F) || (nx >= 0x1F3FB && nx <= 0x1F3FF) ||
                   (nx >= 0xE0020 && nx <= 0xE007F);
    if (!extends) break;
    i = j;
  }
  return i;
}

inline int prevCluster(const std::string& s, int i) {
  int at = 0;
  for (int k = 0; k < i && k < (int)s.size(); k = nextCluster(s, k)) at = k;
  return at;
}

}  // namespace m3::utf8
