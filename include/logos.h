#pragma once
#include <cstddef>
#include <cstdint>
#include <string_view>

// Logo stacji z assets/logos.bin (tworzy tools/make_logos.py): JPEG LOGO_PX x LOGO_PX
static constexpr int LOGO_PX = 64;

struct Logo {
  const uint8_t* data = nullptr;  // nullptr = stacja nie ma logo
  size_t size = 0;
  explicit operator bool() const { return data; }
};

Logo findLogo(std::string_view streamUrl);
