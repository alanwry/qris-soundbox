#include "led_control.h"
#include "config.h"
#include <Arduino.h>
#include <WiFi.h>

unsigned long prevMillisRunLed = 0;
const long intervalRunLed = 500;
bool runLedState = false;
bool lastWifiState = false;

void init_leds() {
  pinMode(LED_RUN_PIN, OUTPUT);
  pinMode(LED_NET_PIN, OUTPUT);
  pinMode(LED_DAT_PIN, OUTPUT);

  digitalWrite(LED_RUN_PIN, LOW);
  digitalWrite(LED_NET_PIN, LOW);
  digitalWrite(LED_DAT_PIN, LOW);
}

void update_leds() {
  unsigned long currentMillis = millis();

  // 1. Kedip LED RUN (Tanda sistem tidak hang / Loop berjalan)
  if (currentMillis - prevMillisRunLed >= intervalRunLed) {
    prevMillisRunLed = currentMillis;
    runLedState = !runLedState;
    digitalWrite(LED_RUN_PIN, runLedState ? HIGH : LOW);
  }

  // 2. Cek Status WiFi (LED NET)
  bool currentWifiState = (WiFi.status() == WL_CONNECTED);
  if (currentWifiState != lastWifiState) {
    digitalWrite(LED_NET_PIN, currentWifiState ? HIGH : LOW);
    if (currentWifiState) {
      Serial.println("\n[WIFI] Terhubung!");
      Serial.print("[WIFI] IP Address: ");
      Serial.println(WiFi.localIP());
    }
    lastWifiState = currentWifiState;
  }
}

// Panggil ini dari audio_control.cpp saat memutar/berhenti
void set_audio_playing_led(bool isPlaying) {
  // Menggunakan LED DAT sebagai indikator audio sedang diproses/diputar
  digitalWrite(LED_DAT_PIN, isPlaying ? HIGH : LOW);
}

void set_wifi_led(bool connected) {
  digitalWrite(LED_NET_PIN, connected);
}