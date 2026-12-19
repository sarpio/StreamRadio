// Radio internetowe: ESP32-S3 + TFT ST7796 + PCM5102.
// Ekran główny: odtwarzana stacja i poziom sygnału. Na dole każdego ekranu przyciski:
//   Stream      lista stacji z wyszukiwarką; na liście wraca do ekranu głównego
//   Radio       na razie nieaktywny (miejsce na RDA5807M)
//   Equalizer   korektor 5-pasmowy
//   Kalibracja  kalibracja dotyku
//   Pogoda      pogoda w okolicy: teraz i na 5 dni
// Zegar (czas polski, CET/CEST ze zmianą czasu) z serwerów NTP, w nagłówku ekranu głównego.
// Lista stacji po chwili bezczynności sama znika.
// ENC1: głośność; wciśnięcie = wyciszenie; przytrzymanie = dodaj do ulubionych lub usuń.
// ENC2: wybór stacji; wciśnięcie = odtwarzaj; przytrzymanie = wyszukiwarka.
//       W korektorze: obrót = wzmocnienie pasma, wciśnięcie = następne pasmo.
// MODE: następna grupa. Dotyk: przyciski, zakładki, stacje, lupa, gwiazdka, suwaki korektora.
// Przytrzymane przy starcie: ENC1 = kalibracja dotyku, ENC2 = konfiguracja Wi-Fi.
#include <Arduino.h>
#include <Preferences.h>
#include "controls.h"
#include "favorites.h"
#include "lgfx_config.h"
#include "logos.h"
#include "player.h"
#include "stations.h"
#include "weather.h"
#include "wifi_link.h"

static constexpr int W = 480, H = 320;
static constexpr int NAV_H = 40, NAV_Y = H - NAV_H;  // przyciski na dole, wspólne dla wszystkich ekranów
static constexpr int NAV_COUNT = 5, NAV_W = W / NAV_COUNT;
enum Nav : uint8_t { NAV_STREAM, NAV_RADIO, NAV_EQ, NAV_CALIB, NAV_WEATHER };
static const char* const NAV_LABELS[NAV_COUNT] = {"Stream", "Radio", "Equalizer", "Kalibracja", "Pogoda"};
static const char* const TIMEZONE = "CET-1CEST,M3.5.0,M10.5.0/3";  // Polska: zmiana czasu w ostatnie niedziele marca i października
static constexpr int TABS_H = 48, ROWS = 5, ROW_H = 30, VIEW_H = ROWS * ROW_H;
static constexpr int ICON = 26, ICON_X = 26, NAME_X = ICON_X + ICON + 8;  // logo na liście
static constexpr int PANEL_Y = TABS_H + VIEW_H, PANEL_H = NAV_Y - PANEL_Y;

static constexpr int TAB_AREA = W - 80;  // na prawo od zakładek: lupa i zasięg Wi-Fi
static constexpr int KEY_COLS = 10, KEY_ROWS = 4, KEY_W = W / KEY_COLS, KEY_H = 40, KEYS_H = KEY_ROWS * KEY_H;
static constexpr int KEYS_Y = NAV_Y - KEYS_H, FIELD_H = 42, PREVIEW_ROWS = 2;
// '<' kasuj, '_' spacja, '!' zamknij, '=' pokaż wyniki
static const char KEYS[] = "1234567890qwertyuiopasdfghjkl<zxcvbnm_!=";
static constexpr uint32_t LONG_PRESS_MS = 600;
static constexpr uint32_t MENU_TIMEOUT_MS = 10000, SEARCH_TIMEOUT_MS = 60000, VOLUME_SHOW_MS = 2500;

// Ekran odtwarzania: nagłówek, dane o stacji, wskaźniki poziomu
static constexpr int INFO_Y = 34, INFO_H = 180, METER_Y = INFO_Y + INFO_H, METER_H = NAV_Y - METER_Y;
static constexpr int WAVE_X = 34, WAVE_W = 350, WAVE_AMP = METER_H / 2 - 4;  // sinusoidy L/P, na prawo od nich siła Wi-Fi
static constexpr float WAVE_RANGE_DB = 40;  // od ciszy (linia prosta) do pełnej amplitudy
static constexpr uint32_t WAVE_FRAME_MS = 40, RSSI_MS = 2000;

// Korektor: nagłówek z przyciskiem "Płasko", pod nim kolumna na każde pasmo
static constexpr int LEVEL_X = 105, LEVEL_W = 150, SUN_X = 314;  // pasek głośności/jasności i ikona jasności w nagłówku
static constexpr int ARROW_W = 44, ARROW_Y = 96, ARROW_H = 72;     // poprzednia/następna stacja, y względem INFO_Y
static constexpr int BRIGHT_LEVELS = 10;
static constexpr uint8_t BRIGHT_PWM[BRIGHT_LEVELS] = {6, 10, 16, 24, 36, 54, 80, 120, 180, 255};  // oko widzi jasność logarytmicznie
static constexpr uint32_t BRIGHT_SHOW_MS = 4000;
static constexpr int EQ_HEAD_H = 40, EQ_COL_W = W / EQ_BANDS, EQ_RESET_X = W - 120;
static constexpr int EQ_TRACK_Y = 82, EQ_TRACK_H = 156;  // od +EQ_MAX_DB do -EQ_MAX_DB

static constexpr uint32_t C_BG = 0x10141AU, C_TABS = 0x1C232DU, C_PANEL = 0x18202AU, C_SEL = 0x2A5A8CU;
static constexpr uint32_t C_TEXT = 0xE8ECF0U, C_DIM = 0x8A96A3U, C_ACCENT = 0xFFB547U, C_ERROR = 0xFF6B5EU, C_OFF = 0x1E2630U;
static constexpr uint32_t C_WAVE[2] = {0x6EC1FFU, 0x1F6FE5U};  // lewy jasnoniebieski, prawy ciemnoniebieski

extern const uint8_t SANS_VLW[] asm("_binary_assets_sans19_vlw_start");
extern const uint8_t SANS_VLW_END[] asm("_binary_assets_sans19_vlw_end");
extern const uint8_t BOLD_VLW[] asm("_binary_assets_bold26_vlw_start");
extern const uint8_t BOLD_VLW_END[] asm("_binary_assets_bold26_vlw_end");

static LGFX tft;
static LGFX_Sprite canvas(&tft);  // jeden bufor na wszystkie części ekranu, wysokości wszystkiego nad przyciskami
static lgfx::PointerWrapper sansData, boldData;
static lgfx::VLWfont sans, bold;

static Encoder encVolume(ENC1_S1, ENC1_S2, ENC1_ACTIVE_HIGH), encStation(ENC2_S1, ENC2_S2, ENC2_ACTIVE_HIGH);
static Button btnMute(ENC1_SW, ENC1_ACTIVE_HIGH), btnPlay(ENC2_SW, ENC2_ACTIVE_HIGH), btnMode(MODE_SW);

static Preferences prefs;
static std::vector<StationGroup> groups;
static std::vector<int> cursor;  // zaznaczona stacja w każdej grupie
static int group = 0;
static std::vector<int> tabEnd;  // prawe krawędzie zakładek
static constexpr int FAVORITES = 0;  // numer grupy z ulubionymi
static Station playing;  // pusta nazwa = nic nie wybrano
enum class Screen : uint8_t { Playing, Menu, Search, Equalizer, Weather };
static Screen screen = Screen::Playing;
static uint32_t lastActivity = 0;  // ostatni ruch w menu lub wyszukiwarce
static uint32_t volumeUntil = 0;   // do kiedy pokazywać głośność w nagłówku, 0 = nie pokazywać
static int keyCursor = 10;
static String phrase;
static std::vector<Station> hits;
static int resultsGroup = -1;  // zakładka z wynikami, zawsze ostatnia
static int volume = 8;
static int bright = BRIGHT_LEVELS;  // 1..BRIGHT_LEVELS
static uint32_t brightUntil = 0;    // do kiedy pokazywać pasek jasności, 0 = nie pokazywać
static int playGroup = -1;          // grupa, z której włączono odtwarzaną stację
static bool muted = false;
static bool touchReady = false;
static PlayerInfo info;
static int8_t eq[EQ_BANDS] = {};
static int eqBand = 0;  // pasmo zmieniane enkoderem
static Weather weather;

static bool dirtyTabs = true, dirtyList = true, dirtyPanel = true;
static bool dirtyHeader = true, dirtyInfo = true, dirtyMeters = true;  // ekran odtwarzania
static bool dirtyField = false, dirtyKeys = false;  // wyszukiwarka
static bool dirtyEq = false, dirtyNav = true, dirtyWeather = false;
static uint32_t saveAt = 0, eqSaveAt = 0, brightSaveAt = 0;  // zapis z opóźnieniem, żeby oszczędzać flash

// ---------------------------------------------------------------- rysowanie

// Skraca tekst do szerokości, nie rozcinając znaków UTF-8
static String fit(std::string_view text, int width) {
  String s;
  s.concat(text.data(), text.size());
  if (canvas.textWidth(s) <= width) return s;
  while (!s.isEmpty()) {
    int n = s.length() - 1;
    while (n > 0 && (s[n] & 0xC0) == 0x80) --n;
    s.remove(n);
    if (canvas.textWidth(s + "…") <= width) break;
  }
  s.trim();
  return s + "…";
}

static void drawStar(int cx, int cy, int radius, bool filled, uint32_t color) {
  int px[10], py[10];
  for (int i = 0; i < 10; ++i) {
    const float a = -PI / 2 + i * PI / 5, d = i & 1 ? radius * 0.45f : radius;
    px[i] = cx + lroundf(cosf(a) * d);
    py[i] = cy + lroundf(sinf(a) * d);
  }
  for (int i = 0; i < 10; ++i) {
    const int n = (i + 1) % 10;
    if (filled) canvas.fillTriangle(cx, cy, px[i], py[i], px[n], py[n], color);
    else canvas.drawLine(px[i], py[i], px[n], py[n], color);
  }
}

static void drawWifi(int bottom = 25) {
  const int bars = wifiBars();
  for (int i = 0; i < 4; ++i) {
    const int h = 5 + i * 4;
    canvas.fillRect(W - 30 + i * 6, bottom - h, 4, h, i < bars ? C_TEXT : bars ? 0x3A4552U : C_ERROR);
  }
}

static void pushPart(int y, int h) {
  tft.setClipRect(0, y, W, h);
  canvas.pushSprite(0, y);
  tft.clearClipRect();
}

static void drawTabs() {
  canvas.fillRect(0, 0, W, TABS_H, C_TABS);
  canvas.setFont(&sans);
  canvas.setTextDatum(textdatum_t::middle_center);
  const int n = groups.size();
  // Szerokość zakładki zależy od nazwy; gdy miejsca brakuje, wszystkie są równe, a nazwy skracane
  int total = 0;
  std::vector<int> widths;
  for (const auto& g : groups) {
    widths.push_back(canvas.textWidth(fit(g.name, W)));
    total += widths.back();
  }
  const int pad = (TAB_AREA - total) / n;
  tabEnd.clear();
  for (int i = 0, x = 0; i < n; ++i) {
    const int w = pad >= 4 ? widths[i] + pad : TAB_AREA / n;
    const bool on = i == group;
    if (on) canvas.fillRect(x, TABS_H - 4, w, 4, C_ACCENT);
    if (i) canvas.drawFastVLine(x, 10, TABS_H - 20, 0x2C3744U);  // granica między zakładkami
    canvas.setTextColor(on ? C_TEXT : C_DIM);
    canvas.drawString(fit(groups[i].name, w - 2), x + w / 2, TABS_H / 2 - 1);
    tabEnd.push_back(x += w);
  }
  canvas.drawFastVLine(TAB_AREA, 10, TABS_H - 20, 0x2C3744U);
  const int lx = W - 60, ly = TABS_H / 2 - 4;  // lupa
  canvas.drawCircle(lx, ly, 10, C_TEXT);
  canvas.drawCircle(lx, ly, 9, C_TEXT);
  canvas.drawWideLine(lx + 7, ly + 7, lx + 15, ly + 15, 2, C_TEXT);
  drawWifi(TABS_H / 2 + 10);
  pushPart(0, TABS_H);
}

static int firstRow() {
  const int n = groups[group].stations.size();
  return constrain(cursor[group] - ROWS / 2 + 1, 0, max(0, n - ROWS));
}

static void drawList() {
  const auto& list = groups[group].stations;
  const int n = list.size(), first = firstRow();
  canvas.fillScreen(C_BG);
  canvas.setFont(&sans);
  canvas.setTextDatum(textdatum_t::middle_left);
  if (!n) {
    canvas.setTextColor(C_DIM);
    canvas.drawString("Brak ulubionych stacji.", 28, 70);
    canvas.drawString("Aby dodać, przytrzymaj ENC1 na wybranej stacji.", 28, 100);
  }
  for (int r = 0; r < ROWS && first + r < n; ++r) {
    const int i = first + r, y = r * ROW_H;
    const bool active = list[i].url == playing.url;
    if (i == cursor[group]) canvas.fillRoundRect(2, y + 1, W - 14, ROW_H - 2, 5, C_SEL);
    if (active) canvas.fillTriangle(10, y + 9, 10, y + 21, 19, y + 15, C_ACCENT);
    if (const Logo logo = findLogo(list[i].url))
      canvas.drawJpg(logo.data, logo.size, ICON_X, y + (ROW_H - ICON) / 2, 0, 0, 0, 0, (float)ICON / LOGO_PX);
    canvas.setTextColor(active ? C_ACCENT : C_TEXT);
    canvas.drawString(fit(list[i].name, W - 48 - NAME_X), NAME_X, y + ROW_H / 2);
    if (isFavorite(groups[FAVORITES].stations, list[i])) drawStar(W - 28, y + ROW_H / 2, 8, true, C_ACCENT);
  }
  if (n > ROWS) {
    const int h = max(14, VIEW_H * ROWS / n);
    canvas.fillRoundRect(W - 8, (VIEW_H - h) * first / (n - ROWS), 5, h, 2, C_DIM);
  }
  pushPart(TABS_H, VIEW_H);
}

// Komunikat zamiast utworu; nullptr, gdy stacja gra
static const char* statusText(uint32_t& color) {
  color = C_DIM;
  if (!wifiOnline()) {
    color = C_ERROR;
    return "Brak Wi-Fi, łączę ponownie…";
  }
  switch (info.state) {
    case PlayState::Stopped: return "ENC2: obrót wybiera, wciśnięcie odtwarza";
    case PlayState::Connecting: return "Łączę…";
    case PlayState::Buffering: return "Buforuję…";
    case PlayState::Retrying: color = C_ERROR; return "Stacja nie odpowiada, ponawiam…";
    case PlayState::Playing: break;
  }
  return nullptr;
}

static void drawPanel() {
  canvas.fillRect(0, 0, W, PANEL_H, C_PANEL);
  canvas.drawFastHLine(0, 0, W, C_SEL);
  canvas.setTextDatum(textdatum_t::top_left);

  canvas.setFont(&bold);
  canvas.setTextColor(C_TEXT);
  canvas.drawString(playing.name.empty() ? String("Wybierz stację") : fit(playing.name, W - 20), 10, 3);

  canvas.setFont(&sans);
  uint32_t color = C_DIM;
  const char* state = statusText(color);
  if (!state) {
    state = info.title;
    color = C_ACCENT;
  }
  canvas.setTextColor(color);
  canvas.drawString(fit(state, W - 20), 10, 33);

  // Pasek głośności i parametry strumienia
  canvas.setTextColor(muted ? C_ERROR : C_DIM);
  canvas.drawString(muted ? "Cisza" : "Głośność", 10, 57);
  const int barX = 105, barW = 190;
  canvas.fillRoundRect(barX, 64, barW, 10, 4, 0x2C3744U);
  if (volume) canvas.fillRoundRect(barX, 64, max(8, barW * volume / VOLUME_MAX), 10, 4, muted ? C_DIM : C_ACCENT);
  canvas.setTextColor(C_DIM);
  canvas.drawString(String(volume), barX + barW + 10, 57);
  if (info.state == PlayState::Playing) {
    canvas.setTextDatum(textdatum_t::top_right);
    canvas.drawString(String(info.codec) + " " + (info.bitrate + 500) / 1000 + " kb/s", W - 10, 57);
  }
  pushPart(PANEL_Y, PANEL_H);
}

static void drawLevel(const char* label, int value, int maxValue) {
  canvas.setTextColor(C_TEXT);
  canvas.drawString(label, 12, 17);
  canvas.fillRoundRect(LEVEL_X, 12, LEVEL_W, 10, 4, 0x2C3744U);
  if (value) canvas.fillRoundRect(LEVEL_X, 12, max(8, LEVEL_W * value / maxValue), 10, 4, C_ACCENT);
  canvas.drawString(String(value), LEVEL_X + LEVEL_W + 8, 17);
}

static void drawBrightIcon(int cx, int cy, uint32_t color) {
  for (int i = 0; i < 8; ++i) {
    const float a = i * PI / 4;
    canvas.drawLine(cx + lroundf(cosf(a) * 7), cy + lroundf(sinf(a) * 7), cx + lroundf(cosf(a) * 10), cy + lroundf(sinf(a) * 10), color);
  }
  canvas.fillCircle(cx, cy, 4, color);
}

static void drawHeader() {
  canvas.fillRect(0, 0, W, INFO_Y, C_BG);
  canvas.setFont(&sans);
  canvas.setTextDatum(textdatum_t::middle_left);
  if (brightUntil) {
    drawLevel("Jasność", bright, BRIGHT_LEVELS);
  } else if (muted) {
    canvas.setTextColor(C_ERROR);
    canvas.drawString("Wyciszone", 12, 17);
  } else if (volumeUntil) {
    drawLevel("Głośność", volume, VOLUME_MAX);
  } else if (info.state == PlayState::Playing) {
    canvas.setTextColor(C_DIM);
    String t = String(info.codec) + "  " + (info.bitrate + 500) / 1000 + " kb/s  " + String(info.sampleRate / 1000.0f, 1) + " kHz";
    t.replace('.', ',');
    canvas.drawString(fit(t.c_str(), SUN_X - 26), 12, 17);
  }
  drawBrightIcon(SUN_X, 16, brightUntil ? C_ACCENT : C_DIM);
  struct tm now;
  if (getLocalTime(&now, 0)) {
    char hm[6];
    strftime(hm, sizeof(hm), "%H:%M", &now);
    canvas.setFont(&bold);
    canvas.setTextDatum(textdatum_t::middle_right);
    canvas.setTextColor(C_TEXT);
    canvas.drawString(hm, W - 76, 17);
  }
  if (!playing.name.empty()) {
    const bool fav = isFavorite(groups[FAVORITES].stations, playing);
    drawStar(W - 56, 16, 11, fav, fav ? C_ACCENT : C_DIM);
  }
  drawWifi();
  pushPart(0, INFO_Y);
}

// Dzieli tekst na najwyżej dwa wiersze, w miejscu spacji; nadmiar skraca
static int wrap(std::string_view text, int width, String out[2]) {
  String all;
  all.concat(text.data(), text.size());
  if (canvas.textWidth(all) <= width) {
    out[0] = all;
    return 1;
  }
  int cut = -1;
  for (int sp = all.indexOf(' '); sp > 0; sp = all.indexOf(' ', sp + 1)) {
    if (canvas.textWidth(all.substring(0, sp)) > width) break;
    cut = sp;
  }
  if (cut < 0) {
    out[0] = fit(text, width);
    return 1;
  }
  out[0] = all.substring(0, cut);
  out[1] = fit(std::string_view(all.c_str() + cut + 1), width);
  return 2;
}

static bool canStep() { return playGroup >= 0 && playGroup < (int)groups.size() && groups[playGroup].stations.size() > 1; }

static void drawArrow(int x, bool next) {
  canvas.fillRoundRect(x, ARROW_Y, ARROW_W, ARROW_H, 8, C_PANEL);
  const int cx = x + ARROW_W / 2, cy = ARROW_Y + ARROW_H / 2, d = next ? 1 : -1;
  canvas.fillTriangle(cx - 7 * d, cy - 13, cx - 7 * d, cy + 13, cx + 9 * d, cy, C_TEXT);
}

static void drawInfo() {
  const bool arrows = canStep();
  const int w = arrows ? W - 2 * (ARROW_W + 14) : W - 24;  // tytuł między strzałkami
  canvas.fillScreen(C_BG);
  if (arrows) {
    drawArrow(6, false);
    drawArrow(W - 6 - ARROW_W, true);
  }
  canvas.setTextDatum(textdatum_t::top_center);
  int y = 4;
  String lines[2];

  // Z logo nazwa stacji stoi obok niego, wyśrodkowana w pozostałym miejscu
  const Logo logo = playing.name.empty() ? Logo() : findLogo(playing.url);
  if (logo) canvas.drawJpg(logo.data, logo.size, 12, 8);
  const int left = logo ? 12 + LOGO_PX + 10 : 12, nameW = W - 12 - left, nameX = left + nameW / 2;
  canvas.setFont(&bold);
  canvas.setTextColor(C_TEXT);
  const int n = wrap(playing.name.empty() ? std::string_view("Radio internetowe") : playing.name, nameW, lines);
  for (int i = 0; i < n; ++i, y += 32) canvas.drawString(lines[i], nameX, y);
  if (info.about[0] && n == 1) {
    canvas.setFont(&sans);
    canvas.setTextColor(C_DIM);
    canvas.drawString(fit(info.about, nameW), nameX, y + 2);
  }
  canvas.drawFastHLine(W / 2 - 60, 79, 120, C_SEL);

  uint32_t color;
  if (const char* status = statusText(color)) {
    canvas.setFont(&sans);
    canvas.setTextColor(color);
    canvas.drawString(status, W / 2, 108);
  } else if (info.title[0]) {
    // Zwykle "Wykonawca - Tytuł"
    const std::string_view t(info.title);
    const size_t dash = t.find(" - ");
    canvas.setFont(&bold);
    y = 88;
    if (dash != t.npos && dash > 0 && dash + 3 < t.size()) {
      canvas.setTextColor(C_ACCENT);
      canvas.drawString(fit(t.substr(0, dash), w), W / 2, y);
      y += 32;
      canvas.setTextColor(C_TEXT);
      const int k = wrap(t.substr(dash + 3), w, lines);
      for (int i = 0; i < k; ++i, y += 30) canvas.drawString(lines[i], W / 2, y);
    } else {
      canvas.setTextColor(C_ACCENT);
      const int k = wrap(t, w, lines);
      for (int i = 0; i < k; ++i, y += 32) canvas.drawString(lines[i], W / 2, y + 14);
    }
  }
  pushPart(INFO_Y, INFO_H);
}

// Sinusoida przesuwająca się w prawo, przy końcach wygaszona do linii
static void drawWave(int ch, float amp, float phase) {
  const auto yAt = [&](int x) {
    const float t = (float)x / WAVE_W;
    return METER_H / 2 + (int)lroundf(amp * WAVE_AMP * sinf(PI * t) * sinf(2 * PI * 3 * t - phase));
  };
  for (int x = 0, y = yAt(0); x < WAVE_W; ++x) {
    const int next = yAt(x + 1);
    canvas.drawFastVLine(WAVE_X + x, min(y, next) - 1, abs(next - y) + 3, C_WAVE[ch]);
    y = next;
  }
}

static void drawRssi(bool full) {
  static int shown = 0;
  static uint32_t readAt = 0;
  if (!full && millis() - readAt < RSSI_MS) return;
  readAt = millis();
  const int rssi = wifiRssi();  // 0 = brak połączenia
  if (!full && rssi == shown) return;
  shown = rssi;
  const int x = WAVE_X + WAVE_W, cx = (x + W) / 2;
  tft.fillRect(x, METER_Y, W - x, METER_H, C_BG);
  tft.setFont(&sans);
  tft.setTextDatum(textdatum_t::middle_center);
  tft.setTextColor(C_DIM);
  tft.drawString("Wi-Fi", cx, METER_Y + 20);
  tft.setTextColor(!rssi ? C_ERROR : wifiBars() < 2 ? C_ACCENT : C_TEXT);
  tft.drawString(rssi ? String(rssi) + " dBm" : String("brak"), cx, METER_Y + 44);
}

// Dwie nałożone sinusoidy: amplituda każdej to wartość skuteczna kanału w skali decybelowej
static void drawMeters(bool full) {
  static float amp[2] = {};
  const Levels l = playerLevels();
  if (full) {
    tft.fillRect(0, METER_Y, W, METER_H, C_BG);
    tft.setFont(&sans);
    tft.setTextDatum(textdatum_t::middle_center);
    tft.setTextColor(C_WAVE[0]);
    tft.drawString("L", 18, METER_Y + 20);
    tft.setTextColor(C_WAVE[1]);
    tft.drawString("P", 18, METER_Y + 44);
  }
  drawRssi(full);

  const bool wasFlat = amp[0] == 0 && amp[1] == 0;
  for (int c = 0; c < 2; ++c) {
    const float target = l.rms[c] < 1e-5f ? 0 : constrain(1 + 20 * log10f(l.rms[c]) / WAVE_RANGE_DB, 0.0f, 1.0f);
    amp[c] += (target - amp[c]) * (target > amp[c] ? 0.6f : 0.2f);  // rośnie szybko, opada łagodnie
    if (amp[c] < 0.01f) amp[c] = 0;
  }
  if (!full && wasFlat && amp[0] == 0 && amp[1] == 0) return;  // cisza: linia już narysowana

  const float phase = millis() % 1200 * (2 * PI / 1200);
  canvas.fillRect(WAVE_X, 0, WAVE_W, METER_H, C_BG);
  drawWave(1, amp[1], phase + PI / 3);  // przesunięcie, żeby przy równych poziomach było widać obie
  drawWave(0, amp[0], phase);
  tft.setClipRect(WAVE_X, METER_Y, WAVE_W, METER_H);
  canvas.pushSprite(0, METER_Y);
  tft.clearClipRect();
}

static void drawSearchField() {
  canvas.fillRect(0, 0, W, KEYS_Y, C_BG);
  canvas.fillRect(0, 0, W, FIELD_H, C_TABS);
  canvas.setFont(&bold);
  canvas.setTextDatum(textdatum_t::middle_left);
  canvas.setTextColor(phrase.isEmpty() ? C_DIM : C_TEXT);
  const String text = phrase.isEmpty() ? String("Szukaj stacji") : phrase;
  canvas.drawString(text, 12, FIELD_H / 2);
  if (!phrase.isEmpty()) {
    const int x = 14 + canvas.textWidth(phrase) + (phrase.endsWith(" ") ? 4 : 0);
    canvas.fillRect(x, 8, 2, FIELD_H - 16, C_ACCENT);
    canvas.setFont(&sans);
    canvas.setTextDatum(textdatum_t::middle_right);
    canvas.setTextColor(hits.empty() ? C_ERROR : C_ACCENT);
    canvas.drawString(hits.empty() ? String("brak") : String(hits.size()), W - 12, FIELD_H / 2);
  }
  canvas.setFont(&sans);
  canvas.setTextDatum(textdatum_t::middle_left);
  canvas.setTextColor(C_TEXT);
  for (int i = 0; i < PREVIEW_ROWS && i < (int)hits.size(); ++i)
    canvas.drawString(fit(hits[i].name, W - 24), 12, FIELD_H + 4 + 30 * i + 15);
  pushPart(0, KEYS_Y);
}

static void drawKeys() {
  canvas.fillScreen(C_BG);
  canvas.setFont(&sans);
  canvas.setTextDatum(textdatum_t::middle_center);
  for (int i = 0; i < KEY_COLS * KEY_ROWS; ++i) {
    const int x = i % KEY_COLS * KEY_W, y = i / KEY_COLS * KEY_H, cx = x + KEY_W / 2, cy = y + KEY_H / 2;
    const char k = KEYS[i];
    const bool ok = k == '=';
    canvas.fillRoundRect(x + 2, y + 2, KEY_W - 4, KEY_H - 4, 6, i == keyCursor ? C_SEL : C_TABS);
    if (i == keyCursor) canvas.drawRoundRect(x + 2, y + 2, KEY_W - 4, KEY_H - 4, 6, C_ACCENT);
    canvas.setTextColor(ok ? C_ACCENT : C_TEXT);
    if (k == '<') {
      canvas.fillTriangle(cx - 11, cy, cx - 2, cy - 7, cx - 2, cy + 7, C_TEXT);
      canvas.fillRect(cx - 2, cy - 2, 13, 4, C_TEXT);
    } else if (k == '_') {
      canvas.fillRect(cx - 12, cy + 4, 24, 3, C_TEXT);
      canvas.fillRect(cx - 12, cy - 2, 3, 7, C_TEXT);
      canvas.fillRect(cx + 9, cy - 2, 3, 7, C_TEXT);
    } else if (k == '!') {
      canvas.drawWideLine(cx - 7, cy - 7, cx + 7, cy + 7, 1, C_ERROR);
      canvas.drawWideLine(cx - 7, cy + 7, cx + 7, cy - 7, 1, C_ERROR);
    } else {
      canvas.drawString(ok ? String("OK") : String(k), cx, cy);
    }
  }
  pushPart(KEYS_Y, KEYS_H);
}

static void drawNav() {
  const int active = screen == Screen::Equalizer ? NAV_EQ : screen == Screen::Weather ? NAV_WEATHER : NAV_STREAM;
  canvas.fillRect(0, 0, W, NAV_H, C_TABS);
  canvas.drawFastHLine(0, 0, W, C_SEL);
  canvas.setFont(&sans);
  canvas.setTextDatum(textdatum_t::middle_center);
  for (int i = 0; i < NAV_COUNT; ++i) {
    const int x = i * NAV_W;
    if (i == active) {
      canvas.fillRoundRect(x + 4, 5, NAV_W - 8, NAV_H - 9, 6, C_SEL);
      canvas.fillRect(x + 4, NAV_H - 3, NAV_W - 8, 3, C_ACCENT);
    } else if (i) {
      canvas.drawFastVLine(x, 9, NAV_H - 16, 0x2C3744U);
    }
    canvas.setTextColor(i == NAV_RADIO ? 0x4A5562U : i == active ? C_TEXT : C_DIM);
    canvas.drawString(NAV_LABELS[i], x + NAV_W / 2, NAV_H / 2 + 1);
  }
  pushPart(NAV_Y, NAV_H);
}

static int eqY(int db) { return EQ_TRACK_Y + (EQ_MAX_DB - db) * EQ_TRACK_H / (2 * EQ_MAX_DB); }

static void drawEq() {
  canvas.fillRect(0, 0, W, NAV_Y, C_BG);
  canvas.fillRect(0, 0, W, EQ_HEAD_H, C_TABS);
  canvas.setFont(&bold);
  canvas.setTextDatum(textdatum_t::middle_left);
  canvas.setTextColor(C_TEXT);
  canvas.drawString("Korektor", 12, EQ_HEAD_H / 2);
  canvas.setFont(&sans);
  canvas.setTextDatum(textdatum_t::middle_center);
  canvas.fillRoundRect(EQ_RESET_X, 5, 110, EQ_HEAD_H - 10, 6, C_SEL);
  canvas.setTextColor(C_TEXT);
  canvas.drawString("Płasko", EQ_RESET_X + 55, EQ_HEAD_H / 2);

  for (int db = -EQ_MAX_DB; db <= EQ_MAX_DB; db += EQ_MAX_DB / 2)
    canvas.drawFastHLine(8, eqY(db), W - 16, db ? 0x222B36U : 0x3A4552U);
  for (int i = 0; i < EQ_BANDS; ++i) {
    const int x = i * EQ_COL_W, cx = x + EQ_COL_W / 2, y = eqY(eq[i]), y0 = eqY(0);
    const bool sel = i == eqBand;
    if (sel) canvas.drawRoundRect(x + 4, EQ_HEAD_H + 4, EQ_COL_W - 8, NAV_Y - EQ_HEAD_H - 8, 8, C_SEL);
    canvas.fillRoundRect(cx - 3, EQ_TRACK_Y, 6, EQ_TRACK_H, 3, C_OFF);
    if (eq[i]) canvas.fillRect(cx - 3, min(y, y0), 6, abs(y - y0), C_ACCENT);
    canvas.fillRoundRect(cx - 22, y - 7, 44, 14, 5, sel ? C_ACCENT : C_TEXT);
    canvas.setTextColor(eq[i] ? C_ACCENT : C_DIM);
    canvas.drawString(eq[i] ? String(eq[i] > 0 ? "+" : "") + eq[i] + " dB" : String("0 dB"), cx, EQ_HEAD_H + 22);
    const uint16_t f = EQ_FREQ[i];
    canvas.setTextColor(sel ? C_TEXT : C_DIM);
    canvas.drawString(f >= 1000 ? String(f / 1000) + " kHz" : String(f) + " Hz", cx, NAV_Y - 20);
  }
  pushPart(0, NAV_Y);
}

// ---------------------------------------------------------------- pogoda

enum class Sky : uint8_t { Clear, Partly, Cloudy, Fog, Drizzle, Rain, Snow, Storm };

static Sky skyOf(int code) {  // kody WMO
  if (code <= 1) return Sky::Clear;
  if (code == 2) return Sky::Partly;
  if (code == 3) return Sky::Cloudy;
  if (code == 45 || code == 48) return Sky::Fog;
  if (code >= 51 && code <= 57) return Sky::Drizzle;
  if ((code >= 61 && code <= 67) || (code >= 80 && code <= 82)) return Sky::Rain;
  if ((code >= 71 && code <= 77) || code == 85 || code == 86) return Sky::Snow;
  if (code >= 95) return Sky::Storm;
  return Sky::Cloudy;
}

static const char* skyText(int code) {
  switch (code) {
    case 0: return "Bezchmurnie";
    case 1: return "Przeważnie pogodnie";
    case 2: return "Częściowe zachmurzenie";
    case 3: return "Pochmurno";
    case 45: case 48: return "Mgła";
    case 51: case 53: case 55: return "Mżawka";
    case 56: case 57: return "Marznąca mżawka";
    case 61: case 63: return "Deszcz";
    case 65: return "Ulewny deszcz";
    case 66: case 67: return "Marznący deszcz";
    case 71: case 73: case 75: case 77: return "Śnieg";
    case 80: case 81: case 82: return "Przelotny deszcz";
    case 85: case 86: return "Przelotny śnieg";
    case 95: return "Burza";
    case 96: case 99: return "Burza z gradem";
    default: return "";
  }
}

static constexpr uint32_t C_SUN = 0xFFC83CU, C_CLOUD = 0xC9D2DCU, C_CLOUD_DARK = 0x8A96A3U, C_RAIN = 0x4FA3FFU;

static void drawSun(int cx, int cy, int r) {
  for (int i = 0; i < 8; ++i) {
    const float a = i * PI / 4;
    canvas.drawWideLine(cx + cosf(a) * r * 1.35f, cy + sinf(a) * r * 1.35f, cx + cosf(a) * r * 1.75f,
                        cy + sinf(a) * r * 1.75f, max(1, r / 8), C_SUN);
  }
  canvas.fillCircle(cx, cy, r, C_SUN);
}

static void drawMoon(int cx, int cy, int r) {
  canvas.fillCircle(cx, cy, r, 0xE8E4C9U);
  canvas.fillCircle(cx + r / 2, cy - r / 3, r * 4 / 5, C_BG);
}

static void drawCloud(int cx, int cy, int s, uint32_t color) {  // s: połowa szerokości
  canvas.fillCircle(cx - s / 2, cy + s / 8, s * 3 / 8, color);
  canvas.fillCircle(cx + s / 8, cy - s / 6, s / 2, color);
  canvas.fillCircle(cx + s * 5 / 8, cy + s / 6, s / 3, color);
  canvas.fillRoundRect(cx - s, cy + s / 8, s * 2, s * 3 / 8, s / 6, color);
}

// Ikona pogody wpisana w kwadrat o boku 2·s, środek (cx, cy)
static void drawSky(int code, bool day, int cx, int cy, int s) {
  const Sky sky = skyOf(code);
  const int cloudY = cy - s / 8;
  switch (sky) {
    case Sky::Clear:
      day ? drawSun(cx, cy, s / 2) : drawMoon(cx, cy, s * 3 / 5);
      return;
    case Sky::Partly:
      day ? drawSun(cx - s / 3, cy - s / 3, s / 3) : drawMoon(cx - s / 3, cy - s / 3, s * 2 / 5);
      drawCloud(cx + s / 8, cy + s / 6, s * 3 / 4, C_CLOUD);
      return;
    case Sky::Cloudy:
      drawCloud(cx - s / 5, cy - s / 4, s * 3 / 5, C_CLOUD_DARK);
      drawCloud(cx + s / 8, cy + s / 8, s * 3 / 4, C_CLOUD);
      return;
    case Sky::Fog:
      for (int i = 0; i < 4; ++i)
        canvas.fillRoundRect(cx - s + (i & 1) * s / 4, cy - s / 2 + i * s / 3, s * 7 / 4 - (i & 1) * s / 4,
                             max(2, s / 9), 2, C_CLOUD);
      return;
    default: break;
  }
  drawCloud(cx, cloudY, s * 3 / 4, sky == Sky::Storm ? C_CLOUD_DARK : C_CLOUD);
  const int top = cloudY + s / 2, len = s / 3;
  for (int i = -1; i <= 1; ++i) {
    const int x = cx + i * s / 2;
    if (sky == Sky::Snow) {
      const int y = top + len / 2 + (i & 1) * len / 2;
      for (int k = 0; k < 3; ++k) {
        const float a = k * PI / 3;
        canvas.drawWideLine(x - cosf(a) * len / 3, y - sinf(a) * len / 3, x + cosf(a) * len / 3,
                            y + sinf(a) * len / 3, 1, C_TEXT);
      }
    } else if (sky != Sky::Storm || i) {
      const int l = sky == Sky::Drizzle ? len / 2 : len;
      canvas.drawWideLine(x + len / 4, top + (i & 1) * l / 2, x - len / 4, top + l + (i & 1) * l / 2,
                          max(1, s / 16), C_RAIN);
    }
  }
  if (sky == Sky::Storm) {
    const int x = cx, y = top - s / 8, h = s * 2 / 3;
    canvas.fillTriangle(x + h / 4, y, x - h / 4, y + h / 2, x + h / 10, y + h / 2, C_SUN);
    canvas.fillTriangle(x - h / 10, y + h * 2 / 5, x + h / 4, y + h * 2 / 5, x - h / 6, y + h, C_SUN);
  }
}

static String tempText(float t) { return String((int)lroundf(t)) + "°"; }

static void drawWeather() {
  static const char* const DAYS[7] = {"Nd", "Pn", "Wt", "Śr", "Cz", "Pt", "So"};
  canvas.fillRect(0, 0, W, NAV_Y, C_BG);
  canvas.fillRect(0, 0, W, EQ_HEAD_H, C_TABS);
  canvas.setFont(&bold);
  canvas.setTextDatum(textdatum_t::middle_left);
  canvas.setTextColor(C_TEXT);
  canvas.drawString(weather.city[0] ? fit(weather.city, 280) : String("Pogoda"), 12, EQ_HEAD_H / 2);
  canvas.setFont(&sans);
  canvas.setTextDatum(textdatum_t::middle_right);
  if (weather.error[0]) {
    canvas.setTextColor(C_ERROR);
    canvas.drawString(fit(weather.error, 170), W - 12, EQ_HEAD_H / 2);
  } else if (weather.valid) {
    char hm[16];
    struct tm t;
    localtime_r(&weather.updated, &t);
    strftime(hm, sizeof(hm), "dane z %H:%M", &t);
    canvas.setTextColor(C_DIM);
    canvas.drawString(hm, W - 12, EQ_HEAD_H / 2);
  }
  if (!weather.valid) {
    canvas.setTextDatum(textdatum_t::middle_center);
    canvas.setTextColor(C_DIM);
    canvas.drawString(wifiOnline() ? "Pobieram pogodę…" : "Brak Wi-Fi", W / 2, NAV_Y / 2);
    pushPart(0, NAV_Y);
    return;
  }

  // Teraz: ikona, temperatura, opis; obok szczegóły
  drawSky(weather.code, weather.day, 70, 100, 44);
  canvas.setFont(&fonts::FreeSansBold24pt7b);
  canvas.setTextDatum(textdatum_t::middle_left);
  canvas.setTextColor(C_TEXT);
  const String t = String((int)lroundf(weather.temp));
  canvas.drawString(t, 135, 92);
  const int tx = 135 + canvas.textWidth(t);
  canvas.drawCircle(tx + 8, 76, 5, C_TEXT);
  canvas.drawCircle(tx + 8, 76, 4, C_TEXT);
  canvas.drawString("C", tx + 18, 92);
  canvas.setFont(&sans);
  canvas.setTextColor(C_ACCENT);
  canvas.drawString(fit(skyText(weather.code), 190), 135, 134);

  const int dx = 330;
  const String rows[][2] = {{"Odczuwalna", tempText(weather.feels)},
                            {"Wilgotność", String(weather.humidity) + "%"},
                            {"Wiatr", String((int)lroundf(weather.wind)) + " km/h"},
                            {"Ciśnienie", String((int)lroundf(weather.pressure)) + " hPa"}};
  for (int i = 0; i < 4; ++i) {
    const int y = 60 + i * 26;
    canvas.setTextDatum(textdatum_t::middle_left);
    canvas.setTextColor(C_DIM);
    canvas.drawString(rows[i][0], dx, y);
    canvas.setTextDatum(textdatum_t::middle_right);
    canvas.setTextColor(C_TEXT);
    canvas.drawString(rows[i][1], W - 12, y);
  }

  // Najbliższe dni
  const int top = 162, colW = W / WEATHER_DAYS;
  canvas.drawFastHLine(12, top - 6, W - 24, 0x2C3744U);
  canvas.setTextDatum(textdatum_t::middle_center);
  for (int i = 0; i < WEATHER_DAYS; ++i) {
    const WeatherDay& d = weather.days[i];
    if (d.code < 0) continue;
    const int cx = i * colW + colW / 2;
    canvas.setTextColor(i ? C_TEXT : C_ACCENT);
    canvas.drawString(i ? DAYS[d.wday] : "Dziś", cx, top + 10);
    drawSky(d.code, true, cx, top + 46, 20);
    canvas.setTextColor(C_TEXT);
    canvas.drawString(tempText(d.tmax) + " / " + tempText(d.tmin), cx, top + 84);
    if (d.rain >= 20) {
      canvas.setTextColor(C_RAIN);
      canvas.drawString(String(d.rain) + "%", cx, top + 106);
    }
  }
  pushPart(0, NAV_Y);
}

static void showMessage(const char* title, std::initializer_list<const char*> lines) {
  tft.fillScreen(C_BG);
  tft.setTextDatum(textdatum_t::top_center);
  tft.setFont(&bold);
  tft.setTextColor(C_ACCENT);
  tft.drawString(title, W / 2, 40);
  tft.setFont(&sans);
  tft.setTextColor(C_TEXT);
  int y = 100;
  for (const char* l : lines) {
    tft.drawString(l, W / 2, y);
    y += 32;
  }
}

// ---------------------------------------------------------------- sterowanie

static void showPlaying() {
  screen = Screen::Playing;
  dirtyHeader = dirtyInfo = dirtyMeters = dirtyNav = true;
}

static void showWeather() {
  screen = Screen::Weather;
  dirtyWeather = dirtyNav = true;
  weatherRefresh();
}

static void showEq() {
  screen = Screen::Equalizer;
  dirtyEq = dirtyNav = true;
}

static void setEqGain(int band, int db) {
  band = constrain(band, 0, EQ_BANDS - 1);
  db = constrain(db, -EQ_MAX_DB, EQ_MAX_DB);
  if (band == eqBand && db == eq[band]) return;
  eqBand = band;
  dirtyEq = true;
  if (db == eq[band]) return;
  eq[band] = db;
  playerSetEq(eq);
  eqSaveAt = millis() + 3000;
}

static void showMenu() {
  screen = Screen::Menu;
  lastActivity = millis();
  const auto& list = groups[group].stations;  // zacznij od odtwarzanej stacji
  for (int i = 0; i < (int)list.size(); ++i)
    if (list[i].url == playing.url) {
      cursor[group] = i;
      break;
    }
  dirtyTabs = dirtyList = dirtyPanel = dirtyNav = true;
}

static void play(int index) {
  if (index < 0 || index >= (int)groups[group].stations.size()) return;
  cursor[group] = index;
  playing = groups[group].stations[index];
  playGroup = group;
  String url;
  url.concat(playing.url.data(), playing.url.size());
  playerPlay(url);
  prefs.putString("url", url);
  if (group != resultsGroup) prefs.putUChar("group", group);
  if (muted) playerSetMute(muted = false);
  showPlaying();
}

static void selectGroup(int g) {
  group = g;
  dirtyTabs = dirtyList = true;
}

// Poprzednia (-1) albo następna (+1) stacja z tej samej listy co odtwarzana, z zawijaniem
static void playStep(int d) {
  if (!canStep()) return;
  const auto& list = groups[playGroup].stations;
  const int n = list.size();
  int i = constrain(cursor[playGroup], 0, n - 1);
  for (int k = 0; k < n; ++k)  // lista mogła się zmienić (ulubione), więc szukaj po adresie
    if (list[k].url == playing.url) {
      i = k;
      break;
    }
  selectGroup(playGroup);
  play(((i + d) % n + n) % n);
}

static void setBright(int level) {
  level = constrain(level, 1, BRIGHT_LEVELS);
  brightUntil = millis() + BRIGHT_SHOW_MS;
  dirtyHeader = true;
  if (level == bright) return;
  bright = level;
  tft.setBrightness(BRIGHT_PWM[bright - 1]);
  brightSaveAt = millis() + 3000;
}

static void openSearch() {
  screen = Screen::Search;
  lastActivity = millis();
  phrase = "";
  hits.clear();
  keyCursor = 10;
  dirtyField = dirtyKeys = dirtyNav = true;
}

static void closeSearch() { showMenu(); }

static void toggleFavoriteOf(Station st) {
  if (st.url.empty()) return;
  auto& favorites = groups[FAVORITES].stations;
  if (!toggleFavorite(favorites, st)) Serial.println("Ulubione: pelna lista albo blad zapisu");
  cursor[FAVORITES] = constrain(cursor[FAVORITES], 0, max(0, (int)favorites.size() - 1));
  dirtyHeader = dirtyList = true;
}

static void showResults() {
  if (hits.empty()) return;
  if (resultsGroup < 0) {
    resultsGroup = groups.size();
    groups.push_back({"Wyniki", {}});
    cursor.push_back(0);
  }
  groups[resultsGroup].stations = std::move(hits);
  hits.clear();
  cursor[resultsGroup] = 0;
  selectGroup(resultsGroup);
  closeSearch();
}

static void pressKey(int i) {
  keyCursor = i;
  dirtyKeys = true;
  const char k = KEYS[i];
  if (k == '!') return closeSearch();
  if (k == '=') return showResults();
  if (k == '<') {
    if (phrase.isEmpty()) return;
    phrase.remove(phrase.length() - 1);
  } else if (phrase.length() < 20 && !(k == '_' && phrase.isEmpty())) {
    phrase += k == '_' ? ' ' : k;
  }
  // Wyniki poprzedniego szukania nie są źródłem dla następnego, ale to te same stacje, więc bez powtórzeń
  hits = findStations(groups, phrase.c_str());
  dirtyField = true;
}

// Szybkie kręcenie przeskakuje po kilka stacji, bo listy mają setki pozycji
static void handleStationEncoder() {
  static int32_t last = 0;
  static uint32_t lastStep = 0;
  const int32_t now = encStation.steps();
  int d = now - last;
  if (!d) return;
  last = now;
  lastActivity = millis();
  if (screen == Screen::Equalizer) return setEqGain(eqBand, eq[eqBand] + d);
  if (screen == Screen::Playing) {  // pierwszy ruch tylko otwiera listę
    showMenu();
    return;
  }
  if (screen == Screen::Search) {
    const int keys = KEY_COLS * KEY_ROWS;
    keyCursor = ((keyCursor + d) % keys + keys) % keys;
    dirtyKeys = true;
    return;
  }
  const uint32_t gap = (millis() - lastStep) / abs(d);
  lastStep = millis();
  if (gap < 25) d *= 10;
  else if (gap < 45) d *= 4;
  const int n = groups[group].stations.size();
  if (!n) return;
  const int c = cursor[group] + d;
  // Pojedynczy krok zawija listę, szybki przeskok zatrzymuje się na końcu
  cursor[group] = abs(d) == 1 ? (c + n) % n : constrain(c, 0, n - 1);
  dirtyList = true;
}

static void handleVolumeEncoder() {
  static int32_t last = 0;
  const int32_t now = encVolume.steps();
  if (now == last) return;
  if (brightUntil && screen == Screen::Playing) {
    setBright(bright + (int)(now - last));
    last = now;
    return;
  }
  volume = constrain(volume + (int)(now - last), 0, (int)VOLUME_MAX);
  last = now;
  if (muted) playerSetMute(muted = false);
  playerSetVolume(volume);
  saveAt = millis() + 3000;
  volumeUntil = millis() + VOLUME_SHOW_MS;
  dirtyPanel = dirtyHeader = true;
}

// Krótkie wciśnięcie działa przy puszczeniu, przytrzymanie po LONG_PRESS_MS
enum class Press : uint8_t { None, Short, Long };
struct PressDetector {
  Button& button;
  uint32_t downAt = 0;  // 0 = puszczony albo przytrzymanie już zgłoszone
  Press update() {
    const bool changed = button.update();
    if (changed && button.down()) {
      downAt = millis() | 1;
    } else if (changed && downAt) {
      downAt = 0;
      return Press::Short;
    } else if (downAt && millis() - downAt > LONG_PRESS_MS) {
      downAt = 0;
      return Press::Long;
    }
    return Press::None;
  }
};

static void handleButtons() {
  static PressDetector enc1{btnMute}, enc2{btnPlay};
  const Press p1 = enc1.update(), p2 = enc2.update();
  const bool mode = btnMode.update() && btnMode.down();
  if (p1 != Press::None || p2 != Press::None || mode) lastActivity = millis();

  if (p1 == Press::Short) {
    playerSetMute(muted = !muted);
    dirtyPanel = dirtyHeader = true;
  } else if (p1 == Press::Long && screen == Screen::Playing) {
    toggleFavoriteOf(playing);
  } else if (p1 == Press::Long && screen == Screen::Menu && !groups[group].stations.empty()) {
    toggleFavoriteOf(groups[group].stations[cursor[group]]);
  }

  if (p2 == Press::Short && screen == Screen::Menu) play(cursor[group]);
  else if (p2 == Press::Short && screen == Screen::Search) pressKey(keyCursor);
  else if (p2 == Press::Short && screen == Screen::Equalizer) setEqGain((eqBand + 1) % EQ_BANDS, eq[(eqBand + 1) % EQ_BANDS]);
  else if (p2 == Press::Long && (screen == Screen::Playing || screen == Screen::Menu)) openSearch();

  if (mode && screen == Screen::Search) closeSearch();
  else if (mode && screen == Screen::Menu) selectGroup((group + 1) % groups.size());
  else if (mode) showMenu();
}

static void setupTouch(bool calibrate);

static void redrawAll() {
  dirtyTabs = dirtyList = dirtyPanel = dirtyHeader = dirtyInfo = dirtyMeters = true;
  dirtyField = dirtyKeys = dirtyEq = dirtyNav = dirtyWeather = true;
}

static void pressNav(int i) {
  switch (i) {
    case NAV_STREAM:  // z listy z powrotem do ekranu głównego, z każdego innego na listę
      if (screen == Screen::Menu) showPlaying();
      else showMenu();
      break;
    case NAV_RADIO: break;  // jeszcze nieaktywny
    case NAV_EQ: showEq(); break;
    case NAV_WEATHER: showWeather(); break;
    case NAV_CALIB:
      setupTouch(true);
      redrawAll();
      break;
  }
}

static void handleTouch() {
  static bool down = false, sliding = false;
  static uint32_t lastSeen = 0;
  int x, y;
  if (!tft.getTouch(&x, &y)) {
    if (millis() - lastSeen > 80) down = false;
    return;
  }
  lastSeen = millis();
  x = constrain(x, 0, W - 1);
  y = constrain(y, 0, H - 1);
  const bool onLevel = screen == Screen::Playing && brightUntil && y < INFO_Y + 10 && x >= LEVEL_X - 10 && x <= LEVEL_X + LEVEL_W + 10;
  if (!down) sliding = (screen == Screen::Equalizer && y > EQ_HEAD_H && y < NAV_Y) || onLevel;
  if (sliding && screen == Screen::Playing) {  // pasek jasności idzie za palcem
    down = true;
    return setBright(1 + (x - LEVEL_X) * BRIGHT_LEVELS / (LEVEL_W + 1));
  }
  if (sliding) {  // suwaki korektora idą za palcem
    down = true;
    const int db = EQ_MAX_DB - lroundf((y - EQ_TRACK_Y) * 2.0f * EQ_MAX_DB / EQ_TRACK_H);
    return setEqGain(x / EQ_COL_W, db);
  }
  if (down) return;
  down = true;
  lastActivity = millis();
  if (y >= NAV_Y) {
    pressNav(x / NAV_W);
  } else if (screen == Screen::Equalizer) {
    if (x >= EQ_RESET_X) {
      for (int i = 0; i < EQ_BANDS; ++i) setEqGain(i, 0);
      eqBand = 0;
    }
  } else if (screen == Screen::Playing) {
    if (y < 45 && x > W - 90) {
      toggleFavoriteOf(playing);
    } else if (y < 45 && abs(x - SUN_X) < 24) {
      if (brightUntil) brightUntil = 0, dirtyHeader = true;
      else setBright(bright);
    } else if (y >= INFO_Y + ARROW_Y - 16 && y < METER_Y) {
      if (x < ARROW_W + 24) playStep(-1);
      else if (x >= W - ARROW_W - 24) playStep(1);
    }
  } else if (screen == Screen::Search) {
    if (y >= KEYS_Y) pressKey(min((y - KEYS_Y) / KEY_H, KEY_ROWS - 1) * KEY_COLS + x / KEY_W);
    else if (y > FIELD_H) showResults();
  } else if (y < TABS_H && x >= TAB_AREA) {
    openSearch();
  } else if (y < TABS_H) {
    for (int i = 0; i < (int)tabEnd.size(); ++i)
      if (x < tabEnd[i]) {
        selectGroup(i);
        break;
      }
  } else if (y < PANEL_Y) {
    const int i = firstRow() + (y - TABS_H) / ROW_H;
    play(i);
  }
}

static void restoreStation() {
  if (!prefs.isKey("url")) return;
  const String url = prefs.getString("url");
  const int saved = prefs.getUChar("group", 0);
  for (int k = 0; k < (int)groups.size(); ++k) {  // najpierw zapisana grupa, potem pozostałe
    const int g = (saved + k) % groups.size();
    for (int i = 0; i < (int)groups[g].stations.size(); ++i)
      if (groups[g].stations[i].url == url.c_str()) {
        selectGroup(g);
        play(i);
        return;
      }
  }
}

// Kalibracja leży w pamięci płytki. Bez niej dotyk jest wyłączony, reszta działa.
static void setupTouch(bool calibrate) {
  uint16_t cal[8];
  Preferences p;
  if (!p.begin("touch")) return;
  if (calibrate) {
    showMessage("Kalibracja dotyku", {"Dotykaj rysikiem znaczników w rogach"});
    delay(300);  // po dotknięciu przycisku "Kalibracja" rysik musi się najpierw unieść
    tft.calibrateTouch(cal, C_ACCENT, C_BG, 30);
    p.putBytes("cal", cal, sizeof(cal));
    touchReady = true;
  } else if (p.isKey("cal") && p.getBytes("cal", cal, sizeof(cal)) == sizeof(cal)) {
    tft.setTouchCalibrate(cal);
    touchReady = true;
  }
  p.end();
  Serial.printf("Dotyk: %s\n", touchReady ? "kalibracja wczytana" : "brak kalibracji, przytrzymaj ENC1 przy starcie");
}

void setup() {
  Serial.begin(115200);
  // Dotyk odłączony od wspólnej magistrali, zanim ruszy TFT
  pinMode(TOUCH_CS, OUTPUT);
  digitalWrite(TOUCH_CS, HIGH);
  tft.init();
  tft.setRotation(3);
  tft.setBrightness(255);

  sansData.set(SANS_VLW, SANS_VLW_END - SANS_VLW);
  boldData.set(BOLD_VLW, BOLD_VLW_END - BOLD_VLW);
  canvas.setPsram(true);
  canvas.setColorDepth(16);
  const bool ok = sans.loadFont(&sansData) && bold.loadFont(&boldData) && canvas.createSprite(W, NAV_Y);

  groups = loadStations();
  const bool haveStations = !groups.empty();
  groups.insert(groups.begin(), {"Ulubione", loadFavorites(groups)});
  cursor.assign(groups.size(), 0);
  Serial.printf("\nEkran i czcionki: %d, wolne PSRAM %lu kB\n", ok, (unsigned long)(ESP.getFreePsram() >> 10));
  for (const auto& g : groups) Serial.printf("%.*s: %u stacji\n", (int)g.name.size(), g.name.data(), g.stations.size());
  if (!ok || !haveStations) {
    showMessage("Błąd", {!haveStations ? "Brak stacji w config/stations.txt" : "Za mało pamięci"});
    for (;;) delay(1000);
  }

  encVolume.begin();
  encStation.begin();
  for (Button* b : {&btnMute, &btnPlay, &btnMode}) b->begin();
  delay(50);
  for (const uint32_t t = millis(); millis() - t < 40; delay(5)) {
    btnMute.update();
    btnPlay.update();
  }
  setupTouch(btnMute.down());
  wifiConnect(btnPlay.down(), showMessage);
  while (btnPlay.down()) {
    btnPlay.update();
    delay(5);
  }

  configTzTime(TIMEZONE, "pool.ntp.org", "time.google.com");  // zegar: synchronizacja w tle
  weatherBegin();
  prefs.begin("radio");
  volume = min<int>(prefs.getUChar("volume", 8), VOLUME_MAX);
  bright = constrain((int)prefs.getUChar("bright", BRIGHT_LEVELS), 1, BRIGHT_LEVELS);
  tft.setBrightness(BRIGHT_PWM[bright - 1]);
  if (prefs.getBytes("eq", eq, sizeof(eq)) == sizeof(eq)) {
    for (auto& g : eq) g = constrain(g, -EQ_MAX_DB, EQ_MAX_DB);
  } else {
    memset(eq, 0, sizeof(eq));
  }
  playerSetEq(eq);
  playerBegin(volume);
  selectGroup(groups[FAVORITES].stations.empty() ? 1 : FAVORITES);
  restoreStation();
  showPlaying();
}

void loop() {
  handleStationEncoder();
  handleVolumeEncoder();
  handleButtons();
  if (touchReady) handleTouch();
  if (playerGetInfo(info)) dirtyPanel = dirtyInfo = dirtyHeader = true;
  if (weatherGet(weather)) dirtyWeather = true;
  static int shownMinute = -1;
  struct tm now;
  if (getLocalTime(&now, 0) && now.tm_min != shownMinute) {
    shownMinute = now.tm_min;
    dirtyHeader = true;
  }

  if (wifiPoll()) playerReconnect();
  if (playerStalledMs() > 4000) wifiCheck();
  static uint32_t wifiShownAt = 0;
  static bool online = true;
  if (online != wifiOnline() || millis() - wifiShownAt > 5000) {
    wifiShownAt = millis();
    dirtyTabs = dirtyHeader = true;
    if (online != wifiOnline()) {
      online = !online;
      dirtyPanel = dirtyInfo = true;
    }
  }
  if (volumeUntil && (int32_t)(millis() - volumeUntil) >= 0) {
    volumeUntil = 0;
    dirtyHeader = true;
  }
  if (saveAt && (int32_t)(millis() - saveAt) >= 0) {
    saveAt = 0;
    prefs.putUChar("volume", volume);
  }
  if (brightUntil && (int32_t)(millis() - brightUntil) >= 0) {
    brightUntil = 0;
    dirtyHeader = true;
  }
  if (brightSaveAt && (int32_t)(millis() - brightSaveAt) >= 0) {
    brightSaveAt = 0;
    prefs.putUChar("bright", bright);
  }
  if (eqSaveAt && (int32_t)(millis() - eqSaveAt) >= 0) {
    eqSaveAt = 0;
    prefs.putBytes("eq", eq, sizeof(eq));
  }
  const uint32_t idle = millis() - lastActivity;
  if ((screen == Screen::Menu && idle > MENU_TIMEOUT_MS) || (screen == Screen::Search && idle > SEARCH_TIMEOUT_MS)) showPlaying();

  if (screen == Screen::Weather) {
    if (dirtyWeather) drawWeather();
    dirtyWeather = false;
  } else if (screen == Screen::Equalizer) {
    if (dirtyEq) drawEq();
    dirtyEq = false;
  } else if (screen == Screen::Search) {
    if (dirtyField) drawSearchField();
    if (dirtyKeys) drawKeys();
    dirtyField = dirtyKeys = false;
  } else if (screen == Screen::Menu) {
    if (dirtyList) drawList();
    if (dirtyTabs) drawTabs();
    if (dirtyPanel) drawPanel();
    dirtyList = dirtyTabs = dirtyPanel = false;
  } else {
    static uint32_t metersAt = 0;
    if (dirtyInfo) drawInfo();
    if (dirtyHeader) drawHeader();
    if (dirtyMeters || millis() - metersAt >= WAVE_FRAME_MS) {
      metersAt = millis();
      drawMeters(dirtyMeters);
    }
    dirtyInfo = dirtyHeader = dirtyMeters = false;
  }
  if (dirtyNav) drawNav();
  dirtyNav = false;
  delay(5);
}
