#include <cstdint>

// Podmienia słabą funkcję biblioteki ESP32-audioI2S. Musi leżeć w pliku bez #include <Audio.h>:
// deklaracja stamtąd zrobiłaby i tę funkcję słabą, a wtedy linker zostawia wersję z biblioteki.
void playerBeforeOutput(int32_t* samples, int16_t count);

void audio_process_raw_samples(int32_t* samples, int16_t count) { playerBeforeOutput(samples, count); }
