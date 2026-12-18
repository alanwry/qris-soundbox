#include "ota_control.h"
#include "config.h"
#include "lcd_control.h"
#include "web_server.h"
#include "buzzer_control.h"
#include <Arduino.h>
#include <WiFi.h>
#include <ArduinoOTA.h>
#include <Preferences.h>
#include <esp_random.h>

static bool ota_active = false;
static bool ota_updating = false;
static bool ota_callbacks_registered = false;
static char ota_password[OTA_PIN_LENGTH + 1] = "";

static void increment_ota_version() {
  Preferences fwPrefs;
  fwPrefs.begin("fw_meta", false);
  String saved_base = fwPrefs.getString("base_ver", "");
  uint32_t cnt = (saved_base == FW_VERSION) ? fwPrefs.getUInt("ota_count", 0) : 0;
  fwPrefs.putString("base_ver", FW_VERSION);
  fwPrefs.putUInt("ota_count", cnt + 1);
  fwPrefs.end();
}

String get_fw_version() {
  static String cached_ver = "";
  if (cached_ver.length() > 0) return cached_ver;

  Preferences fwPrefs;
  fwPrefs.begin("fw_meta", false);
  String saved_base = fwPrefs.getString("base_ver", "");
  uint32_t cnt = 0;

  if (saved_base != FW_VERSION) {
    fwPrefs.putString("base_ver", FW_VERSION);
    fwPrefs.putUInt("ota_count", 0);
  } else {
    cnt = fwPrefs.getUInt("ota_count", 0);
  }
  fwPrefs.end();

  String base = String(FW_VERSION);
  if (cnt == 0) {
    cached_ver = base;
    return cached_ver;
  }

  int last_dot = base.lastIndexOf('.');
  if (last_dot >= 0 && last_dot + 1 < (int)base.length()) {
    uint32_t base_patch = (uint32_t)base.substring(last_dot + 1).toInt();
    cached_ver = base.substring(0, last_dot + 1) + String(base_patch + cnt);
  } else {
    cached_ver = base + "." + String(cnt);
  }
  return cached_ver;
}

static void generate_random_ota_password() {
  uint32_t mod = 1;
  for (int i = 0; i < OTA_PIN_LENGTH; i++) mod *= 10;
  uint32_t pin = esp_random() % mod;
  snprintf(ota_password, sizeof(ota_password), "%0*lu", OTA_PIN_LENGTH, (unsigned long)pin);
}

static void register_ota_callbacks() {
  if (ota_callbacks_registered) return;
  ota_callbacks_registered = true;

  ArduinoOTA.setPort(OTA_PORT);
  ArduinoOTA.setHostname(OTA_HOSTNAME);
  ArduinoOTA.setRebootOnSuccess(true);

  ArduinoOTA.onStart([]() {
    ota_updating = true;
    stop_web_server();

    String kind = (ArduinoOTA.getCommand() == U_FLASH) ? "Firmware" : "Filesystem";
    Serial.printf("[OTA] Mulai menerima paket (%s)...\n", kind.c_str());

    play_keybeep_sound();
    draw_ota_transfer_start();
  });

  ArduinoOTA.onProgress([](unsigned int progress, unsigned int total) {
    draw_ota_transfer_progress(progress, total);
  });

  ArduinoOTA.onEnd([]() {
    Serial.println("\n[OTA] Transfer selesai! Mereset perangkat...");
    increment_ota_version();
    draw_ota_transfer_end();
    play_upload_sound();
    delay(800);
  });

  ArduinoOTA.onError([](ota_error_t error) {
    bool was_transferring = ota_updating;
    ota_updating = false;

    const char* err_msg = "OTA Error!";
    if (error == OTA_AUTH_ERROR) err_msg = "Wrong Password!";
    else if (error == OTA_BEGIN_ERROR) err_msg = "No OTA Partition!";
    else if (error == OTA_CONNECT_ERROR) err_msg = "Connect Failed!";
    else if (error == OTA_RECEIVE_ERROR) err_msg = "Receive Failed!";
    else if (error == OTA_END_ERROR) err_msg = "Verify Failed!";

    Serial.printf("[OTA] Error[%u]: %s (tetap di mode tunggu OTA)\n", (unsigned int)error, err_msg);
    // ArduinoOTA otomatis kembali ke OTA_IDLE; tampilkan notice tanpa perlu tekan Retry
    draw_ota_notice(err_msg, was_transferring);
  });
}

void start_ota() {
  if (ota_active) return;
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("[OTA] Wi-Fi belum terhubung, menunggu koneksi...");
    return;
  }

  register_ota_callbacks();
  generate_random_ota_password();
  ArduinoOTA.setPassword(ota_password);
  ArduinoOTA.begin();
  ota_active = true;
  ota_updating = false;

  Serial.printf("[OTA] Mode tunggu OTA aktif -> %s.local (%s:%u), OTA Password: %s\n",
                OTA_HOSTNAME, WiFi.localIP().toString().c_str(), OTA_PORT, ota_password);
}

void stop_ota() {
  if (!ota_active) return;
  ArduinoOTA.end();
  ota_active = false;
  ota_updating = false;
  Serial.println("[OTA] Mode tunggu OTA dimatikan.");
}

void ota_loop() {
  if (ota_active) {
    ArduinoOTA.handle();
  }
}

bool is_ota_active() {
  return ota_active;
}

bool is_ota_updating() {
  return ota_updating;
}

const char* get_ota_hostname() {
  return OTA_HOSTNAME;
}

const char* get_ota_password() {
  return ota_password;
}

uint16_t get_ota_port() {
  return OTA_PORT;
}
