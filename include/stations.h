#pragma once
#include <string_view>
#include <vector>

// Stacje z config/stations.txt, wbudowanego w program. Teksty leżą we flashu.
struct Station {
  std::string_view name, url;
};

struct StationGroup {
  std::string_view name;
  std::vector<Station> stations;
};

// Grupy niepuste, w kolejności z pliku; stacje w grupach posortowane (sortStations)
std::vector<StationGroup> loadStations();

// Alfabetycznie, bez względu na wielkość liter, znaki diakrytyczne, spacje i interpunkcję.
// Kanały jednej stacji ("RMF FM", "RMF Classic", "Chilli ZET", "Chillizet Ladies") trafiają obok siebie.
void sortStations(std::vector<Station>& stations);

// Stacje z frazą w nazwie, bez powtórzeń. Wielkość liter i znaki diakrytyczne bez znaczenia.
std::vector<Station> findStations(const std::vector<StationGroup>& groups, std::string_view phrase);
