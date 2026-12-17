#ifndef BUZZER_CONTROL_H
#define BUZZER_CONTROL_H

void init_buzzer();
void update_buzzer();
void play_boot_sound();
void play_upload_sound();

// --- Tambahan Baru ---
void play_keybeep_sound();
void play_reset_sound_blocking();

#endif