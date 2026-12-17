#pragma once
// Wszystkie urządzenia podłączone do ESP32-S3 (Freenove N16R8). Jedyne miejsce z numerami GPIO.
// W komentarzu: nazwa pinu na module. Opisany jest stan faktyczny, który miejscami różni się od schematu.

// ---------------------------------------------------------------- GPIO | pin modułu
// TFT ST7796 480x320, SPI (VCC -> 3V3, GND -> GND)
#define TFT_RST    9  // RESET
#define TFT_CS    10  // CS
#define TFT_MOSI  11  // SDI (MOSI)  wspólny z T_DIN
#define TFT_SCLK  12  // SCK         wspólny z T_CLK
#define TFT_MISO  13  // SDO (MISO)  wspólny z T_DO
#define TFT_DC    14  // DC
#define TFT_BL    21  // LED         podświetlenie, PWM, aktywne w stanie wysokim

// Dotyk XPT2046, na module TFT, ta sama magistrala SPI
#define TOUCH_SCLK TFT_SCLK  // T_CLK
#define TOUCH_MOSI TFT_MOSI  // T_DIN
#define TOUCH_MISO TFT_MISO  // T_DO
#define TOUCH_CS  47         // T_CS
#define TOUCH_IRQ -1         // T_IRQ      niepodłączony

// Enkodery: VCC -> 3V3 (nie 5V: piny ESP32-S3 nie tolerują 5 V), GND -> GND
// ENC1: głośność / power
#define ENC1_S1    8  // S1          na schemacie GPIO17: zamienione z KEY, tak jest wpięty moduł
#define ENC1_S2   18  // S2
#define ENC1_SW   17  // KEY (SW)    na schemacie GPIO8
#define ENC1_ACTIVE_HIGH true   // zmierzone: w spoczynku stan niski, zwarty styk = stan wysoki
// ENC2: strojenie. Nazwy S1/S2 zamienione tylko w programie, żeby odwrócić kierunek
#define ENC2_S1   40  // S2
#define ENC2_S2   39  // S1
#define ENC2_SW   41  // KEY (SW)
#define ENC2_ACTIVE_HIGH false  // w spoczynku stan wysoki, zwarty styk = GND

// Przycisk MODE (SW1): zwiera do GND, pull-up wewnętrzny. Jeszcze niesprawdzony
#define MODE_SW   42

// DAC PCM5102, I2S (VIN -> 5V, GND -> GND, SCK -> GND: zegar z wewnętrznego PLL)
// Zworki na module: 1 FLT = L, 2 DEMP = L, 3 XSMT = H, 4 FMT = L
#define I2S_BCK    5  // BCK
#define I2S_DIN    6  // DIN         wejście danych DAC-a = wyjście ESP32
#define I2S_LCK    7  // LCK
#define DAC_XSMT  15  // XSMT        niepodłączony, ustawiony zworką; sterowanie: LOW = wyciszony

// Radio RDA5807M, I2C (VCC -> 3V3, GND -> GND, 4k7 z SDA i SCL do 3V3). Jeszcze niesprawdzone
#define RDA_SDA    1  // SDA
#define RDA_SCL    2  // SCK

// Nie używać: 35, 36, 37 (PSRAM), 43 i 44 (UART0, log), 19 i 20 (natywny USB),
// 0, 3, 45, 46 (strapping), 48 (dioda RGB na płytce)
