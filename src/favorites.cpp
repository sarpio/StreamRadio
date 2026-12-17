#include "favorites.h"
#include <Arduino.h>
#include <Preferences.h>
#include <algorithm>
#include <string>

// Zawartość przy pierwszym uruchomieniu
static constexpr char DEFAULTS[] = "RADIO NUTA|http://stream.rcs.revma.com/0004tehdxzzuv\n";

static bool same(const Station& a, const Station& b) { return a.url == b.url; }

static std::vector<Station>::const_iterator locate(const std::vector<Station>& v, const Station& st) {
  return std::find_if(v.begin(), v.end(), [&](const Station& x) { return same(x, st); });
}

std::vector<Station> loadFavorites(const std::vector<StationGroup>& groups) {
  static std::string text;  // trzyma nazwy i adresy stacji, których nie ma już w stations.txt
  Preferences p;
  text = DEFAULTS;
  if (p.begin("fav", true)) {
    if (p.isKey("list")) {
      text.assign(p.getBytesLength("list"), '\0');
      p.getBytes("list", text.data(), text.size());
    }
    p.end();
  }
  std::vector<Station> out;
  std::string_view rest(text);
  while (!rest.empty() && out.size() < FAVORITES_MAX) {
    const size_t nl = rest.find('\n');
    const std::string_view line = rest.substr(0, nl);
    rest.remove_prefix(nl == rest.npos ? rest.size() : nl + 1);
    const size_t bar = line.rfind('|');
    if (bar == line.npos || bar == 0) continue;
    Station st{line.substr(0, bar), line.substr(bar + 1)};
    for (const auto& g : groups) {  // nazwa z listy ma pierwszeństwo
      const auto it = locate(g.stations, st);
      if (it != g.stations.end()) {
        st = *it;
        break;
      }
    }
    if (!isFavorite(out, st)) out.push_back(st);
  }
  sortStations(out);
  return out;
}

bool isFavorite(const std::vector<Station>& favorites, const Station& st) {
  return locate(favorites, st) != favorites.end();
}

bool toggleFavorite(std::vector<Station>& favorites, const Station& st) {
  const auto it = locate(favorites, st);
  if (it != favorites.end()) favorites.erase(it);
  else if (favorites.size() < FAVORITES_MAX) favorites.push_back(st);
  else return false;
  sortStations(favorites);

  std::string out;
  for (const auto& f : favorites) out.append(f.name).append("|").append(f.url).append("\n");
  if (out.empty()) out = "\n";  // pusta lista to nie to samo co brak zapisu
  Preferences p;
  if (!p.begin("fav")) return false;
  const bool ok = p.putBytes("list", out.data(), out.size()) == out.size();
  p.end();
  if (!ok) Serial.println("Ulubione: blad zapisu");
  return ok;
}
