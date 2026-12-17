#include "player.h"
#include <Audio.h>
#include <WiFi.h>
#include <mutex>
#include "pins.h"

// Biblioteka zaczyna grać, gdy ma jedną ramkę, a radio nadaje w tempie odtwarzania, więc bufor zostałby
// prawie pusty i każde opóźnienie sieci byłoby słychać. Dlatego wstrzymujemy wyjście, aż zbierze się zapas.
static constexpr uint32_t PREBUFFER_MS = 4000;      // zapas przy starcie stacji
static constexpr uint32_t PREBUFFER_STEP_MS = 2000; // o tyle rośnie po każdym zacięciu
static constexpr uint32_t PREBUFFER_MAX_MS = 8000;  // biblioteka uznaje strumień za zerwany po 10 s
static constexpr uint32_t STALL_MS = 8000;          // tyle ciszy ze stacji przy kończącym się zapasie = łącz od nowa
static constexpr UBaseType_t PLAYER_PRIORITY = 5, DECODER_PRIORITY = 10;  // ekran (loop) ma 1

static constexpr uint32_t SSL_HANDSHAKE_S = 10;  // domyślnie 120 s: przy słabym Wi-Fi odtwarzacz wisiał 2 minuty

// Biblioteka nie udostępnia swojego klienta HTTPS, a trzeba mu skrócić czas uzgadniania szyfrowania.
// Jawna konkretyzacja szablonu może legalnie odwołać się do prywatnego pola.
NetworkClientSecure& secureClientOf(Audio& a);
template <NetworkClientSecure Audio::*Member>
struct SecureClientAccess {
  friend NetworkClientSecure& secureClientOf(Audio& a) { return a.*Member; }
};
template struct SecureClientAccess<&Audio::clientsecure>;

static TaskHandle_t playerHandle = nullptr;
static volatile bool hold = false;       // wyjście wstrzymane
static volatile bool discard = false;    // zmiana stacji: resztę starej wyciszyć
static volatile uint32_t heldSince = 0;  // dekoder czeka od tej chwili, 0 = nie czeka
static volatile bool inHook = false;     // dekoder jest w playerBeforeOutput, w połowie wysyłania porcji
static volatile uint32_t lastChunk = 0;  // ostatnia porcja wysłana do I2S
static volatile uint32_t bufferMs = 0, stalledMs = 0;

static portMUX_TYPE levelLock = portMUX_INITIALIZER_UNLOCKED;
static float levelSum[2] = {}, levelPeak[2] = {};
static uint32_t levelCount = 0;

static void measure(const int32_t* samples, int count) {
  float sum[2] = {}, peak[2] = {};
  for (int i = 0; i < count; ++i) {
    const float v = samples[i] * (1.0f / 2147483648.0f), a = fabsf(v);
    sum[i & 1] += v * v;
    if (a > peak[i & 1]) peak[i & 1] = a;
  }
  portENTER_CRITICAL(&levelLock);
  for (int c = 0; c < 2; ++c) {
    levelSum[c] += sum[c];
    levelPeak[c] = max(levelPeak[c], peak[c]);
  }
  levelCount += count / 2;
  portEXIT_CRITICAL(&levelLock);
}

Levels playerLevels() {
  float sum[2], peak[2];
  portENTER_CRITICAL(&levelLock);
  const uint32_t n = levelCount;
  for (int c = 0; c < 2; ++c) {
    sum[c] = levelSum[c];
    peak[c] = levelPeak[c];
    levelSum[c] = levelPeak[c] = 0;
  }
  levelCount = 0;
  portEXIT_CRITICAL(&levelLock);
  Levels l{};
  for (int c = 0; c < 2 && n; ++c) {
    l.rms[c] = sqrtf(sum[c] / n);
    l.peak[c] = peak[c];
  }
  return l;
}

// ---------------------------------------------------------------- korektor

struct Biquad {  // filtr 2. rzędu, postać transponowana II; stan osobno dla każdego kanału
  float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
  float z1[2] = {}, z2[2] = {};
  float run(float x, int c) {
    const float y = b0 * x + z1[c];
    z1[c] = b1 * x - a1 * y + z2[c];
    z2[c] = b2 * x - a2 * y;
    return y;
  }
};

static portMUX_TYPE eqLock = portMUX_INITIALIZER_UNLOCKED;
static int8_t eqGains[EQ_BANDS] = {};
static volatile uint32_t eqVersion = 0;
static volatile uint32_t outputRate = 0;  // Hz, częstotliwość próbek idących do I2S; ustawia zadanie odtwarzacza

// Wzory z "Audio EQ Cookbook" (R. Bristow-Johnson)
static void designBand(Biquad& f, int band, float gainDb, float rate) {
  const float freq = min<float>(EQ_FREQ[band], rate * 0.45f);  // przy 22 kHz pasmo 12 kHz byłoby ponad Nyquistem
  const float A = powf(10, gainDb / 40), w = 2 * PI * freq / rate, cw = cosf(w), sw = sinf(w);
  float b0, b1, b2, a0, a1, a2;
  if (band == 0 || band == EQ_BANDS - 1) {
    const float sa = sqrtf(A) * sw * sqrtf(2);  // 2·√A·alfa, nachylenie S = 1
    const float s = band == 0 ? 1 : -1;         // półka dolna albo górna
    b0 = A * ((A + 1) - s * (A - 1) * cw + sa);
    b1 = s * 2 * A * ((A - 1) - s * (A + 1) * cw);
    b2 = A * ((A + 1) - s * (A - 1) * cw - sa);
    a0 = (A + 1) + s * (A - 1) * cw + sa;
    a1 = -s * 2 * ((A - 1) + s * (A + 1) * cw);
    a2 = (A + 1) + s * (A - 1) * cw - sa;
  } else {
    const float alpha = sw / (2 * 0.7f);  // Q = 0,7: około dwie oktawy, tyle dzieli sąsiednie pasma
    b0 = 1 + alpha * A;
    b1 = a1 = -2 * cw;
    b2 = 1 - alpha * A;
    a0 = 1 + alpha / A;
    a2 = 1 - alpha / A;
  }
  f.b0 = b0 / a0;
  f.b1 = b1 / a0;
  f.b2 = b2 / a0;
  f.a1 = a1 / a0;
  f.a2 = a2 / a0;
}

void playerSetEq(const int8_t (&gains)[EQ_BANDS]) {
  portENTER_CRITICAL(&eqLock);
  memcpy(eqGains, gains, sizeof(eqGains));
  eqVersion = eqVersion + 1;
  portEXIT_CRITICAL(&eqLock);
}

// W zadaniu dekodera. Przy podbiciu całość jest ściszana o największe podbicie, żeby nie przesterować.
static void equalize(int32_t* samples, int count) {
  static Biquad bands[EQ_BANDS];
  static uint32_t version = UINT32_MAX, rate = 0;
  static bool active = false;
  static float preamp = 1;
  if (version != eqVersion || rate != outputRate) {
    int8_t g[EQ_BANDS];
    portENTER_CRITICAL(&eqLock);
    memcpy(g, eqGains, sizeof(g));
    version = eqVersion;
    portEXIT_CRITICAL(&eqLock);
    if (rate != outputRate) {
      rate = outputRate;
      for (auto& b : bands) b = Biquad();
    }
    int top = 0;
    active = false;
    for (int i = 0; i < EQ_BANDS; ++i) {
      active |= g[i] != 0;
      top = max<int>(top, g[i]);
      if (rate) designBand(bands[i], i, g[i], rate);
    }
    active = active && rate;
    preamp = powf(10, -top / 20.0f);
  }
  if (!active) return;
  constexpr float IN = 1.0f / 2147483648.0f, OUT = 2147483520.0f;  // największy float poniżej 2^31
  for (int i = 0; i < count; ++i) {
    float x = samples[i] * IN * preamp;
    for (auto& b : bands) x = b.run(x, i & 1);
    samples[i] = (int32_t)(constrain(x, -1.0f, 1.0f) * OUT);
  }
}

// W zadaniu dekodera, przed wysłaniem każdej porcji do I2S (przez audio_hook.cpp)
void playerBeforeOutput(int32_t* samples, int16_t count) {
  if (xTaskGetCurrentTaskHandle() != playerHandle) {
    inHook = true;
    while (hold) {
      if (!heldSince) heldSince = max<uint32_t>(millis(), 1);
      vTaskDelay(pdMS_TO_TICKS(5));
    }
  }
  if (discard) memset(samples, 0, count * sizeof(int32_t));
  else equalize(samples, count);
  measure(samples, count);
  lastChunk = millis();
  inHook = false;
}

static std::mutex lock;  // chroni wszystko poniżej
static PlayerInfo info;
static bool infoChanged = true;
static String wantedUrl;
static bool urlChanged = false;
static uint8_t wantedVolume = 0;
static bool wantedMute = false;

static void setState(PlayState s) {
  std::lock_guard<std::mutex> g(lock);
  if (info.state == s) return;
  info.state = s;
  infoChanged = true;
}

static void clearStreamInfo() {
  std::lock_guard<std::mutex> g(lock);
  info.title[0] = info.about[0] = info.codec[0] = 0;
  info.bitrate = info.sampleRate = 0;
  infoChanged = true;
}

static void onAudioEvent(Audio::msg_t m) {
  if (!m.msg) return;
  if (m.e == Audio::evt_streamtitle) {
    std::lock_guard<std::mutex> g(lock);
    const char* t = m.msg;
    if (!strncmp(t, "\xEF\xBB\xBF", 3)) t += 3;  // znacznik BOM na początku tytułu
    strlcpy(info.title, t, sizeof(info.title));
    infoChanged = true;
  }
  // Opis ma pierwszeństwo przed gatunkiem, niezależnie od kolejności nagłówków
  static bool haveDescription = false;
  if (m.e == Audio::evt_icydescription || m.e == Audio::evt_genre) {
    const bool description = m.e == Audio::evt_icydescription;
    std::lock_guard<std::mutex> g(lock);
    if (!info.about[0]) haveDescription = false;
    if (strlen(m.msg) > 2 && strncmp(m.msg, "Unspecified", 11) && strncmp(m.msg, "http", 4) && (description || !haveDescription)) {
      strlcpy(info.about, m.msg, sizeof(info.about));
      haveDescription = description;
      infoChanged = true;
    }
  }
  if (m.e == Audio::evt_streamtitle || m.e == Audio::evt_name || m.e == Audio::evt_bitrate || m.e == Audio::evt_log ||
      (m.e == Audio::evt_info && strcasestr(m.msg, "stream")))  // "slow stream", "Stream lost -> reconnect"
    Serial.printf("audio %s: %s\n", m.s ? m.s : "", m.msg);
}

static void playerTask(void*) {
  Audio::audio_info_callback = onAudioEvent;
  static Audio audio;
  audio.setPinout(I2S_BCK, I2S_LCK, I2S_DIN);
  audio.setVolumeSteps(VOLUME_MAX);
  audio.setVolume(0);
  audio.setConnectionTimeout(5000, 8000);
  secureClientOf(audio).setHandshakeTimeout(SSL_HANDSHAKE_S);  // pamiętany między połączeniami
  if (TaskHandle_t decoder = xTaskGetHandle("PeriodicTask")) vTaskPrioritySet(decoder, DECODER_PRIORITY);
  else Serial.println("Nie znaleziono zadania dekodera");

  String url;
  int volume = -1;
  bool mute = false;
  uint32_t retryAt = 0, retryDelay = 0, playingSince = 0, lastPoll = 0, prebuffer = PREBUFFER_MS;
  uint32_t filledBefore = 0, dataAt = 0;  // wykrywanie zastoju: dekoder bufor tylko opróżnia

  for (;;) {
    bool connect = false;
    int newVolume;
    bool newMute;
    {
      std::lock_guard<std::mutex> g(lock);
      if (urlChanged) {
        urlChanged = false;
        url = wantedUrl;
        connect = true;
        retryDelay = 2000;
        prebuffer = PREBUFFER_MS;
      }
      newVolume = wantedVolume;
      newMute = wantedMute;
    }
    if (newVolume != volume) audio.setVolume(volume = newVolume);
    if (newMute != mute) audio.setMute(mute = newMute);

    if (!connect && retryAt && (int32_t)(millis() - retryAt) >= 0) connect = true;
    if (connect && WiFi.status() != WL_CONNECTED) {
      setState(PlayState::Retrying);
      retryAt = millis() + 1000;
      connect = false;
    }
    if (connect) {
      retryAt = 0;
      playingSince = 0;
      clearStreamInfo();
      setState(PlayState::Connecting);
      discard = true;  // stopSong() czeka na dekoder, więc nie może on stać wstrzymany
      hold = false;
      // stopSong() czyści bufor próbek bez czekania na dekoder. Gdyby ten był w połowie porcji, po powrocie
      // zdejmowałby z pustego bufora ("RingBuffer_Log: bytesRead(512) > bufferFilled(0)")
      for (uint32_t t = millis(); inHook && millis() - t < 100;) vTaskDelay(1);
      vTaskDelay(pdMS_TO_TICKS(20));  // zapis porcji do I2S trwa do 10 ms
      audio.stopSong();
      heldSince = 0;
      hold = true;
      discard = false;
      filledBefore = 0;
      dataAt = millis();
      Serial.printf("Lacze: %s\n", url.c_str());
      const bool ok = audio.connecttohost(url.c_str());
      if (!ok) {
        setState(PlayState::Retrying);
        retryAt = millis() + retryDelay;
        retryDelay = min<uint32_t>(retryDelay * 2, 30000);
      }
      lastPoll = millis();
    }

    audio.loop();
    outputRate = audio.getSampleRate();

    // Na początku strumienia przepływność bywa nieznana; FLAC ma jej wielokrotnie więcej niż MP3 i AAC
    uint32_t bitrate = audio.getBitRate();
    if (!bitrate) bitrate = strcmp(audio.getCodecname(), "FLAC") ? 128000 : 1100000;
    const uint32_t filled = audio.inBufferFilled();
    bufferMs = (uint64_t)filled * 8000 / bitrate;
    if (filled > filledBefore || audio.inBufferFree() < 65536 || !audio.isRunning() || retryAt) dataAt = millis();
    filledBefore = filled;
    const uint32_t silent = millis() - dataAt;
    stalledMs = silent > 1000 ? silent : 0;
    if (silent > STALL_MS && bufferMs < 1500 && WiFi.status() == WL_CONNECTED) {
      Serial.printf("[%lu] Stacja milczy od %lu ms, lacze od nowa\n", millis(), (unsigned long)silent);
      dataAt = millis();
      retryAt = max<uint32_t>(millis(), 1);
    }
    if (hold && heldSince) {
      const uint32_t waited = millis() - heldSince;
      if (bufferMs >= prebuffer || audio.inBufferFree() < 65536 || waited >= PREBUFFER_MAX_MS) {
        Serial.printf("Bufor: %lu ms po %lu ms czekania\n", (unsigned long)bufferMs, (unsigned long)waited);
        lastChunk = millis();
        heldSince = 0;
        hold = false;
      }
    } else if (!hold && audio.isRunning() && millis() - lastChunk > 150) {  // bufory I2S już puste
      prebuffer = min(prebuffer + PREBUFFER_STEP_MS, PREBUFFER_MAX_MS);
      Serial.printf("[%lu] Bufor pusty, zbieram %lu ms, RSSI %d dBm\n", millis(), (unsigned long)prebuffer, WiFi.RSSI());
      lastChunk = millis();
      hold = true;
    }

    if (!url.isEmpty() && !retryAt && millis() - lastPoll > 500) {
      lastPoll = millis();
      if (audio.isRunning()) {
        const uint32_t rate = audio.getBitRate();
        if (hold && heldSince) setState(PlayState::Buffering);
        if (!hold && rate && audio.getSampleRate()) {
          if (!playingSince) playingSince = millis();
          if (millis() - playingSince > 20000) retryDelay = 2000;
          std::lock_guard<std::mutex> g(lock);
          const char* codec = audio.getCodecname();
          if (info.state != PlayState::Playing || info.bitrate / 1000 != rate / 1000 || strcmp(info.codec, codec)) {
            info.state = PlayState::Playing;
            info.bitrate = rate;
            info.sampleRate = audio.getSampleRate();
            strlcpy(info.codec, codec, sizeof(info.codec));
            infoChanged = true;
          }
        }
      } else {  // strumień się urwał
        Serial.println("Strumien przerwany, ponawiam");
        setState(PlayState::Retrying);
        retryAt = millis() + retryDelay;
        retryDelay = min<uint32_t>(retryDelay * 2, 30000);
      }
    }
    vTaskDelay(1);
  }
}

void playerBegin(uint8_t volume) {
  wantedVolume = volume;
  xTaskCreatePinnedToCore(playerTask, "player", 12288, nullptr, PLAYER_PRIORITY, &playerHandle, 1);
}

void playerPlay(const String& url) {
  std::lock_guard<std::mutex> g(lock);
  wantedUrl = url;
  urlChanged = true;
}

void playerReconnect() {
  std::lock_guard<std::mutex> g(lock);
  urlChanged = !wantedUrl.isEmpty();
}

void playerSetVolume(uint8_t volume) {
  std::lock_guard<std::mutex> g(lock);
  wantedVolume = min(volume, VOLUME_MAX);
}


uint32_t playerStalledMs() { return stalledMs; }


void playerSetMute(bool mute) {
  std::lock_guard<std::mutex> g(lock);
  wantedMute = mute;
}

bool playerGetInfo(PlayerInfo& out) {
  std::lock_guard<std::mutex> g(lock);
  if (!infoChanged) return false;
  infoChanged = false;
  out = info;
  return true;
}
