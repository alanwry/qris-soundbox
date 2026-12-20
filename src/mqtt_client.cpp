#include "mqtt_client.h"
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <string.h>
#include <time.h>
#include "config.h"
#include "audio_control.h"
#include "buzzer_control.h"
#include "lcd_control.h"
#include "ota_control.h"

// Gabungan sertifikat Let's Encrypt: ISRG Root X1 + ISRG Root X2
static const char* QRISPAY_CA_CERT = R"PEM(
-----BEGIN CERTIFICATE-----
MIIFazCCA1OgAwIBAgIRAIIQz7DSQONZRGPgu2OCiwAwDQYJKoZIhvcNAQELBQAw
TzELMAkGA1UEBhMCVVMxKTAnBgNVBAoTIEludGVybmV0IFNlY3VyaXR5IFJlc2Vh
cmNoIEdyb3VwMRUwEwYDVQQDEwxJU1JHIFJvb3QgWDEwHhcNMTUwNjA0MTEwNDM4
WhcNMzUwNjA0MTEwNDM4WjBPMQswCQYDVQQGEwJVUzEpMCcGA1UEChMgSW50ZXJu
ZXQgU2VjdXJpdHkgUmVzZWFyY2ggR3JvdXAxFTATBgNVBAMTDElTUkcgUm9vdCBY
MTCCAiIwDQYJKoZIhvcNAQEBBQADggIPADCCAgoCggIBAK3oJHP0FDfzm54rVygc
h77ct984kIxuPOZXoHj3dcKi/vVqbvYATyjb3miGbESTtrFj/RQSa78f0uoxmyF+
0TM8ukj13Xnfs7j/EvEhmkvBioZxaUpmZmyPfjxwv60pIgbz5MDmgK7iS4+3mX6U
A5/TR5d8mUgjU+g4rk8Kb4Mu0UlXjIB0ttov0DiNewNwIRt18jA8+o+u3dpjq+sW
T8KOEUt+zwvo/7V3LvSye0rgTBIlDHCNAymg4VMk7BPZ7hm/ELNKjD+Jo2FR3qyH
B5T0Y3HsLuJvW5iB4YlcNHlsdu87kGJ55tukmi8mxdAQ4Q7e2RCOFvu396j3x+UC
B5iPNgiV5+I3lg02dZ77DnKxHZu8A/lJBdiB3QW0KtZB6awBdpUKD9jf1b0SHzUv
KBds0pjBqAlkd25HN7rOrFleaJ1/ctaJxQZBKT5ZPt0m9STJEadao0xAH0ahmbWn
OlFuhjuefXKnEgV4We0+UXgVCwOPjdAvBbI+e0ocS3MFEvzG6uBQE3xDk3SzynTn
jh8BCNAw1FtxNrQHusEwMFxIt4I7mKZ9YIqioymCzLq9gwQbooMDQaHWBfEbwrbw
qHyGO0aoSCqI3Haadr8faqU9GY/rOPNk3sgrDQoo//fb4hVC1CLQJ13hef4Y53CI
rU7m2Ys6xt0nUW7/vGT1M0NPAgMBAAGjQjBAMA4GA1UdDwEB/wQEAwIBBjAPBgNV
HRMBAf8EBTADAQH/MB0GA1UdDgQWBBR5tFnme7bl5AFzgAiIyBpY9umbbjANBgkq
hkiG9w0BAQsFAAOCAgEAVR9YqbyyqFDQDLHYGmkgJykIrGF1XIpu+ILlaS/V9lZL
ubhzEFnTIZd+50xx+7LSYK05qAvqFyFWhfFQDlnrzuBZ6brJFe+GnY+EgPbk6ZGQ
3BebYhtF8GaV0nxvwuo77x/Py9auJ/GpsMiu/X1+mvoiBOv/2X/qkSsisRcOj/KK
NFtY2PwByVS5uCbMiogziUwthDyC3+6WVwW6LLv3xLfHTjuCvjHIInNzktHCgKQ5
ORAzI4JMPJ+GslWYHb4phowim57iaztXOoJwTdwJx4nLCgdNbOhdjsnvzqvHu7Ur
TkXWStAmzOVyyghqpZXjFaH3pO3JLF+l+/+sKAIuvtd7u+Nxe5AW0wdeRlN8NwdC
jNPElpzVmbUq4JUagEiuTDkHzsxHpFKVK7q4+63SM1N95R1NbdWhscdCb+ZAJzVc
oyi3B43njTOQ5yOf+1CceWxG1bQVs5ZufpsMljq4Ui0/1lvh+wjChP4kqKOJ2qxq
4RgqsahDYVvTH9w7jXbyLeiNdd8XM2w9U/t7y0Ff/9yi0GE44Za4rF2LN9d11TPA
mRGunUHBcnWEvgJBQl9nJEiU0Zsnvgc/ubhPgXRR4Xq37Z0j4r7g1SgEEzwxA57d
emyPxgcYxn/eR44/KJ4EBs+lVDR3veyJm+kXQ99b21/+jh5Xos1AnX5iItreGCc=
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIICGzCCAaGgAwIBAgIQQdKd0XLq7qeAwSxs6S+HUjAKBggqhkjOPQQDAzBPMQsw
CQYDVQQGEwJVUzEpMCcGA1UEChMgSW50ZXJuZXQgU2VjdXJpdHkgUmVzZWFyY2gg
R3JvdXAxFTATBgNVBAMTDElTUkcgUm9vdCBYMjAeFw0yMDA5MDQwMDAwMDBaFw00
MDA5MTcxNjAwMDBaME8xCzAJBgNVBAYTAlVTMSkwJwYDVQQKEyBJbnRlcm5ldCBT
ZWN1cml0eSBSZXNlYXJjaCBHcm91cDEVMBMGA1UEAxMMSVNSRyBSb290IFgyMHYw
EAYHKoZIzj0CAQYFK4EEACIDYgAEzZvVn4CDCuwJSvMWSj5cz3es3mcFDR0HttwW
+1qLFNvicWDEukWVEYmO6gbf9yoWHKS5xcUy4APgHoIYOIvXRdgKam7mAHf7AlF9
ItgKbppbd9/w+kHsOdx1ymgHDB/qo0IwQDAOBgNVHQ8BAf8EBAMCAQYwDwYDVR0T
AQH/BAUwAwEB/zAdBgNVHQ4EFgQUfEKWrt5LSDv6kviejM9ti6lyN5UwCgYIKoZI
zj0EAwMDaAAwZQIwe3lORlCEwkSHRhtFcP9Ymd70/aTSVaYgLXTWNLxBo1BfASdW
tL4ndQavEi51mI38AjEAi/V3bNTIZargCyzuFJ0nN6T5U6VR5CmD1/iQMVtCnwr1
/q4AaOeMSQ+2b1tbFfLn
-----END CERTIFICATE-----
)PEM";

static WiFiClientSecure tlsClient;
static PubSubClient mqttClient(tlsClient);
static unsigned long lastReconnectAttempt = 0;
static volatile bool mqtt_connected_flag = false;

extern int ui_state;
extern bool force_redraw;

static time_t parse_iso8601_utc(const char* iso) {
  if (!iso || strlen(iso) < 19) return 0;
  int yr = 0, mo = 0, dy = 0, hr = 0, mn = 0, sc = 0;
  if (sscanf(iso, "%4d-%2d-%2dT%2d:%2d:%2d", &yr, &mo, &dy, &hr, &mn, &sc) != 6) {
    return 0;
  }
  int y = yr - (mo <= 2 ? 1 : 0);
  int era = (y >= 0 ? y : y - 399) / 400;
  unsigned yoe = (unsigned)(y - era * 400);
  unsigned doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + dy - 1;
  unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  long days = (long)era * 146097L + (long)doe - 719468L;
  return (time_t)days * 86400 + hr * 3600 + mn * 60 + sc;
}

void mqttCallback(char* topic, byte* payload, unsigned int length) {
  if (is_ota_active()) {
    Serial.println("[MQTT] Mode OTA aktif, pesan MQTT diabaikan sementara.");
    return;
  }

  Serial.print("[MQTT] Pesan diterima di topik: ");
  Serial.println(topic);

  JsonDocument doc;
  DeserializationError error = deserializeJson(doc, payload, length);

  if (error) {
    Serial.print("[MQTT] Error parsing JSON: ");
    Serial.println(error.c_str());
    return;
  }

  String eventName = doc["event"] | "";
  bool isQrEvent = (strcmp(topic, MQTT_TOPIC_QR) == 0) || (eventName == "qr");
  bool isPaidEvent = (strcmp(topic, MQTT_TOPIC_PAID) == 0) || (eventName == "paid");
  bool isFailedEvent = (eventName == "failed") || (eventName == "cancelled") || (eventName == "canceled");
  bool isExpiredEvent = (strcmp(topic, MQTT_TOPIC_EXPIRED) == 0) || (eventName == "expired") || isFailedEvent;

  static char last_paid_order[64] = "";

  if (isQrEvent) {
    const char* qr_str = doc["qr_string"] | "";
    if (qr_str[0] == '\0') {
      Serial.println("[MQTT] Payload QR tidak berisi qr_string.");
      return;
    }

    uint64_t nominal = 0;
    if (!doc["total_pay"].isNull()) {
      nominal = doc["total_pay"].as<uint64_t>();
    } else if (!doc["amount"].isNull()) {
      nominal = doc["amount"].as<uint64_t>();
    }

    const char* order_id = doc["order_id"] | "";
    const char* expires_at = doc["expires_at"] | "";
    time_t exp_epoch = parse_iso8601_utc(expires_at);

    if (exp_epoch > 0 && time(nullptr) >= exp_epoch) {
      Serial.println("[MQTT] QR dinamis sudah kedaluwarsa, diabaikan.");
      return;
    }

    if (order_id[0] != '\0' && strcmp(order_id, last_paid_order) != 0) {
      last_paid_order[0] = '\0';
    }

    Serial.printf("[MQTT] QR dinamis diterima (order=%s, nominal=%llu)\n",
                  order_id, (unsigned long long)nominal);
    set_dynamic_qr(qr_str, nominal, order_id, exp_epoch);
  } else if (isPaidEvent) {
    uint64_t nominal = 0;
    if (!doc["amount"].isNull()) {
      nominal = doc["amount"].as<uint64_t>();
    } else if (!doc["total_pay"].isNull()) {
      nominal = doc["total_pay"].as<uint64_t>();
    }

    uint64_t active_amt = 0;
    char order_buf[64] = "";
    get_active_qr_info(&active_amt, order_buf, sizeof(order_buf));
    if (nominal == 0) nominal = active_amt;

    const char* msg_order = doc["order_id"] | "";
    if (msg_order[0] != '\0') {
      strncpy(order_buf, msg_order, sizeof(order_buf) - 1);
      order_buf[sizeof(order_buf) - 1] = '\0';
    }

    if (order_buf[0] != '\0' && strcmp(order_buf, last_paid_order) == 0) {
      Serial.printf("[MQTT] Event paid duplikat untuk order %s diabaikan.\n", order_buf);
      return;
    }
    if (order_buf[0] != '\0') {
      strncpy(last_paid_order, order_buf, sizeof(last_paid_order) - 1);
      last_paid_order[sizeof(last_paid_order) - 1] = '\0';
    }

    const char* reason = doc["reason"] | "";
    if (reason[0] == '\0') reason = doc["message"] | "";
    if (reason[0] == '\0') reason = "Pembayaran Diterima";

    clear_dynamic_qr();

    if (nominal > 0) {
      Serial.printf("[MQTT] Pembayaran diterima, nominal: %llu -> Memicu audio\n",
                    (unsigned long long)nominal);
      play_payment_success(nominal);
    } else {
      Serial.println("[MQTT] Event paid diterima tetapi nominal 0.");
    }
    show_payment_result(true, nominal, reason, order_buf);
  } else if (isExpiredEvent) {
    uint64_t active_amt = 0;
    char active_order[64] = "";
    bool has_active_qr = get_active_qr_info(&active_amt, active_order, sizeof(active_order));
    if (!has_active_qr) {
      Serial.println("[MQTT] Event expired/gagal diabaikan karena tidak ada QR aktif.");
      return;
    }

    const char* msg_order = doc["order_id"] | "";
    if (msg_order[0] != '\0' && active_order[0] != '\0' && strcmp(msg_order, active_order) != 0) {
      Serial.printf("[MQTT] Event expired/gagal untuk order lain (%s != %s), diabaikan.\n", msg_order, active_order);
      return;
    }

    uint64_t nominal = 0;
    if (!doc["amount"].isNull()) {
      nominal = doc["amount"].as<uint64_t>();
    } else if (!doc["total_pay"].isNull()) {
      nominal = doc["total_pay"].as<uint64_t>();
    }
    if (nominal == 0) nominal = active_amt;

    char order_buf[64] = "";
    strncpy(order_buf, (msg_order[0] != '\0') ? msg_order : active_order, sizeof(order_buf) - 1);
    order_buf[sizeof(order_buf) - 1] = '\0';

    const char* reason = doc["reason"] | "";
    if (reason[0] == '\0') reason = doc["message"] | "";
    if (reason[0] == '\0') {
      if (eventName == "failed") reason = "Transaksi Gagal";
      else if (eventName == "cancelled" || eventName == "canceled") reason = "Transaksi Dibatalkan";
      else reason = "Waktu QR Habis";
    }

    Serial.printf("[MQTT] Pembayaran tidak berhasil (%s), menampilkan popup gagal.\n", reason);
    clear_dynamic_qr();
    play_payment_failed();
    show_payment_result(false, nominal, reason, order_buf);
  } else {
    Serial.println("[MQTT] Topik/event diabaikan.");
  }
}

void init_mqtt() {
  tlsClient.setCACert(QRISPAY_CA_CERT);
  mqttClient.setServer(MQTT_SERVER, MQTT_PORT);
  mqttClient.setBufferSize(2048);
  mqttClient.setKeepAlive(30);
  mqttClient.setCallback(mqttCallback);
  lastReconnectAttempt = 0;
  Serial.println("[MQTT] Inisialisasi MQTT TLS QrisPay selesai.");
}

static bool reconnectMqtt() {
  // Tunggu sampai waktu NTP tersinkronisasi agar validasi sertifikat TLS tidak gagal
  if (time(nullptr) < 1700000000) {
    Serial.println("[MQTT] Menunggu sinkronisasi waktu NTP sebelum konek TLS...");
    return false;
  }

  Serial.print("[MQTT] Menghubungkan TLS ke ");
  Serial.print(MQTT_SERVER);
  Serial.print(":");
  Serial.print(MQTT_PORT);
  Serial.print(" sebagai ");
  Serial.println(MQTT_CLIENT);

  // cleanSession = false (parameter ke-8 pada PubSubClient)
  bool connected = mqttClient.connect(
    MQTT_CLIENT,
    MQTT_USER,
    MQTT_PASS,
    nullptr,
    0,
    false,
    nullptr,
    false);

  if (connected) {
    Serial.println("[MQTT] Terhubung ke broker QrisPay!");
    if (mqttClient.subscribe(MQTT_TOPIC_QR, 1)) {
      Serial.print("[MQTT] Subscribe QoS 1 ke topik: ");
      Serial.println(MQTT_TOPIC_QR);
    }
    if (mqttClient.subscribe(MQTT_TOPIC_PAID, 1)) {
      Serial.print("[MQTT] Subscribe QoS 1 ke topik: ");
      Serial.println(MQTT_TOPIC_PAID);
    }
    if (mqttClient.subscribe(MQTT_TOPIC_EXPIRED, 1)) {
      Serial.print("[MQTT] Subscribe QoS 1 ke topik: ");
      Serial.println(MQTT_TOPIC_EXPIRED);
    }
    return true;
  } else {
    Serial.print("[MQTT] Gagal konek, state=");
    Serial.print(mqttClient.state());
    Serial.println(" (coba lagi 15 detik)");
    return false;
  }
}

void mqtt_loop() {
  if (is_ota_active()) {
    return;
  }
  if (WiFi.status() == WL_CONNECTED) {
    bool conn = mqttClient.connected();
    mqtt_connected_flag = conn;
    if (!conn) {
      unsigned long now = millis();
      if (now - lastReconnectAttempt >= 15000) {
        lastReconnectAttempt = now;
        if (reconnectMqtt()) {
          lastReconnectAttempt = 0;
          mqtt_connected_flag = true;
        }
      }
    } else {
      mqttClient.loop();
      mqtt_connected_flag = mqttClient.connected();
    }
  } else {
    mqtt_connected_flag = false;
  }
}

bool is_mqtt_connected() {
  return mqtt_connected_flag;
}