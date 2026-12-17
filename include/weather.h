#pragma once
#include <Arduino.h>
#include <ctime>

// Pogoda z Open-Meteo (bez klucza). Miejsce: z build_flags WEATHER_LAT, WEATHER_LON, WEATHER_CITY,
// a bez nich ustalane po adresie IP (ip-api.com). Pobieranie w osobnym zadaniu, co 15 minut.
static constexpr int WEATHER_DAYS = 5;

struct WeatherDay {
  int code = -1;  // kod WMO
  float tmax = 0, tmin = 0;
  int rain = 0;   // największe prawdopodobieństwo opadu w ciągu dnia, %
  int wday = 0;   // 0 = niedziela
};

struct Weather {
  bool valid = false;
  char city[40] = "";
  char error[60] = "";  // ostatni błąd; dane mogą być starsze
  float temp = 0, feels = 0, wind = 0, pressure = 0;
  int humidity = 0, code = -1;
  bool day = true;
  WeatherDay days[WEATHER_DAYS];
  time_t updated = 0;
};

void weatherBegin();             // po połączeniu z Wi-Fi
void weatherRefresh();           // pobierz teraz, jeśli dane są starsze niż kilka minut
bool weatherGet(Weather& out);   // true, gdy coś się zmieniło od ostatniego wywołania
