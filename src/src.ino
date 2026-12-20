#include <Arduino.h>
#include <WiFi.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <time.h>
#include "config.h"
#include "led_control.h"
#include "buzzer_control.h"
#include "button_control.h"
#include "lcd_control.h"
#include "web_server.h"
#include "mqtt_client.h"
#include "audio_control.h"
#include "ota_control.h"
#include "env_info.h"

// Handle Task
TaskHandle_t TaskAudio;
TaskHandle_t TaskHardware;
TaskHandle_t TaskNetwork;
TaskHandle_t TaskMqtt;

Preferences mainPrefs;
SemaphoreHandle_t spi_mutex = NULL;

// Variabel Global Deteksi Hardware (Bisa dipanggil oleh file lain dengan 'extern')
bool is_touchscreen = false;
volatile bool wifi_manual_disconnect = false;
extern int ui_state;

// ========================================================
// TASK 0: AUDIO DECODER (Prioritas Tertinggi) - Core 0
// ========================================================
void TaskAudioCode(void* pvParameters) {
  for (;;) {
    // Menguras memori cache MP3 ke DAC secepat mungkin
    audio_loop();

    // Jeda minimal 2ms agar Watchdog tidak panik,
    // tapi cukup cepat untuk tidak merusak kualitas suara
    vTaskDelay(2 / portTICK_PERIOD_MS);
  }
}

// ========================================================
// TASK 1: PERANGKAT KERAS (Prioritas Menengah) - Core 0
// ========================================================
void TaskHardwareCode(void* pvParameters) {
  for (;;) {
    update_leds();
    update_buzzer();

    // Hanya update tombol fisik jika BUKAN mode touchscreen
    if (!is_touchscreen) {
      update_buttons();
    }

    vTaskDelay(15 / portTICK_PERIOD_MS);
  }
}

// ========================================================
// TASK 2: NETWORK, UI, SERIAL (Prioritas Normal) - Core 1
// ========================================================
static unsigned long lastWifiReconnectAttempt = 0;

void check_wifi_reconnect() {
  if (wifi_manual_disconnect || ui_state == 2 || ui_state == 3) {
    lastWifiReconnectAttempt = millis();
    return;
  }

  wl_status_t st = WiFi.status();
  if (st != WL_CONNECTED) {
    if (WiFi.scanComplete() == WIFI_SCAN_RUNNING) return;
    unsigned long now = millis();
    if (now - lastWifiReconnectAttempt >= 25000) { // Beri waktu 25 detik agar koneksi & DHCP selesai
      lastWifiReconnectAttempt = now;
      Preferences prefs;
      prefs.begin("settings", true);
      String ssid = prefs.getString("wifi_ssid", "");
      String pass = prefs.getString("wifi_pass", "");
      prefs.end();

      if (ssid != "") {
        Serial.printf("[WIFI] Belum terhubung (status=%d), mencoba reconnect ke %s...\n", (int)st, ssid.c_str());
        WiFi.disconnect(false);
        WiFi.begin(ssid.c_str(), pass.c_str());
      }
    }
  } else {
    lastWifiReconnectAttempt = millis();
  }
}

void TaskNetworkCode(void* pvParameters) {
  for (;;) {
    web_server_loop();      // Handle upload dashboard
    ota_loop();             // Handle ArduinoOTA saat mode Update Firmware aktif
    check_wifi_reconnect(); // Auto-reconnect WiFi non-blocking
    update_ui();            // Render layar LCD

    vTaskDelay(20 / portTICK_PERIOD_MS);
  }
}

// ========================================================
// TASK 3: MQTT TLS (Terpisah agar TLS handshake tidak memblokir UI/Tombol) - Core 1
// ========================================================
void TaskMqttCode(void* pvParameters) {
  for (;;) {
    mqtt_loop();
    env_info_loop();
    vTaskDelay(20 / portTICK_PERIOD_MS);
  }
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("\n--- Memulai QRIS Sound Box ---");
  Serial.print("[FW] Version: ");
  Serial.println(get_fw_version());

  spi_mutex = xSemaphoreCreateMutex();

  // --- DETEKSI JENIS HARDWARE (TOUCH vs NON-TOUCH) ---
  pinMode(LCD_TYPE, INPUT_PULLUP);
  // Jika pin tertarik ke Ground (LOW), berarti mode Touchscreen aktif
  is_touchscreen = (digitalRead(LCD_TYPE) == LOW);

  Serial.print("[HW] Mode Layar: ");
  Serial.println(is_touchscreen ? "Touchscreen (Tombol Fisik Dimatikan)" : "Non-Touchscreen (Tombol Fisik Aktif)");

  if (!LittleFS.begin(false)) {
    Serial.println("[FS] LittleFS mount failed, memformat partisi LittleFS...");
    if (!LittleFS.begin(true)) {
      Serial.println("[FS] LittleFS Mount & Format Failed");
      return;
    }
    Serial.println("[FS] Format LittleFS selesai.");
  }

  init_leds();
  init_buzzer();

  // Inisiasi tombol akan mengecek variabel 'is_touchscreen' di dalamnya nanti
  init_buttons();

  Serial.println("[FS] LittleFS Siap");

  // --- MULAI TAMBAHAN: PRINT ISI LITTLEFS (Format MB) ---
  Serial.println("\n=== DAFTAR ISI MEMORI LITTLEFS ===");
  File root = LittleFS.open("/");
  File file = root.openNextFile();
  int fileCount = 0;

  while (file) {
    // Konversi dari byte ke Megabyte (MB)
    float sizeInMB = (float)file.size() / (1024.0 * 1024.0);

    Serial.print(" - ");
    Serial.print(file.name());
    Serial.print(" \t(Ukuran: ");
    Serial.print(sizeInMB, 3);  // Angka 3 untuk menampilkan 3 digit di belakang koma
    Serial.println(" MB)");

    file.close();
    file = root.openNextFile();
    fileCount++;
  }
  root.close();

  if (fileCount == 0) {
    Serial.println(" - (Memori Kosong / Belum ada file)");
  }
  Serial.println("==================================\n");

  init_lcd();
  display_qris();
  init_audio();  // Inisialisasi I2S DAC MAX98357A

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);

  // Zona Waktu (WITA = 8 * 3600)
  configTime(8 * 3600, 0, "pool.ntp.org", "time.nist.gov");

  mainPrefs.begin("settings", false);
  String saved_ssid = mainPrefs.getString("wifi_ssid", "");
  String saved_pass = mainPrefs.getString("wifi_pass", "");
  mainPrefs.end();

  if (saved_ssid != "") {
    Serial.print("[WIFI] Mencoba terhubung ke: ");
    Serial.println(saved_ssid);
    WiFi.setAutoReconnect(true);
    WiFi.begin(saved_ssid.c_str(), saved_pass.c_str());
    lastWifiReconnectAttempt = millis();
  }

  init_web_server();
  init_mqtt();
  play_boot_sound();

  // --- MANAJEMEN TASK FREERTOS ---

  // Core 0: Task Audio (Prioritas 3 - Paling Tinggi)
  xTaskCreatePinnedToCore(TaskAudioCode, "TaskAudio", 8192, NULL, 3, &TaskAudio, 0);

  // Core 0: Task Hardware (Prioritas 2)
  xTaskCreatePinnedToCore(TaskHardwareCode, "TaskHardware", 4096, NULL, 2, &TaskHardware, 0);

  // Core 1: Task Network & LCD UI (Prioritas 2 - Lebih tinggi dari MQTT agar UI tidak freeze)
  xTaskCreatePinnedToCore(TaskNetworkCode, "TaskNetwork", 8192, NULL, 2, &TaskNetwork, 1);

  // Core 1: Task MQTT TLS (Prioritas 1 - Jalan di background tanpa memblokir UI)
  xTaskCreatePinnedToCore(TaskMqttCode, "TaskMqtt", 12288, NULL, 1, &TaskMqtt, 1);
}

void loop() {
  vTaskDelete(NULL);
}