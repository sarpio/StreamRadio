#pragma once
#include <Arduino.h>

// Odtwarzacz strumieni na PCM5102. Działa w dwóch osobnych zadaniach o priorytecie wyższym niż ekran:
//   "player" (rdzeń 1)       sieć -> bufor w PSRAM
//   "PeriodicTask" (rdzeń 0) bufor -> dekoder -> I2S, tworzone przez bibliotekę
enum class PlayState : uint8_t { Stopped, Connecting, Buffering, Playing, Retrying };

struct PlayerInfo {
  PlayState state = PlayState::Stopped;
  char title[160] = "";  // wykonawca i utwór, jeśli stacja je podaje
  char about[120] = "";  // opis albo gatunek podany przez stację
  char codec[8] = "";
  uint32_t bitrate = 0;  // bit/s, 0 = nieznany
  uint32_t sampleRate = 0;
};

// Poziom sygnału przed regulacją głośności, 0..1 pełnej skali; [0] = lewy, [1] = prawy
struct Levels {
  float rms[2], peak[2];
};

static constexpr uint8_t VOLUME_MAX = 30;

// Korektor 5-pasmowy: skrajne pasma półkowe, środkowe dzwonowe. Działa przed regulacją głośności.
static constexpr int EQ_BANDS = 5, EQ_MAX_DB = 12;
static constexpr uint16_t EQ_FREQ[EQ_BANDS] = {60, 250, 1000, 4000, 12000};  // Hz

void playerBegin(uint8_t volume);
void playerPlay(const String& url);
void playerReconnect();  // po odzyskaniu Wi-Fi: stare połączenie ze stacją już nie działa
void playerSetVolume(uint8_t volume);  // 0..VOLUME_MAX
void playerSetMute(bool mute);
void playerSetEq(const int8_t (&gains)[EQ_BANDS]);  // dB, -EQ_MAX_DB..EQ_MAX_DB
Levels playerLevels();          // od poprzedniego wywołania
uint32_t playerStalledMs();    // od kiedy stacja nie przysyła danych, 0 = przysyła
bool playerGetInfo(PlayerInfo& out);  // true, gdy coś się zmieniło od ostatniego wywołania
