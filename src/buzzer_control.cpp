#include "buzzer_control.h"
#include "config.h"
#include <Arduino.h>

volatile int buzzerMode = 0;  // 0=Idle, 1=Boot, 2=Upload, 3=Keybeep
volatile int buzzerStep = 0;
unsigned long prevBuzzerMillis = 0;

void init_buzzer() {
  pinMode(BUZ_PIN, OUTPUT);
  digitalWrite(BUZ_PIN, LOW);
}

void play_boot_sound() {
  buzzerMode = 1;
  buzzerStep = 0;
}

void play_upload_sound() {
  buzzerMode = 2;
  buzzerStep = 0;
}

void play_keybeep_sound() {
  buzzerMode = 3;
  buzzerStep = 0;
}

// FUNGSI SPESIAL UNTUK RESET (BLOCKING / MENGHENTIKAN SISTEM SESAAT)
// Memastikan suara terdengar penuh dan jelas sebelum sistem di-restart
void play_reset_sound_blocking() {
  tone(BUZ_PIN, 2093); // C7
  delay(150);
  tone(BUZ_PIN, 1568); // G6
  delay(150);
  tone(BUZ_PIN, 1318); // E6
  delay(150);
  tone(BUZ_PIN, 1046); // C6
  delay(300);
  noTone(BUZ_PIN);
  delay(300);  // Jeda pengaman agar suara selesai dan proses sistem stabil
}

// Logika Non-Blocking menggunakan Millis dengan durasi optimal agar suara nyaring
void update_buzzer() {
  if (buzzerMode == 0) return;

  unsigned long currentMillis = millis();

  if (buzzerMode == 1) {  // --- BOOT SOUND (Melodi Startup Elegan) ---
    switch (buzzerStep) {
      case 0:
        tone(BUZ_PIN, 1318); // E6
        prevBuzzerMillis = currentMillis;
        buzzerStep++;
        break;
      case 1:
        if (currentMillis - prevBuzzerMillis >= 80) {
          tone(BUZ_PIN, 1568); // G6
          prevBuzzerMillis = currentMillis;
          buzzerStep++;
        }
        break;
      case 2:
        if (currentMillis - prevBuzzerMillis >= 80) {
          tone(BUZ_PIN, 2093); // C7
          prevBuzzerMillis = currentMillis;
          buzzerStep++;
        }
        break;
      case 3:
        if (currentMillis - prevBuzzerMillis >= 80) {
          tone(BUZ_PIN, 2637); // E7
          prevBuzzerMillis = currentMillis;
          buzzerStep++;
        }
        break;
      case 4:
        if (currentMillis - prevBuzzerMillis >= 150) {
          noTone(BUZ_PIN);
          buzzerMode = 0;
          buzzerStep = 0;
        }
        break;
    }
  } else if (buzzerMode == 2) {  // --- UPLOAD SOUND ---
    switch (buzzerStep) {
      case 0:
        tone(BUZ_PIN, 1760); // A6
        prevBuzzerMillis = currentMillis;
        buzzerStep++;
        break;
      case 1:
        if (currentMillis - prevBuzzerMillis >= 100) {
          tone(BUZ_PIN, 2637); // E7
          prevBuzzerMillis = currentMillis;
          buzzerStep++;
        }
        break;
      case 2:
        if (currentMillis - prevBuzzerMillis >= 250) {
          noTone(BUZ_PIN);
          buzzerMode = 0;
          buzzerStep = 0;
        }
        break;
    }
  } else if (buzzerMode == 3) {  // --- KEYBEEP SOUND (Dinaikkan durasi jadi 50ms agar lebih terdengar) ---
    switch (buzzerStep) {
      case 0:
        tone(BUZ_PIN, 2500);
        prevBuzzerMillis = currentMillis;
        buzzerStep++;
        break;
      case 1:
        if (currentMillis - prevBuzzerMillis >= 50) {
          noTone(BUZ_PIN);
          buzzerMode = 0;
          buzzerStep = 0;
        }
        break;
    }
  }
}
