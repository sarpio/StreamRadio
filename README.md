# Radio internetowe ESP32-S3

Radio internetowe na ESP32-S3 z ekranem dotykowym 480×320, dwoma enkoderami i przetwornikiem PCM5102.
Gra ponad 1600 stacji (MP3, AAC, OGG, FLAC) w zakładkach Polskie, Chillout i Ambient.
Pokazuje logo stacji, odtwarzany utwór, wskaźniki poziomu L/P, zegar i pogodę.

## Funkcje

- **Stream**: lista stacji w zakładkach, alfabetycznie, z kanałami jednej stacji obok siebie (RMF FM, RMF Classic…).
  Wyszukiwarka po nazwie (lupa albo przytrzymanie ENC2) i własna lista ulubionych.
- **Ekran główny**: logo i nazwa stacji, wykonawca i tytuł, parametry strumienia, zegar, poziom sygnału Wi-Fi
  (kreski i dBm), poziom kanałów L/P jako dwie nałożone niebieskie sinusoidy. Przyciski ◀ ▶ przełączają na poprzednią i następną stację z tej samej listy.
- **Jasność ekranu**: 10 poziomów, ustawiana ikoną słońca w nagłówku, zapamiętywana w płytce.
- **Equalizer**: korektor 5-pasmowy (60 Hz, 250 Hz, 1 kHz, 4 kHz, 12 kHz, ±12 dB), zapamiętywany w płytce.
- **Pogoda**: warunki teraz i prognoza na 5 dni z Open-Meteo, odświeżana co 15 minut.
- **Kalibracja**: kalibracja dotyku.
- **Radio**: przycisk na razie nieaktywny, miejsce na tuner FM RDA5807M.
- Zegar w strefie czasu polskiego (CET/CEST, ze zmianą czasu), z serwerów NTP.
- Po zaniku Wi-Fi albo przerwie w strumieniu radio samo łączy się ponownie i znów zbiera zapas muzyki.
- Ostatnia stacja, głośność, jasność, ulubione i ustawienia korektora zostają po wyłączeniu.

## Sprzęt

| Element | Model |
|---|---|
| Płytka | ESP32S3 DEV KIT N16R8 (16 MB flash, 8 MB PSRAM) |
| Ekran | TFT 3,5" 480×320, sterownik ST7796, dotyk XPT2046, SPI |
| Dźwięk | moduł DAC PCM5102 (I2S) |
| Sterowanie | 2 enkodery z przyciskiem, przycisk MODE |
| Tuner FM | RDA5807M (podłączony, jeszcze nieobsługiwany) |

### Połączenia

![Schemat połączeń](docs/schemat.svg)

Wszystkie numery pinów są w [include/pins.h](include/pins.h), to jedyne miejsce, w którym występują.
Rysunek tworzy skrypt [tools/make_wiring.py](tools/make_wiring.py). Po zmianie połączeń popraw `pins.h`
i listy pinów w skrypcie, a potem uruchom `python3 tools/make_wiring.py`.

| Urządzenie | Sygnał → GPIO |
|---|---|
| TFT | RESET 9, CS 10, SDI/MOSI 11, SCK 12, SDO/MISO 13, DC 14, LED 21 |
| Dotyk | T_CS 47; T_CLK, T_DIN, T_DO wspólne z SCK, MOSI, MISO ekranu; T_IRQ niepodłączony |
| ENC1 (głośność) | S1 8, S2 18, KEY 17 |
| ENC2 (stacje) | S1 39, S2 40, KEY 41 |
| MODE | 42 (do GND) |
| PCM5102 | BCK 5, DIN 6, LCK 7; SCK do GND; zworki: FLT=L, DEMP=L, XSMT=H, FMT=L |
| RDA5807M | SDA 1, SCL 2 (pull-up 4,7 kΩ do 3V3) |

Zasilanie: ekran, enkodery i RDA5807M z 3V3, PCM5102 z 5 V. Piny ESP32-S3 nie tolerują 5 V.

## Kompilacja i wgrywanie

Wymagany jest [PlatformIO](https://platformio.org/). Płytkę podłącza się przez złącze z mostkiem CH343 (port UART),
które w systemie Linux widać jako `/dev/ttyACM0`.

```
pio run -t upload            # kompilacja i wgranie
pio device monitor           # log, 115200 b/s
```

Pierwsza kompilacja trwa kilkanaście minut. PlatformIO pobiera wtedy ESP-IDF i przebudowuje framework Arduino
z ustawieniami sieci pod strumieniowanie: większe okno TCP i więcej buforów Wi-Fi
(`custom_sdkconfig` w [platformio.ini](platformio.ini)). Kolejne kompilacje trwają kilkadziesiąt sekund.

Port jest ustawiony na sztywno (`upload_port`, `monitor_port` w `platformio.ini`). Na innym komputerze może trzeba
go zmienić.

## Pierwsze uruchomienie

1. Bez zapisanej sieci radio uruchamia punkt dostępowy **Radio-ESP32**, hasło **radio1234**.
2. Połącz z nim telefon i otwórz w przeglądarce `192.168.4.1`.
3. Wybierz *Configure WiFi*, swoją sieć i wpisz hasło. Radio zapamięta sieć i połączy się samo.

Dotyk działa dopiero po kalibracji. Przytrzymaj ENC1 przy włączaniu i dotykaj rysikiem znaczników w rogach.
Później kalibrację można powtórzyć przyciskiem **Kalibracja**.

## Obsługa

| Element | Działanie |
|---|---|
| ENC1 obrót | głośność; przy widocznym pasku jasności zmienia jasność |
| ENC1 wciśnięcie | wyciszenie |
| ENC1 przytrzymanie | dodaj stację do ulubionych lub usuń |
| ENC2 obrót | otwiera listę stacji i wybiera stację; w korektorze zmienia wzmocnienie pasma |
| ENC2 wciśnięcie | odtwarza zaznaczoną stację; w korektorze przechodzi do następnego pasma |
| ENC2 przytrzymanie | wyszukiwarka |
| MODE | następna zakładka na liście stacji; na innych ekranach otwiera listę |
| Dotyk | przyciski na dole, zakładki, stacje, lupa, gwiazdka ulubionych, suwaki korektora |
| Dotyk ◀ ▶ | poprzednia / następna stacja z listy, z której włączono odtwarzaną (ulubione, zakładka, wyniki) |
| Dotyk słońca | pokazuje pasek jasności na 4 s; jasność ustawia się palcem na pasku albo ENC1 |
| ENC1 przy włączaniu | kalibracja dotyku |
| ENC2 przy włączaniu | konfiguracja Wi-Fi (np. zmiana sieci) |

Lista stacji sama znika po 10 s bezczynności. Przycisk **Stream** naciśnięty na liście wraca do ekranu głównego.

Korektor przy podbiciu pasma ścisza całość o największe podbicie, żeby dźwięk nie przesterował. Po podbiciu
trzeba więc podkręcić głośność.

## Konfiguracja

### Lista stacji

Stacje są w [config/stations.txt](config/stations.txt), wbudowanym w program:

```
[Grupa]
Nazwa stacji | http://adres-strumienia
```

Każda `[Grupa]` to zakładka na ekranie. Zakładki są w kolejności z pliku, a stacje w nich na ekranie alfabetycznie.
Po zmianie pliku wystarczy ponownie wgrać program.

### Logo stacji

Logo są w [assets/logos.bin](assets/logos.bin), wbudowanym w program. Tworzy go skrypt, który pobiera adresy logo
z [radio-browser.info](https://www.radio-browser.info/) (dopasowane po adresie strumienia), zmniejsza je do 64×64
i pakuje. Po zmianie listy stacji:

```
pip install pillow
python3 tools/make_logos.py              # pobiera tylko brakujące
python3 tools/make_logos.py --refresh    # pobiera wszystko od nowa
pio run -t upload
```

Pobrane logo zostają w `tools/.logo_cache/`. Stacje bez logo w radio-browser są wyświetlane bez niego.

### Pogoda

Miejsce radio ustala samo po adresie IP (ip-api.com). Jeśli wychodzi złe miasto, wpisz współrzędne
do `build_flags` w `platformio.ini`:

```
    -D WEATHER_LAT=52.23
    -D WEATHER_LON=21.01
    '-D WEATHER_CITY="Warszawa"'
```

## Struktura projektu

| Plik | Zawartość |
|---|---|
| [src/main.cpp](src/main.cpp) | ekrany, rysowanie, obsługa enkoderów, przycisków i dotyku |
| [src/player.cpp](src/player.cpp) | odtwarzacz: buforowanie, ponowne łączenie, korektor, pomiar poziomu |
| [src/audio_hook.cpp](src/audio_hook.cpp) | podpięcie pod bibliotekę audio przed wyjściem I2S |
| [src/wifi_link.cpp](src/wifi_link.cpp) | Wi-Fi: konfiguracja przez telefon, nadzór połączenia |
| [src/stations.cpp](src/stations.cpp) | wczytywanie, sortowanie i wyszukiwanie stacji |
| [src/favorites.cpp](src/favorites.cpp) | ulubione w pamięci NVS |
| [src/logos.cpp](src/logos.cpp) | odczyt logo z `logos.bin` |
| [src/weather.cpp](src/weather.cpp) | pobieranie pogody w osobnym zadaniu |
| [src/controls.cpp](src/controls.cpp) | enkodery (na przerwaniach) i przyciski |
| [include/lgfx_config.h](include/lgfx_config.h) | konfiguracja ekranu i dotyku (LovyanGFX) |
| [include/pins.h](include/pins.h) | wszystkie połączenia |
| [tools/make_logos.py](tools/make_logos.py) | tworzenie `assets/logos.bin` |
| [tools/make_wiring.py](tools/make_wiring.py) | rysowanie schematu `docs/schemat.svg` |
| `assets/*.vlw` | czcionki z polskimi znakami |

Pliki `sdkconfig.*` i `managed_components/` powstają automatycznie przy przebudowie frameworka i nie są przechowywane w repozytorium.
Nie trzeba ich edytować ani usuwać.

Biblioteki: [LovyanGFX](https://github.com/lovyan03/LovyanGFX),
[ESP32-audioI2S](https://github.com/schreibfaul1/ESP32-audioI2S) 4.0.1,
[WiFiManager](https://github.com/tzapu/WiFiManager), [ArduinoJson](https://arduinojson.org/).

## Rozwiązywanie problemów

**Częste przerwy i „Buforuję…”.** Najczęstszą przyczyną jest słaby sygnał Wi-Fi. W logu (`pio device monitor`)
widać siłę sygnału (RSSI) i straty pingów do routera. Poniżej około -70 dBm stacje 128 kbit/s i lepsze
mogą się przerywać. Pomaga zbliżenie radia do routera, antena zewnętrzna (moduł z gniazdem U.FL),
zmiana kanału routera na 1 lub 11 i dobry zasilacz 5 V.

**Błąd kompilacji `Missing Arduino sdkconfig template`.** Pakiet bibliotek Arduino został uszkodzony,
np. przez przerwaną kompilację. Usuń go i skompiluj ponownie:

```
rm -rf ~/.platformio/packages/framework-arduinoespressif32-libs
pio run
```

**W monitorze brak komunikatów programu.** Log idzie przez port UART (mostek CH343). Przy podłączeniu przez
drugie złącze USB (natywne) ustaw w `platformio.ini` `ARDUINO_USB_CDC_ON_BOOT=1`.

**Dotyk nie reaguje.** Brak kalibracji: przytrzymaj ENC1 przy włączaniu.

**Podświetlenie pulsuje przy muzyce albo kręceniu enkoderem.** To spadki napięcia 3,3 V, a nie program:
jasność jest stała, dopóki jej nie zmienisz. Podświetlenie modułu jest zasilane z VCC przez tranzystor i rezystor,
więc spadek o 0,1 V zmienia jasność o kilkadziesiąt procent. Wi-Fi pobiera prąd impulsami, a wzmacniacz
na wspólnym zasilaniu najwięcej na basach. Pomaga:

- zasilacz 5 V co najmniej 2 A i krótki, gruby kabel USB (port komputera często nie wystarcza),
- kondensatory 470–1000 µF i 100 nF między 3V3 a GND przy złączu ekranu oraz na 5 V przy płytce,
- osobne zasilanie wzmacniacza, prosto z zasilacza, nie z pinu płytki,
- zasilanie ekranu z 5 V, ale tylko jeśli moduł ma własny stabilizator 3,3 V i rozwartą zworkę J1
  (przy zwartej 5 V uszkodzi ekran),
- niższa jasność, bo podświetlenie pobiera wtedy mniej prądu.

**Wgrywanie kończy się błędem `Could not exclusively lock port /dev/ttyACM0`.** Port zajmuje inny program,
zwykle otwarty monitor portu szeregowego. Zamknij go i wgraj ponownie.
