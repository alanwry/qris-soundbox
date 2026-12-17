#ifndef AUDIO_CONTROL_H
#define AUDIO_CONTROL_H
#include <Arduino.h>

void init_audio();
void audio_loop();  // Wajib dipanggil terus di Task khusus Audio
void play_payment_success(uint64_t nominal);
void set_audio_volume(int volume);

#endif