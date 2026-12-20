#ifndef LED_CONTROL_H
#define LED_CONTROL_H

void init_leds();
void update_leds();

// --- Pengganti set_err_led ---
void set_audio_playing_led(bool isPlaying);

#endif