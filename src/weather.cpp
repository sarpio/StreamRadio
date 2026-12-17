#include "weather.h"
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <mutex>

static constexpr uint32_t PERIOD_MS = 15 * 60 * 1000, FRESH_MS = 5 * 60 * 1000, RETRY_MS = 60 * 1000;

static std::mutex lock;  // chroni shared i changed
static Weather shared;
static bool changed = false;
static TaskHandle_t task = nullptr;

static bool getJson(const String& url, JsonDocument& doc, String& error) {
  HTTPClient http;
  http.setTimeout(8000);
  http.setConnectTimeout(8000);
  if (!http.begin(url)) {
    error = "błędny adres";
    return false;
  }
  const int code = http.GET();
  if (code != HTTP_CODE_OK) {
    error = code < 0 ? String("brak połączenia z serwerem") : "serwer: kod " + String(code);
    http.end();
    return false;
  }
  const DeserializationError e = deserializeJson(doc, http.getString());
  http.end();
  if (e) error = String("odpowiedź: ") + e.c_str();
  return !e;
}

static bool locate(float& lat, float& lon, String& city, String& error) {
#if defined(WEATHER_LAT) && defined(WEATHER_LON)
  lat = WEATHER_LAT;
  lon = WEATHER_LON;
#ifdef WEATHER_CITY
  city = WEATHER_CITY;
#endif
  return true;
#else
  JsonDocument doc;
  if (!getJson("http://ip-api.com/json/?fields=status,city,lat,lon", doc, error)) return false;
  if (doc["status"] != "success") {
    error = "nie udało się ustalić miejsca";
    return false;
  }
  lat = doc["lat"];
  lon = doc["lon"];
  city = doc["city"].as<const char*>();
  return true;
#endif
}

static bool fetch(float lat, float lon, Weather& w, String& error) {
  const String url = String("http://api.open-meteo.com/v1/forecast?latitude=") + String(lat, 3) + "&longitude=" +
                     String(lon, 3) +
                     "&current=temperature_2m,relative_humidity_2m,apparent_temperature,weather_code,wind_speed_10m,"
                     "surface_pressure,is_day"
                     "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max"
                     "&timezone=Europe%2FWarsaw&forecast_days=" + WEATHER_DAYS;
  JsonDocument doc;
  if (!getJson(url, doc, error)) return false;
  const JsonObject cur = doc["current"];
  if (cur.isNull()) {
    error = "odpowiedź bez danych";
    return false;
  }
  w.temp = cur["temperature_2m"];
  w.feels = cur["apparent_temperature"];
  w.humidity = cur["relative_humidity_2m"];
  w.code = cur["weather_code"];
  w.wind = cur["wind_speed_10m"];
  w.pressure = cur["surface_pressure"];
  w.day = cur["is_day"] != 0;
  const JsonObject daily = doc["daily"];
  for (int i = 0; i < WEATHER_DAYS; ++i) {
    WeatherDay& d = w.days[i];
    d.code = daily["weather_code"][i] | -1;
    d.tmax = daily["temperature_2m_max"][i];
    d.tmin = daily["temperature_2m_min"][i];
    d.rain = daily["precipitation_probability_max"][i] | 0;
    struct tm t = {};
    if (const char* date = daily["time"][i]) {  // "2026-12-17"
      sscanf(date, "%d-%d-%d", &t.tm_year, &t.tm_mon, &t.tm_mday);
      t.tm_year -= 1900;
      t.tm_mon -= 1;
      t.tm_hour = 12;
      mktime(&t);  // ustawia tm_wday
    }
    d.wday = t.tm_wday;
  }
  return true;
}

static void weatherTask(void*) {
  float lat = 0, lon = 0;
  bool located = false;
  String city;
  uint32_t wait = 0;
  for (;;) {
    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(wait));
    if (WiFi.status() != WL_CONNECTED) {
      wait = 5000;
      continue;
    }
    String error;
    Weather w;
    if (!located) located = locate(lat, lon, city, error);
    const bool ok = located && fetch(lat, lon, w, error);
    {
      std::lock_guard<std::mutex> g(lock);
      if (ok) {
        w.valid = true;
        w.updated = time(nullptr);
        strlcpy(w.city, city.c_str(), sizeof(w.city));
        shared = w;
      } else {
        strlcpy(shared.error, error.c_str(), sizeof(shared.error));
      }
      changed = true;
    }
    Serial.printf("[%lu] Pogoda: %s\n", millis(), ok ? "pobrana" : error.c_str());
    wait = ok ? PERIOD_MS : RETRY_MS;
  }
}

void weatherBegin() {
  if (!task) xTaskCreatePinnedToCore(weatherTask, "weather", 8192, nullptr, 1, &task, 0);
}

void weatherRefresh() {
  if (!task) return;
  {
    std::lock_guard<std::mutex> g(lock);
    if (shared.valid && time(nullptr) - shared.updated < (time_t)(FRESH_MS / 1000)) return;
  }
  xTaskNotifyGive(task);
}

bool weatherGet(Weather& out) {
  std::lock_guard<std::mutex> g(lock);
  if (!changed) return false;
  changed = false;
  out = shared;
  return true;
}
