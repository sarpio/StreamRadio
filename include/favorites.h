#pragma once
#include "stations.h"

// Ulubione w pamięci NVS, więc przetrwają wgranie nowego programu i nowej listy stacji
static constexpr size_t FAVORITES_MAX = 50;

std::vector<Station> loadFavorites(const std::vector<StationGroup>& groups);
bool isFavorite(const std::vector<Station>& favorites, const Station& st);
// Dodaje albo usuwa i zapisuje; false, gdy lista jest pełna
bool toggleFavorite(std::vector<Station>& favorites, const Station& st);
