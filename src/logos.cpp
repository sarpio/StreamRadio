#include "logos.h"
#include <cstring>

extern const uint8_t LOGOS_BIN[] asm("_binary_assets_logos_bin_start");
extern const uint8_t LOGOS_BIN_END[] asm("_binary_assets_logos_bin_end");

static uint32_t read32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

// Ta sama funkcja skrótu co w tools/make_logos.py
static uint32_t fnv1a(std::string_view s) {
  uint32_t h = 0x811C9DC5;
  for (const char c : s) h = (h ^ (uint8_t)c) * 0x01000193;
  return h;
}

Logo findLogo(std::string_view streamUrl) {
  const size_t total = LOGOS_BIN_END - LOGOS_BIN;
  if (total < 8 || memcmp(LOGOS_BIN, "LOGO", 4)) return {};
  const uint32_t count = read32(LOGOS_BIN + 4), want = fnv1a(streamUrl);
  if (8 + 12ull * count > total) return {};
  uint32_t lo = 0, hi = count;  // wpisy posortowane po skrócie
  while (lo < hi) {
    const uint32_t mid = (lo + hi) / 2;
    const uint8_t* e = LOGOS_BIN + 8 + 12 * mid;
    const uint32_t h = read32(e);
    if (h < want) {
      lo = mid + 1;
    } else if (h > want) {
      hi = mid;
    } else {
      const uint32_t offset = read32(e + 4), size = read32(e + 8);
      if (offset + (uint64_t)size > total) return {};
      return {LOGOS_BIN + offset, size};
    }
  }
  return {};
}
