#include "env_info.h"
#include "ota_control.h"
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClient.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>

static portMUX_TYPE env_mux = portMUX_INITIALIZER_UNLOCKED;
static char env_location[48] = "No Data";
static char env_temp[24] = "No Data";
static volatile bool env_updated = false;
static volatile bool env_force_refresh = false;

static unsigned long last_fetch_ms = 0;
static unsigned long wifi_ready_since_ms = 0;
static bool last_fetch_ok = false;
static bool has_fetched_once = false;

static void set_env_values(const char* loc, const char* tmp) {
  portENTER_CRITICAL(&env_mux);
  if (strcmp(env_location, loc) != 0 || strcmp(env_temp, tmp) != 0) {
    strncpy(env_location, loc, sizeof(env_location) - 1);
    env_location[sizeof(env_location) - 1] = '\0';
    strncpy(env_temp, tmp, sizeof(env_temp) - 1);
    env_temp[sizeof(env_temp) - 1] = '\0';
    env_updated = true;
  }
  portEXIT_CRITICAL(&env_mux);
}

static bool fetch_ip_geo(double& lat, double& lon, String& district, String& city) {
  WiFiClient client;
  HTTPClient http;
  http.setTimeout(4000);
  if (!http.begin(client, "http://ip-api.com/json/?fields=status,district,city,lat,lon")) {
    return false;
  }

  int code = http.GET();
  if (code != HTTP_CODE_OK) {
    http.end();
    return false;
  }

  String payload = http.getString();
  http.end();

  JsonDocument doc;
  if (deserializeJson(doc, payload) != DeserializationError::Ok) {
    return false;
  }
  if (strcmp(doc["status"] | "", "success") != 0) {
    return false;
  }

  lat = doc["lat"] | 0.0;
  lon = doc["lon"] | 0.0;
  district = doc["district"] | "";
  city = doc["city"] | "";
  return (lat != 0.0 || lon != 0.0);
}

static String fetch_reverse_district(double lat, double lon) {
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.setTimeout(5000);

  String url = "https://api.bigdatacloud.net/data/reverse-geocode-client?latitude=" +
               String(lat, 5) + "&longitude=" + String(lon, 5) + "&localityLanguage=id";
  if (!http.begin(client, url)) {
    return "";
  }

  int code = http.GET();
  if (code != HTTP_CODE_OK) {
    http.end();
    return "";
  }

  String payload = http.getString();
  http.end();

  JsonDocument filter;
  filter["locality"] = true;
  filter["city"] = true;

  JsonDocument doc;
  if (deserializeJson(doc, payload, DeserializationOption::Filter(filter)) != DeserializationError::Ok) {
    return "";
  }

  String loc = doc["locality"] | "";
  if (loc.length() == 0) loc = doc["city"] | "";
  return loc;
}

static bool fetch_temperature(double lat, double lon, float& out_temp) {
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.setTimeout(5000);

  String url = "https://api.open-meteo.com/v1/forecast?latitude=" +
               String(lat, 4) + "&longitude=" + String(lon, 4) + "&current=temperature_2m";
  if (!http.begin(client, url)) {
    return false;
  }

  int code = http.GET();
  if (code != HTTP_CODE_OK) {
    http.end();
    return false;
  }

  String payload = http.getString();
  http.end();

  JsonDocument doc;
  if (deserializeJson(doc, payload) != DeserializationError::Ok) {
    return false;
  }

  if (doc["current"]["temperature_2m"].isNull()) {
    return false;
  }
  out_temp = doc["current"]["temperature_2m"].as<float>();
  return true;
}

void env_info_loop() {
  if (is_ota_active()) return;

  if (WiFi.status() != WL_CONNECTED) {
    wifi_ready_since_ms = 0;
    has_fetched_once = false;
    last_fetch_ok = false;
    env_force_refresh = false;
    set_env_values("No Data", "No Data");
    return;
  }

  unsigned long now = millis();
  if (wifi_ready_since_ms == 0) {
    wifi_ready_since_ms = now;
    set_env_values("Loading...", "Loading...");
  }

  // Beri jeda 3 detik setelah Wi-Fi terhubung agar DHCP/DNS/MQTT stabil
  if (now - wifi_ready_since_ms < 3000) return;

  unsigned long interval = last_fetch_ok ? (15UL * 60UL * 1000UL) : (60UL * 1000UL);
  bool due = !has_fetched_once || (now - last_fetch_ms >= interval) || (env_force_refresh && (now - last_fetch_ms >= 10000));
  if (!due) return;

  env_force_refresh = false;
  last_fetch_ms = now;
  has_fetched_once = true;

  double lat = 0.0, lon = 0.0;
  String district, city;
  if (!fetch_ip_geo(lat, lon, district, city)) {
    last_fetch_ok = false;
    set_env_values("No Data", "No Data");
    return;
  }

  if (is_ota_active()) return;

  if (district.length() == 0) {
    district = fetch_reverse_district(lat, lon);
  }
  if (district.length() == 0) {
    district = city;
  }
  if (district.length() == 0) {
    district = "No Data";
  }

  if (is_ota_active()) return;

  char temp_buf[24] = "No Data";
  float temp_c = 0.0f;
  if (fetch_temperature(lat, lon, temp_c)) {
    snprintf(temp_buf, sizeof(temp_buf), "%.1f C", temp_c);
    last_fetch_ok = true;
  } else {
    last_fetch_ok = false;
  }

  char loc_buf[48];
  strncpy(loc_buf, district.c_str(), sizeof(loc_buf) - 1);
  loc_buf[sizeof(loc_buf) - 1] = '\0';

  Serial.printf("[ENV] Lokasi: %s | Suhu: %s (%.4f, %.4f)\n", loc_buf, temp_buf, lat, lon);
  set_env_values(loc_buf, temp_buf);
}

void env_info_request_refresh() {
  if (WiFi.status() == WL_CONNECTED && !last_fetch_ok) {
    env_force_refresh = true;
  }
}

bool env_info_consume_updated() {
  bool was = env_updated;
  env_updated = false;
  return was;
}

void get_env_location(char* out, size_t out_len) {
  if (!out || out_len == 0) return;
  portENTER_CRITICAL(&env_mux);
  strncpy(out, env_location, out_len - 1);
  out[out_len - 1] = '\0';
  portEXIT_CRITICAL(&env_mux);
}

void get_env_temp(char* out, size_t out_len) {
  if (!out || out_len == 0) return;
  portENTER_CRITICAL(&env_mux);
  strncpy(out, env_temp, out_len - 1);
  out[out_len - 1] = '\0';
  portEXIT_CRITICAL(&env_mux);
}
