#include "stations.h"
#include <algorithm>
#include <string>

extern const char STATIONS_TXT[] asm("_binary_config_stations_txt_start");

static std::string_view trim(std::string_view s) {
  const size_t a = s.find_first_not_of(" \t\r");
  if (a == s.npos) return {};
  return s.substr(a, s.find_last_not_of(" \t\r") - a + 1);
}

std::vector<StationGroup> loadStations() {
  std::vector<StationGroup> groups;
  std::string_view text(STATIONS_TXT);  // embed_txtfiles dopisuje zero na końcu
  while (!text.empty()) {
    const size_t nl = text.find('\n');
    const std::string_view line = trim(text.substr(0, nl));
    text.remove_prefix(nl == text.npos ? text.size() : nl + 1);

    if (line.empty() || line[0] == '#') continue;
    if (line.front() == '[' && line.back() == ']') {
      groups.push_back({trim(line.substr(1, line.size() - 2)), {}});
      continue;
    }
    const size_t bar = line.rfind('|');
    if (bar == line.npos) continue;
    const Station st{trim(line.substr(0, bar)), trim(line.substr(bar + 1))};
    if (st.name.empty() || st.url.substr(0, 4) != "http") continue;
    if (groups.empty()) groups.push_back({"Stacje", {}});
    groups.back().stations.push_back(st);
  }
  for (size_t i = groups.size(); i-- > 0;)
    if (groups[i].stations.empty()) groups.erase(groups.begin() + i);
  for (auto& g : groups) sortStations(g.stations);
  return groups;
}

// Małe litery bez znaków diakrytycznych, np. "Złote" -> "zlote"
static void fold(std::string_view in, std::string& out) {
  static const char LATIN[] =  // U+00C0..U+017F
    "aaaaaaaceeeeiiiidnoooooxouuuuytsaaaaaaaceeeeiiiidnooooo ouuuuyty"
    "aaaaaaccccccccddddeeeeeeeeeegggggggghhhhiiiiiiiiiiiijjkkklllllll"
    "lllnnnnnn nnoooooooorrrrrrssssssssttttttuuuuuuuuuuuuwwyyyzzzzzzs";
  out.clear();
  for (size_t i = 0; i < in.size(); ++i) {
    const uint8_t c = in[i];
    if (c < 0x80) {
      out += (char)tolower(c);
    } else if ((c & 0xE0) == 0xC0 && i + 1 < in.size()) {
      const int cp = (c & 0x1F) << 6 | (in[++i] & 0x3F);
      out += cp >= 0xC0 && cp < 0x180 ? LATIN[cp - 0xC0] : ' ';
    } else if (c >= 0xE0) {  // dłuższe sekwencje UTF-8: jeden znak zastępczy
      out += ' ';
    }
  }
}

// Porządek naturalny: ciągi cyfr porównywane jako liczby ("RMF 5" przed "RMF 20")
static bool naturalLess(const std::string& a, const std::string& b) {
  size_t i = 0, j = 0;
  while (i < a.size() && j < b.size()) {
    if (isdigit((unsigned char)a[i]) && isdigit((unsigned char)b[j])) {
      while (i < a.size() && a[i] == '0') ++i;
      while (j < b.size() && b[j] == '0') ++j;
      size_t ei = i, ej = j;
      while (ei < a.size() && isdigit((unsigned char)a[ei])) ++ei;
      while (ej < b.size() && isdigit((unsigned char)b[ej])) ++ej;
      if (ei - i != ej - j) return ei - i < ej - j;
      const int c = a.compare(i, ei - i, b, j, ej - j);
      if (c) return c < 0;
      i = ei;
      j = ej;
    } else {
      if (a[i] != b[j]) return a[i] < b[j];
      ++i;
      ++j;
    }
  }
  return a.size() - i < b.size() - j;
}

void sortStations(std::vector<Station>& stations) {
  std::vector<std::pair<std::string, Station>> keyed;
  keyed.reserve(stations.size());
  std::string folded;
  for (const auto& st : stations) {
    fold(st.name, folded);
    std::string key;
    for (const char c : folded)
      if (isalnum((unsigned char)c)) key += c;
    keyed.emplace_back(std::move(key), st);
  }
  std::stable_sort(keyed.begin(), keyed.end(), [](const auto& a, const auto& b) { return naturalLess(a.first, b.first); });
  for (size_t i = 0; i < stations.size(); ++i) stations[i] = keyed[i].second;
}

std::vector<Station> findStations(const std::vector<StationGroup>& groups, std::string_view phrase) {
  std::vector<Station> hits;
  std::string want, name;
  fold(trim(phrase), want);
  if (want.empty()) return hits;
  for (const auto& g : groups)
    for (const auto& st : g.stations) {
      fold(st.name, name);
      if (name.find(want) == name.npos) continue;
      if (std::none_of(hits.begin(), hits.end(), [&](const Station& h) { return h.url == st.url; })) hits.push_back(st);
    }
  sortStations(hits);
  return hits;
}
