#include "button_control.h"
#include "config.h"
#include "buzzer_control.h"
#include <Arduino.h>
#include <TFT_eSPI.h>  // <-- BARU: Untuk membaca fungsi Layar Sentuh

// Mengambil variabel global dari file lain
extern bool is_touchscreen;  // Dari main.ino
extern TFT_eSPI tft;         // Dari lcd_control.cpp
extern int ui_state;         // Dari lcd_control.cpp

// Deklarasi memori status tombol
volatile bool btn_back_pressed = false;
volatile bool btn_back_long_pressed = false;
volatile bool btn_down_pressed = false;
volatile bool btn_up_pressed = false;
volatile bool btn_ok_pressed = false;
volatile bool btn_ok_long_pressed = false;

// --- SISTEM PENGUNCI DEBOUNCE (Untuk UP & DOWN) ---
unsigned long last_button_press = 0;
const unsigned long DEBOUNCE_TIME = 300;

void init_buttons() {
  // Hanya inisialisasi PIN fisik jika mode Touchscreen TIDAK aktif
  if (!is_touchscreen) {
    pinMode(BTN_BACK_PIN, INPUT_PULLUP);
    pinMode(BTN_DOWN_PIN, INPUT_PULLUP);
    pinMode(BTN_UP_PIN, INPUT_PULLUP);
    pinMode(BTN_OK_PIN, INPUT_PULLUP);
    Serial.println("[HW] Tombol Fisik Diinisialisasi.");
  } else {
    Serial.println("[HW] Mode Touchscreen. Pin Tombol Fisik Dimatikan.");
  }
}

void update_buttons() {
  // Variabel state penampung (Bisa diisi oleh Touchscreen atau Tombol Fisik)
  bool state_back = false;
  bool state_down = false;
  bool state_up = false;
  bool state_ok = false;

  // ========================================================
  // 1. BACA INPUT (Dari Layar Sentuh ATAU Tombol Fisik)
  // ========================================================
  if (is_touchscreen) {
    uint16_t t_x = 0, t_y = 0;

    // Jika layar disentuh, ambil koordinat X dan Y nya
    if (spi_mutex != NULL) xSemaphoreTake(spi_mutex, portMAX_DELAY);
    bool touched = tft.getTouch(&t_x, &t_y);
    if (spi_mutex != NULL) xSemaphoreGive(spi_mutex);

    if (touched) {

      // --- PEMBAGIAN ZONA VIRTUAL D-PAD ---
      if (t_y < 100) {
        state_up = true;  // Sentuh sepertiga atas layar
      } else if (t_y > 220) {
        state_down = true;  // Sentuh sepertiga bawah layar
      } else if (t_x < 120) {
        state_back = true;  // Sentuh bagian kiri-tengah layar
      } else {
        state_ok = true;  // Sentuh bagian kanan-tengah layar
      }
    }
  } else {
    // Mode Tombol Fisik (Membaca pin, LOW = Ditekan)
    state_back = (digitalRead(BTN_BACK_PIN) == LOW);
    state_down = (digitalRead(BTN_DOWN_PIN) == LOW);
    state_up = (digitalRead(BTN_UP_PIN) == LOW);
    state_ok = (digitalRead(BTN_OK_PIN) == LOW);
  }

  // ========================================================
  // 2. LOGIKA UP & DOWN (Single press sekali, Hold > 500ms untuk Fast Scroll)
  // ========================================================
  static unsigned long press_timer = 0;
  static bool is_holding = false;
  static int active_btn = 0; // 0=none, 1=up, 2=down

  bool current_btn_down = state_down;
  bool current_btn_up = state_up;

  if (current_btn_down || current_btn_up) {
    int which = current_btn_down ? 2 : 1;
    if (active_btn != which) {
      active_btn = which;
      press_timer = millis();
      is_holding = false;
      last_button_press = millis();
      if (which == 2) btn_down_pressed = true;
      else btn_up_pressed = true;
    } else {
      unsigned long held_time = millis() - press_timer;
      if (!is_holding && held_time >= 500) {
        is_holding = true;
        last_button_press = millis();
      }
      
      if (is_holding) {
        unsigned long repeat_interval = (ui_state == 3) ? 110 : 300;
        if (millis() - last_button_press >= repeat_interval) {
          last_button_press = millis();
          if (which == 2) btn_down_pressed = true;
          else btn_up_pressed = true;
        }
      }
    }
  } else {
    active_btn = 0;
    is_holding = false;
  }

  // ========================================================
  // 3. LOGIKA OK (Pilih Teks / Tahan 2 Detik = JOIN)
  // ========================================================
  static unsigned long ok_timer = 0;
  static bool ok_pressing = false;
  static bool ok_long_handled = false;

  if (state_ok) {
    if (!ok_pressing) {
      ok_pressing = true;
      ok_timer = millis();
      ok_long_handled = false;
    }
    // Jika ditahan TEPAT mencapai 2 detik (2000ms)
    else if (!ok_long_handled && (millis() - ok_timer >= 2000)) {
      btn_ok_long_pressed = true;
      ok_long_handled = true;
      play_upload_sound();
    }
  } else {
    if (ok_pressing) {
      if (!ok_long_handled && (millis() - ok_timer > 50)) {
        btn_ok_pressed = true;
      }
      ok_pressing = false;
    }
  }

  // ========================================================
  // 4. LOGIKA BACK (Hapus Teks / Tahan 2 Detik = EXIT)
  // ========================================================
  static unsigned long back_timer = 0;
  static bool back_pressing = false;
  static bool back_long_handled = false;

  if (state_back) {
    if (!back_pressing) {
      back_pressing = true;
      back_timer = millis();
      back_long_handled = false;
    }
    // Jika ditahan TEPAT mencapai 2 detik
    else if (!back_long_handled && (millis() - back_timer >= 2000)) {
      btn_back_long_pressed = true;
      back_long_handled = true;
      play_keybeep_sound();
    }
  } else {
    if (back_pressing) {
      if (!back_long_handled && (millis() - back_timer > 50)) {
        btn_back_pressed = true;
      }
      back_pressing = false;
    }
  }
}

// Reset semua status ke FALSE setelah dieksekusi UI
void clear_button_flags() {
  btn_back_pressed = false;
  btn_back_long_pressed = false;
  btn_down_pressed = false;
  btn_up_pressed = false;
  btn_ok_pressed = false;
  btn_ok_long_pressed = false;
}