#pragma once
#include <functional>
#include <initializer_list>

// Wi-Fi, które samo wraca po zerwaniu
using MessageFn = std::function<void(const char* title, std::initializer_list<const char*> lines)>;

// Łączy z zapisaną siecią; bez niej lub z forcePortal uruchamia konfigurację przez telefon. Blokuje.
void wifiConnect(bool forcePortal, MessageFn show);
bool wifiPoll();    // w pętli; true raz po każdym odzyskaniu połączenia
void wifiCheck();   // brak danych mimo połączenia: pinguje router, a gdy ten milczy, łączy Wi-Fi od nowa
bool wifiOnline();
int wifiBars();     // 0..4
int wifiRssi();     // dBm, 0 = brak połączenia
