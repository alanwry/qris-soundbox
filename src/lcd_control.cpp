#include "lcd_control.h"
#include "config.h"
#include "button_control.h"
#include "web_server.h"
#include "audio_control.h"
#include "mqtt_client.h"
#include "ota_control.h"
#include "env_info.h"
#include <Arduino.h>
#include <SPI.h>
#include <WiFi.h>
#include <TFT_eSPI.h>
#include <TJpg_Decoder.h>
#include <LittleFS.h>
#include <Preferences.h>
#include "buzzer_control.h"
#include <time.h>
#include "qrcode_gen.h"

extern bool is_touchscreen;
extern volatile bool wifi_manual_disconnect;

TFT_eSPI tft = TFT_eSPI();
Preferences prefs;

// --- PALET WARNA UI MODERN GLOBAL ---
#define C_BG tft.color565(15, 23, 42)
#define C_BAR tft.color565(30, 41, 59)
#define C_SEL tft.color565(37, 99, 235)
#define C_TEXT tft.color565(248, 250, 252)
#define C_MUTED tft.color565(148, 163, 184)
#define C_DANGER tft.color565(225, 29, 72)
#define C_SUCCESS tft.color565(16, 185, 129)

const int pwmFreq = 5000;
const int pwmResolution = 8;
int lcd_brightness = 255;
int audio_volume = 100;

int ui_state = 0;
int last_ui_state = -1;
int menu_index = 0;
int menu_scroll = 0;
bool force_redraw = false;

bool is_scanning = false;
int16_t wifi_count = 0;
int16_t wifi_index = 0;
int16_t wifi_scroll = 0;

String selected_ssid = "";
String input_password = "";
const char* kb_pages[3] = {
  "abcdefghijklmnopqrstuvwxyz_-",
  "ABCDEFGHIJKLMNOPQRSTUVWXYZ.@",
  "1234567890!@#$%^&*()_-+=/:?."
};
int kb_page = 0;
int kb_idx = 0;

bool is_disconnect_popup = false;
bool is_connect_popup = false;
static bool connect_popup_open_wifi = false;

static uint16_t qris_src_w = 0;
static uint16_t qris_src_h = 0;
static int qris_dst_x = 0;
static int qris_dst_y = 0;
static uint16_t qris_dst_w = 0;
static uint16_t qris_dst_h = 0;

static portMUX_TYPE qr_mux = portMUX_INITIALIZER_UNLOCKED;
static bool dyn_qr_active = false;
static char dyn_qr_str[900] = "";
static uint64_t dyn_qr_amount = 0;
static char dyn_order_id[64] = "";
static time_t dyn_qr_expires = 0;
static uint8_t qr_modules[QRCODE_BUF_BYTES];
static unsigned long last_qr_footer_ms = 0;

static bool pay_popup_pending = false;
static bool pay_popup_active = false;
static bool pay_popup_saw_audio = false;
static bool pay_popup_success = false;
static uint64_t pay_popup_amount = 0;
static char pay_popup_reason[48] = "";
static char pay_popup_order[48] = "";
static unsigned long pay_popup_start_ms = 0;

static String format_rupiah(uint64_t val) {
  String s = String((unsigned long long)val);
  String out = "";
  int count = 0;
  for (int i = s.length() - 1; i >= 0; i--) {
    if (count > 0 && (count % 3) == 0) out = "." + out;
    out = s[i] + out;
    count++;
  }
  return "Rp " + out;
}

static void draw_dynamic_qr_footer(const char* order_id, time_t expires_epoch) {
  String footer = "";
  if (order_id[0] != '\0') {
    footer = String(order_id);
  }
  if (expires_epoch > 0) {
    long rem = (long)(expires_epoch - time(nullptr));
    if (rem < 0) rem = 0;
    char buf[16];
    sprintf(buf, "%02ld:%02ld", rem / 60, rem % 60);
    if (footer.length() > 0) footer += " | ";
    else footer = "Berlaku ";
    footer += buf;
  }
  if (footer.length() == 0) footer = "Scan QRIS";

  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(C_BAR, TFT_WHITE);
  tft.setTextPadding(230);
  tft.drawString(footer, 120, 305, 2);
  tft.setTextPadding(0);
  tft.setTextDatum(TL_DATUM);
}

void set_dynamic_qr(const char* qr_str, uint64_t amount, const char* order_id, time_t expires_epoch) {
  if (!qr_str || qr_str[0] == '\0') return;
  portENTER_CRITICAL(&qr_mux);
  strncpy(dyn_qr_str, qr_str, sizeof(dyn_qr_str) - 1);
  dyn_qr_str[sizeof(dyn_qr_str) - 1] = '\0';
  dyn_qr_amount = amount;
  if (order_id) {
    strncpy(dyn_order_id, order_id, sizeof(dyn_order_id) - 1);
    dyn_order_id[sizeof(dyn_order_id) - 1] = '\0';
  } else {
    dyn_order_id[0] = '\0';
  }
  dyn_qr_expires = expires_epoch;
  dyn_qr_active = true;
  pay_popup_pending = false;
  pay_popup_active = false;
  portEXIT_CRITICAL(&qr_mux);

  if (!is_ota_active()) {
    is_disconnect_popup = false;
    is_connect_popup = false;
    is_scanning = false;
    ui_state = 0;
    last_ui_state = -1;
    force_redraw = true;
  }
}

void clear_dynamic_qr() {
  portENTER_CRITICAL(&qr_mux);
  dyn_qr_active = false;
  dyn_qr_str[0] = '\0';
  dyn_qr_amount = 0;
  dyn_order_id[0] = '\0';
  dyn_qr_expires = 0;
  portEXIT_CRITICAL(&qr_mux);
}

bool get_active_qr_info(uint64_t* out_amount, char* out_order, size_t out_order_len) {
  portENTER_CRITICAL(&qr_mux);
  bool active = dyn_qr_active;
  if (out_amount) *out_amount = dyn_qr_amount;
  if (out_order && out_order_len > 0) {
    strncpy(out_order, dyn_order_id, out_order_len - 1);
    out_order[out_order_len - 1] = '\0';
  }
  portEXIT_CRITICAL(&qr_mux);
  return active;
}

void show_payment_result(bool success, uint64_t nominal, const char* reason, const char* order_id) {
  portENTER_CRITICAL(&qr_mux);
  pay_popup_success = success;
  pay_popup_amount = nominal;
  if (reason && reason[0] != '\0') {
    strncpy(pay_popup_reason, reason, sizeof(pay_popup_reason) - 1);
    pay_popup_reason[sizeof(pay_popup_reason) - 1] = '\0';
  } else {
    strncpy(pay_popup_reason, success ? "Pembayaran Diterima" : "Waktu QR Habis", sizeof(pay_popup_reason) - 1);
    pay_popup_reason[sizeof(pay_popup_reason) - 1] = '\0';
  }
  if (order_id && order_id[0] != '\0') {
    strncpy(pay_popup_order, order_id, sizeof(pay_popup_order) - 1);
    pay_popup_order[sizeof(pay_popup_order) - 1] = '\0';
  } else {
    pay_popup_order[0] = '\0';
  }
  pay_popup_pending = true;
  portEXIT_CRITICAL(&qr_mux);

  if (!is_ota_active()) {
    is_disconnect_popup = false;
    is_connect_popup = false;
    is_scanning = false;
    ui_state = 0;
    last_ui_state = -1;
    force_redraw = true;
  }
}

bool tft_output(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t* bitmap) {
  if (x < 0 || y < 0 || w == 0 || h == 0) return 0;

  if (qris_src_w == qris_dst_w && qris_src_h == qris_dst_h) {
    int16_t draw_y = qris_dst_y + y;
    if (draw_y >= tft.height()) return 0;
    tft.pushImage(qris_dst_x + x, draw_y, w, h, bitmap);
    return 1;
  }

  if (qris_src_w == 0 || qris_src_h == 0 || qris_dst_w == 0 || qris_dst_h == 0) return 0;

  static uint16_t line_buf[240];
  int dx_start = ((uint32_t)x * qris_dst_w + qris_src_w - 1) / qris_src_w;
  int dx_end = ((uint32_t)(x + w) * qris_dst_w + qris_src_w - 1) / qris_src_w;
  if (dx_end > qris_dst_w) dx_end = qris_dst_w;
  if (dx_end <= dx_start) return 1;

  int dy_start = ((uint32_t)y * qris_dst_h + qris_src_h - 1) / qris_src_h;
  int dy_end = ((uint32_t)(y + h) * qris_dst_h + qris_src_h - 1) / qris_src_h;
  if (dy_end > qris_dst_h) dy_end = qris_dst_h;
  if (dy_end <= dy_start) return 1;

  int out_w = dx_end - dx_start;
  if (out_w > 240) out_w = 240;

  for (int dy = dy_start; dy < dy_end; dy++) {
    int draw_y = qris_dst_y + dy;
    if (draw_y >= tft.height()) break;

    int sy = (uint32_t)dy * qris_src_h / qris_dst_h;
    int local_y = sy - y;
    if (local_y < 0) local_y = 0;
    else if (local_y >= h) local_y = h - 1;

    uint16_t* src_row = bitmap + (local_y * w);
    for (int i = 0; i < out_w; i++) {
      int dx = dx_start + i;
      int sx = (uint32_t)dx * qris_src_w / qris_dst_w;
      int local_x = sx - x;
      if (local_x < 0) local_x = 0;
      else if (local_x >= w) local_x = w - 1;
      line_buf[i] = src_row[local_x];
    }
    tft.pushImage(qris_dst_x + dx_start, draw_y, out_w, 1, line_buf);
  }
  return 1;
}

void init_lcd() {
  prefs.begin("settings", true);
  lcd_brightness = prefs.getInt("brightness", 255);
  audio_volume = prefs.getInt("volume", 100);
  prefs.end();

  ledcAttach(TFT_LED, pwmFreq, pwmResolution);
  ledcWrite(TFT_LED, lcd_brightness);

  tft.begin();
  tft.setRotation(0);
  tft.fillScreen(TFT_BLACK);

  TJpgDec.setSwapBytes(true);
  TJpgDec.setCallback(tft_output);
}

static bool hdr_force_wifi = true;
static char hdr_last_time[6] = "";
static int hdr_last_wifi_bars = -2;

void draw_wifi_indicator(int x, int y_center) {
  int state_bars = -1;
  if (WiFi.status() == WL_CONNECTED) {
    int rssi = WiFi.RSSI();
    state_bars = 1;
    if (rssi > -60) state_bars = 4;
    else if (rssi > -70) state_bars = 3;
    else if (rssi > -80) state_bars = 2;
  }

  if (!hdr_force_wifi && state_bars == hdr_last_wifi_bars) {
    return;
  }
  hdr_last_wifi_bars = state_bars;

  tft.fillRect(x - 5, y_center - 12, 35, 24, C_BAR);
  uint16_t dim_color = tft.color565(71, 85, 105);

  if (state_bars > 0) {
    for (int i = 0; i < 4; i++) {
      uint16_t color = (i < state_bars) ? C_TEXT : dim_color;
      int barHeight = (i + 1) * 3;
      tft.fillRect(x + (i * 6), y_center + 6 - barHeight, 4, barHeight, color);
    }
  } else {
    // Tampilan mirip bar sinyal laptop saat offline: bar gelap + silang merah
    for (int i = 0; i < 4; i++) {
      int barHeight = (i + 1) * 3;
      tft.fillRect(x + (i * 6), y_center + 6 - barHeight, 4, barHeight, dim_color);
    }
    int cx = x - 1;
    int cy = y_center - 7;
    tft.drawLine(cx, cy, cx + 6, cy + 6, C_DANGER);
    tft.drawLine(cx + 1, cy, cx + 6, cy + 5, C_DANGER);
    tft.drawLine(cx + 6, cy, cx, cy + 6, C_DANGER);
    tft.drawLine(cx + 5, cy, cx, cy + 5, C_DANGER);
  }
}

void draw_header(String title) {
  tft.fillRect(0, 0, 240, 32, C_BAR);
  tft.setTextFont(2);
  tft.setTextSize(1);
  tft.setTextColor(C_MUTED, C_BAR);
  tft.setTextDatum(MC_DATUM);
  tft.drawString(title, 120, 16);

  hdr_last_time[0] = '\0';
  hdr_force_wifi = true;

  tft.setTextDatum(ML_DATUM);
  tft.setTextColor(C_TEXT, C_BAR);
  struct tm timeinfo;
  if (WiFi.status() == WL_CONNECTED && getLocalTime(&timeinfo, 10)) {
    sprintf(hdr_last_time, "%02d:%02d", timeinfo.tm_hour, timeinfo.tm_min);
    tft.drawString(hdr_last_time, 12, 16);
  }
  draw_wifi_indicator(205, 16);
  hdr_force_wifi = false;
  tft.setTextDatum(TL_DATUM);
}

static void refresh_header_status() {
  tft.setTextFont(2);
  tft.setTextSize(1);

  char timeStr[6] = "";
  struct tm timeinfo;
  if (WiFi.status() == WL_CONNECTED && getLocalTime(&timeinfo, 0)) {
    sprintf(timeStr, "%02d:%02d", timeinfo.tm_hour, timeinfo.tm_min);
  }
  if (strcmp(timeStr, hdr_last_time) != 0) {
    tft.setTextDatum(ML_DATUM);
    tft.setTextColor(C_TEXT, C_BAR);
    tft.setTextPadding(42);
    tft.drawString(timeStr, 12, 16);
    tft.setTextPadding(0);
    strncpy(hdr_last_time, timeStr, sizeof(hdr_last_time));
  }

  draw_wifi_indicator(205, 16);
  tft.setTextDatum(TL_DATUM);
}

void display_qris() {
  ledcWrite(TFT_LED, lcd_brightness);

  bool has_dyn = false;
  char local_qr[900];
  uint64_t local_amount = 0;
  char local_order[64];
  time_t local_exp = 0;

  portENTER_CRITICAL(&qr_mux);
  if (dyn_qr_active) {
    has_dyn = true;
    strncpy(local_qr, dyn_qr_str, sizeof(local_qr));
    local_amount = dyn_qr_amount;
    strncpy(local_order, dyn_order_id, sizeof(local_order));
    local_exp = dyn_qr_expires;
  }
  portEXIT_CRITICAL(&qr_mux);

  if (has_dyn) {
    if (local_exp > 0 && time(nullptr) >= local_exp) {
      clear_dynamic_qr();
      has_dyn = false;
    } else {
      int qr_size = qrcode_generate(local_qr, qr_modules, sizeof(qr_modules));
      if (qr_size > 0) {
        tft.fillScreen(TFT_WHITE);

        String nominalStr = format_rupiah(local_amount);
        tft.setTextDatum(MC_DATUM);
        tft.setTextColor(TFT_BLACK, TFT_WHITE);
        int fontNum = (nominalStr.length() <= 13) ? 4 : 2;
        tft.drawString(nominalStr, 120, 22, fontNum);

        int max_qr_px = 232;
        int mod_px = max_qr_px / qr_size;
        if (mod_px < 1) mod_px = 1;
        int qr_px = qr_size * mod_px;
        int qr_x = (tft.width() - qr_px) / 2;
        int qr_y = 44 + (244 - qr_px) / 2;

        for (int row = 0; row < qr_size; row++) {
          int col = 0;
          while (col < qr_size) {
            if (qrcode_get_module(qr_modules, qr_size, col, row)) {
              int start_col = col;
              while (col < qr_size && qrcode_get_module(qr_modules, qr_size, col, row)) {
                col++;
              }
              tft.fillRect(qr_x + start_col * mod_px, qr_y + row * mod_px, (col - start_col) * mod_px, mod_px, TFT_BLACK);
            } else {
              col++;
            }
          }
        }

        draw_dynamic_qr_footer(local_order, local_exp);
        last_qr_footer_ms = millis();
        return;
      } else {
        Serial.println("[QR] Gagal generate QR Code dari qr_string.");
        clear_dynamic_qr();
      }
    }
  }

  String qris_path = "/qris.jpg";

  if (LittleFS.exists(qris_path)) {
    File f = LittleFS.open(qris_path, "r");
    size_t fileSize = f.size();
    f.close();

    if (fileSize < 1000) {
      tft.fillScreen(TFT_BLACK);
      tft.setTextColor(C_DANGER, TFT_BLACK);
      tft.setTextDatum(MC_DATUM);
      tft.drawString("IMAGE ERROR", 120, 140, 2);
      return;
    }

    uint16_t w = 0, h = 0;
    TJpgDec.getFsJpgSize(&w, &h, qris_path.c_str(), LittleFS);
    if (w == 0 || h == 0) {
      tft.fillScreen(TFT_BLACK);
      tft.setTextColor(C_DANGER, TFT_BLACK);
      tft.setTextDatum(MC_DATUM);
      tft.drawString("IMAGE ERROR", 120, 140, 2);
      return;
    }

    int max_w = tft.width();
    int max_h = tft.height();
    if ((uint32_t)w * max_h >= (uint32_t)h * max_w) {
      qris_dst_w = max_w;
      qris_dst_h = max(1, (int)((uint32_t)h * max_w / w));
    } else {
      qris_dst_h = max_h;
      qris_dst_w = max(1, (int)((uint32_t)w * max_h / h));
    }

    uint8_t scale = 1;
    while (scale < 8 && (w / (scale * 2) >= qris_dst_w) && (h / (scale * 2) >= qris_dst_h)) {
      scale *= 2;
    }
    TJpgDec.setJpgScale(scale);

    qris_src_w = max(1, (int)(w / scale));
    qris_src_h = max(1, (int)(h / scale));
    qris_dst_x = (max_w - qris_dst_w) / 2;
    qris_dst_y = (max_h - qris_dst_h) / 2;

    tft.fillScreen(TFT_WHITE);
    TJpgDec.drawFsJpg(0, 0, qris_path.c_str(), LittleFS);
  } else {
    tft.fillScreen(TFT_BLACK);
    tft.setTextColor(C_TEXT, TFT_BLACK);
    tft.setTextDatum(MC_DATUM);
    tft.drawString("No QRIS Barcode", 120, 130, 2);
    tft.setTextColor(C_MUTED, TFT_BLACK);
    tft.drawString("Press BACK for menu", 120, 155, 2);
    tft.drawString("then Upload Barcode", 120, 175, 2);
  }
}

// ==========================================
// HALAMAN 1: MENU UTAMA
// ==========================================
void draw_menu() {
  static int drawn_scroll = -1;
  static int drawn_index = -1;

  if (ui_state != last_ui_state) {
    tft.fillScreen(C_BG);
    draw_header("MAIN MENU");
    drawn_scroll = -1;
    drawn_index = -1;
  }

  const int menu_count = 7;
  String menu_items[menu_count] = {
    "WiFi Settings",
    "Speaker Volume",
    "Display Brightness",
    "Upload Barcode",
    "Device Status",
    "Update Firmware",
    "System Reset"
  };
  tft.setTextFont(2);
  tft.setTextDatum(ML_DATUM);

  for (int i = 0; i < 5; i++) {
    int list_idx = menu_scroll + i;
    int x = 12, y = 45 + (i * 48), w = 216, h = 40;

    if (list_idx < menu_count) {
      bool is_selected = (list_idx == menu_index);

      bool need_redraw = (drawn_scroll != menu_scroll) || (drawn_index == -1) || (is_selected && drawn_index != list_idx) || (!is_selected && drawn_index == list_idx);

      if (need_redraw) {
        if (is_selected) {
          tft.fillRoundRect(x, y, w, h, 8, C_SEL);
          tft.setTextColor(C_TEXT, C_SEL);
        } else {
          tft.fillRoundRect(x, y, w, h, 8, C_BAR);
          tft.setTextColor(C_MUTED, C_BAR);
        }
        tft.drawString(menu_items[list_idx], x + 15, y + (h / 2));
      }
    } else {
      if (drawn_scroll != menu_scroll) {
        tft.fillRect(x, y, w, h, C_BG);
      }
    }
  }
  drawn_scroll = menu_scroll;
  drawn_index = menu_index;
}

// ==========================================
// HALAMAN 2: WIFI SCANNER
// ==========================================
static int wifi_scan_step = 0;
static unsigned long wifi_scan_last_ms = 0;

static void draw_wifi_scan_anim() {
  const char* dots[4] = { "", ".", "..", "..." };
  tft.setTextDatum(MC_DATUM);
  tft.setTextFont(2);
  tft.setTextColor(C_TEXT, C_BG);
  tft.setTextPadding(180);
  tft.drawString(String("Scanning Wi-Fi") + dots[wifi_scan_step % 4], 120, 145);
  tft.setTextPadding(0);

  // Animasi bar sinyal berdenyut saat memindai jaringan
  int active_bar = wifi_scan_step % 4;
  uint16_t dim_color = tft.color565(51, 65, 85);
  for (int i = 0; i < 4; i++) {
    int bh = (i + 1) * 5;
    int bx = 102 + (i * 10);
    int by = 188 - bh;
    tft.fillRoundRect(bx, by, 6, bh, 2, (i <= active_bar) ? C_SEL : dim_color);
  }
  tft.setTextDatum(TL_DATUM);
  wifi_scan_step = (wifi_scan_step + 1) % 4;
}

void draw_wifi_scanner() {
  static int drawn_w_scroll = -1;
  static int drawn_w_index = -1;
  static bool drawn_scanning = false;
  static String drawn_conn_ssid = "";

  if (ui_state != last_ui_state) {
    tft.fillScreen(C_BG);
    draw_header("WIFI NETWORKS");
    drawn_w_scroll = -1;
    drawn_w_index = -1;
    drawn_scanning = false;
    drawn_conn_ssid = "";
  }

  tft.setTextDatum(ML_DATUM);
  tft.setTextFont(2);

  if (is_scanning) {
    if (!drawn_scanning) {
      wifi_scan_step = 0;
      wifi_scan_last_ms = millis();
      draw_wifi_scan_anim();
      drawn_scanning = true;
    }
    return;
  }

  if (drawn_scanning) {
    tft.fillRect(0, 40, 240, 280, C_BG);
    drawn_w_scroll = -1;
    drawn_scanning = false;
  }

  String cur_conn_ssid = (WiFi.status() == WL_CONNECTED) ? WiFi.SSID() : "";

  if (wifi_count == 0) {
    tft.setTextColor(C_DANGER, C_BG);
    tft.setTextDatum(MC_DATUM);
    tft.setTextPadding(200);
    tft.drawString("No Networks Found", 120, 160);
    tft.setTextPadding(0);
  } else {
    for (int i = 0; i < 5; i++) {
      int list_idx = wifi_scroll + i;
      int x = 12, y = 45 + (i * 48), w = 216, h = 40;

      if (list_idx < wifi_count) {
        String ssid = WiFi.SSID(list_idx);
        bool is_selected = (list_idx == wifi_index);
        bool is_current = (cur_conn_ssid.length() > 0 && cur_conn_ssid == ssid);
        bool conn_changed = (cur_conn_ssid != drawn_conn_ssid) && (ssid == cur_conn_ssid || ssid == drawn_conn_ssid);
        bool need_redraw = (drawn_w_scroll != wifi_scroll) || (drawn_w_index == -1) || (is_selected && drawn_w_index != list_idx) || (!is_selected && drawn_w_index == list_idx) || conn_changed;

        if (need_redraw) {
          int max_len = is_current ? 16 : 20;
          if (ssid.length() > max_len) ssid = ssid.substring(0, max_len) + "..";

          if (is_selected) tft.fillRoundRect(x, y, w, h, 6, C_SEL);
          else tft.fillRoundRect(x, y, w, h, 6, C_BAR);

          if (is_current && !is_selected) tft.setTextColor(C_SUCCESS);
          else tft.setTextColor(C_TEXT);

          tft.drawString(ssid, x + 12, y + (h / 2));

          tft.setTextDatum(MR_DATUM);
          if (is_current) {
            tft.setTextColor(C_SUCCESS);
            tft.drawString("Connected", x + w - 12, y + (h / 2));
          } else if (WiFi.encryptionType(list_idx) != WIFI_AUTH_OPEN) {
            tft.setTextColor(is_selected ? C_TEXT : C_MUTED);
            tft.drawString("*", x + w - 12, y + (h / 2) + 2);
          }
          tft.setTextDatum(ML_DATUM);
        }
      } else {
        if (drawn_w_scroll != wifi_scroll) {
          tft.fillRect(x, y, w, h, C_BG);
        }
      }
    }
    drawn_w_scroll = wifi_scroll;
    drawn_w_index = wifi_index;
    drawn_conn_ssid = cur_conn_ssid;
  }
}

// ==========================================
// HALAMAN 3: KEYBOARD PASSWORD (GRID VISUAL)
// ==========================================
static void draw_kb_tabs(int active_page) {
  const char* tab_labels[3] = { "abc", "ABC", "123/#" };
  for (int t = 0; t < 3; t++) {
    int tx = 10 + (t * 75);
    bool is_act = (t == active_page);
    uint16_t bg = is_act ? C_SEL : C_BAR;
    uint16_t fg = is_act ? C_TEXT : C_MUTED;
    tft.fillRoundRect(tx, 90, 70, 22, 6, bg);
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(fg, bg);
    tft.drawString(tab_labels[t], tx + 35, 101, 2);
  }
}

static void draw_kb_item(int idx, int page, bool selected) {
  if (idx < 0 || idx >= 32) return;

  if (idx < 28) {
    int row = idx / 7;
    int col = idx % 7;
    int x = 10 + (col * 32);
    int y = 120 + (row * 36);
    uint16_t bg = selected ? C_SEL : C_BAR;
    tft.fillRoundRect(x, y, 29, 32, 5, bg);
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(C_TEXT, bg);
    char ch[2] = { kb_pages[page][idx], '\0' };
    tft.drawString(ch, x + 14, y + 16, 2);
    return;
  }

  static const int act_x[4] = { 10, 64, 120, 174 };
  static const int act_w[4] = { 50, 52, 50, 56 };
  int a = idx - 28;
  const char* mode_next[3] = { "ABC", "123", "abc" };
  const char* label = (a == 0) ? mode_next[page] : (a == 1 ? "SPC" : (a == 2 ? "DEL" : "JOIN"));

  uint16_t bg = selected ? C_SEL : (a == 3 ? C_SUCCESS : C_BAR);
  tft.fillRoundRect(act_x[a], 266, act_w[a], 32, 6, bg);
  if (selected) {
    tft.drawRoundRect(act_x[a], 266, act_w[a], 32, 6, C_TEXT);
  }
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(C_TEXT, bg);
  tft.drawString(label, act_x[a] + (act_w[a] / 2), 282, 2);
}

void draw_keyboard() {
  static int drawn_kb_idx = -1;
  static int drawn_kb_page = -1;
  static String drawn_pwd = "";
  static bool pwd_init = false;

  if (ui_state != last_ui_state) {
    tft.fillScreen(C_BG);
    draw_header("PASSWORD");

    String ssid_lbl = "WiFi: " + selected_ssid;
    if (ssid_lbl.length() > 28) ssid_lbl = ssid_lbl.substring(0, 26) + "..";
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(C_MUTED, C_BG);
    tft.drawString(ssid_lbl, 120, 42, 2);

    tft.fillRoundRect(10, 54, 220, 30, 6, C_BAR);

    tft.setTextFont(1);
    tft.setTextColor(C_MUTED, C_BG);
    tft.drawString("OK:Type  BACK:Del  Hold OK:Join", 120, 310);

    drawn_kb_idx = -1;
    drawn_kb_page = -1;
    drawn_pwd = "";
    pwd_init = false;
  }

  if (!pwd_init || input_password != drawn_pwd) {
    tft.fillRoundRect(10, 54, 220, 30, 6, C_BAR);
    String vis = input_password;
    if (vis.length() > 22) {
      vis = ".." + vis.substring(vis.length() - 20);
    }
    vis += "_";
    tft.setTextDatum(ML_DATUM);
    tft.setTextColor(C_TEXT, C_BAR);
    tft.drawString(vis, 18, 69, 2);
    drawn_pwd = input_password;
    pwd_init = true;
  }

  if (drawn_kb_page != kb_page) {
    draw_kb_tabs(kb_page);
    for (int i = 0; i < 32; i++) {
      draw_kb_item(i, kb_page, i == kb_idx);
    }
    drawn_kb_page = kb_page;
    drawn_kb_idx = kb_idx;
  } else if (drawn_kb_idx != kb_idx) {
    if (drawn_kb_idx >= 0) draw_kb_item(drawn_kb_idx, kb_page, false);
    draw_kb_item(kb_idx, kb_page, true);
    drawn_kb_idx = kb_idx;
  }
  tft.setTextFont(2);
  tft.setTextDatum(TL_DATUM);
}

// ==========================================
// HALAMAN 4: KECERAHAN (PROFESIONAL & BEBAS KEDIP)
// ==========================================
void draw_brightness() {
  static int last_bw = -1;
  if (ui_state != last_ui_state) {
    tft.fillScreen(C_BG);
    draw_header("BRIGHTNESS");
    tft.fillRoundRect(20, 120, 200, 30, 15, C_BAR);
    last_bw = -1;
  }

  int percentage = map(lcd_brightness, 5, 255, 0, 100);
  int barWidth = map(lcd_brightness, 5, 255, 0, 192);

  if (barWidth != last_bw) {
    if (last_bw != -1 && barWidth < last_bw) {
      // Menghapus sisa ekor saat menyusut. Pakai fillRect karena menyatu sempurna dgn background C_BAR
      int erase_x = 24 + barWidth;
      if (barWidth == 0) erase_x = 24;
      int clear_start = erase_x - 12;  // Mundur 12px untuk menghapus sisa lengkungan lama
      if (clear_start < 24) clear_start = 24;
      int clear_width = (last_bw - barWidth) + 13;
      tft.fillRect(clear_start, 124, clear_width, 22, C_BAR);
    }

    // Gambar bagian biru SELALU MEMBULAT Profesional
    if (barWidth > 0) {
      tft.fillRoundRect(24, 124, barWidth, 22, 11, C_SEL);
    }

    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(C_TEXT, C_BG);
    tft.setTextPadding(80);
    tft.drawString(String(percentage) + "%", 120, 180, 4);
    tft.setTextPadding(0);

    last_bw = barWidth;
  }
}

// ==========================================
// HALAMAN 5: RESET CONFIRMATION
// ==========================================
void draw_reset_confirm() {
  if (ui_state != last_ui_state) {
    tft.fillScreen(C_BG);

    tft.fillRoundRect(16, 60, 208, 200, 12, C_BAR);
    tft.fillRoundRect(16, 60, 208, 40, 12, C_DANGER);
    tft.fillRect(16, 80, 208, 20, C_DANGER);

    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(C_TEXT, C_DANGER);
    tft.drawString("WARNING", 120, 80, 2);

    tft.setTextColor(C_TEXT, C_BAR);
    tft.drawString("Reset System?", 120, 130, 2);
    tft.setTextColor(C_MUTED, C_BAR);
    tft.drawString("All data will be lost", 120, 155, 2);

    tft.fillRoundRect(60, 190, 120, 36, 6, C_DANGER);
    tft.setTextColor(C_TEXT, C_DANGER);
    tft.drawString("CONFIRM", 120, 208, 2);
  }
}

// ==========================================
// HALAMAN 6: UPLOAD GUIDE
// ==========================================
void draw_upload_guide() {
  static int drawn_wifi_st = -1;
  static String drawn_ip = "";

  if (ui_state != last_ui_state) {
    tft.fillScreen(C_BG);
    draw_header("UPLOAD BARCODE");
    tft.fillRoundRect(12, 50, 216, 210, 8, C_BAR);
    drawn_wifi_st = -1;
    drawn_ip = "";
  }

  int cur_st = (WiFi.status() == WL_CONNECTED) ? 1 : 0;
  String cur_ip = cur_st ? WiFi.localIP().toString() : "";
  if (cur_st == drawn_wifi_st && cur_ip == drawn_ip) return;

  tft.fillRoundRect(12, 50, 216, 210, 8, C_BAR);
  tft.setTextDatum(MC_DATUM);

  if (cur_st) {
    tft.setTextColor(C_MUTED, C_BAR);
    tft.drawString("Connect to same Wi-Fi and", 120, 90, 2);
    tft.drawString("access this IP address:", 120, 115, 2);

    tft.fillRoundRect(30, 150, 180, 44, 8, C_SEL);
    tft.setTextColor(C_TEXT, C_SEL);
    tft.drawString(cur_ip, 120, 172, 2);
  } else {
    tft.setTextColor(C_DANGER, C_BAR);
    tft.drawString("Wi-Fi Disconnected", 120, 140, 2);
    tft.setTextColor(C_MUTED, C_BAR);
    tft.drawString("Connect to Wi-Fi first", 120, 165, 2);
  }
  tft.setTextDatum(TL_DATUM);
  drawn_wifi_st = cur_st;
  drawn_ip = cur_ip;
}

// ==========================================
// HALAMAN 7: SPEAKER VOLUME (PROFESIONAL & BEBAS KEDIP)
// ==========================================
void draw_volume() {
  static int last_vw = -1;
  if (ui_state != last_ui_state) {
    tft.fillScreen(C_BG);
    draw_header("SPEAKER VOLUME");
    tft.fillRoundRect(20, 120, 200, 30, 15, C_BAR);
    last_vw = -1;
  }

  int percentage = audio_volume;
  int barWidth = map(audio_volume, 0, 100, 0, 192);

  if (barWidth != last_vw) {
    if (last_vw != -1 && barWidth < last_vw) {
      int erase_x = 24 + barWidth;
      if (barWidth == 0) erase_x = 24;
      int clear_start = erase_x - 12;
      if (clear_start < 24) clear_start = 24;
      int clear_width = (last_vw - barWidth) + 13;
      tft.fillRect(clear_start, 124, clear_width, 22, C_BAR);
    }

    // Gambar bagian biru SELALU MEMBULAT Profesional
    if (barWidth > 0) {
      tft.fillRoundRect(24, 124, barWidth, 22, 11, C_SEL);
    }

    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(C_TEXT, C_BG);
    tft.setTextPadding(80);
    tft.drawString(String(percentage) + "%", 120, 180, 4);
    tft.setTextPadding(0);

    last_vw = barWidth;
  }
}

static void draw_status_card_frame(int y, const char* label) {
  tft.fillRoundRect(12, y, 216, 32, 6, C_BAR);
  tft.setTextColor(C_MUTED, C_BAR);
  tft.setTextDatum(ML_DATUM);
  tft.drawString(label, 22, y + 16, 2);
}

static void draw_status_card_value(int y, const String& value, uint16_t val_color) {
  tft.setTextColor(val_color, C_BAR);
  tft.setTextDatum(MR_DATUM);
  tft.setTextPadding(112);
  tft.drawString(value, 218, y + 16, 2);
  tft.setTextPadding(0);
}

void draw_device_status() {
  static String drawn_vals[7];
  static uint16_t drawn_cols[7];
  const int y_start = 42;
  const int y_step = 38;

  if (ui_state != last_ui_state) {
    tft.fillScreen(C_BG);
    draw_header("DEVICE STATUS");

    const char* labels[7] = {
      "Device ID:", "FW Version:", "MQTT Broker:", "QRIS Type:",
      "Date:", "Location:", "Temp:"
    };
    for (int i = 0; i < 7; i++) {
      draw_status_card_frame(y_start + (i * y_step), labels[i]);
      drawn_vals[i] = "";
      drawn_cols[i] = 0;
    }
  }

  String vals[7];
  uint16_t cols[7];

  vals[0] = MQTT_USER;
  cols[0] = C_TEXT;

  vals[1] = get_fw_version();
  cols[1] = C_TEXT;

  bool mqtt_ok = is_mqtt_connected();
  vals[2] = mqtt_ok ? "Connected" : "Disconnected";
  cols[2] = mqtt_ok ? C_SUCCESS : C_DANGER;

  vals[3] = "Dynamic QRIS";
  cols[3] = C_TEXT;

  struct tm timeinfo;
  if (WiFi.status() == WL_CONNECTED && getLocalTime(&timeinfo, 0)) {
    char dbuf[16];
    sprintf(dbuf, "%02d-%02d-%04d", timeinfo.tm_mday, timeinfo.tm_mon + 1, timeinfo.tm_year + 1900);
    vals[4] = dbuf;
    cols[4] = C_TEXT;
  } else {
    vals[4] = "No Data";
    cols[4] = C_MUTED;
  }

  char loc_buf[48];
  get_env_location(loc_buf, sizeof(loc_buf));
  vals[5] = loc_buf;
  if (vals[5].length() > 17) vals[5] = vals[5].substring(0, 15) + "..";
  cols[5] = (vals[5] == "No Data" || vals[5] == "Loading...") ? C_MUTED : C_TEXT;

  char temp_buf[24];
  get_env_temp(temp_buf, sizeof(temp_buf));
  vals[6] = temp_buf;
  cols[6] = (vals[6] == "No Data" || vals[6] == "Loading...") ? C_MUTED : C_TEXT;

  for (int i = 0; i < 7; i++) {
    if (vals[i] != drawn_vals[i] || cols[i] != drawn_cols[i]) {
      draw_status_card_value(y_start + (i * y_step), vals[i], cols[i]);
      drawn_vals[i] = vals[i];
      drawn_cols[i] = cols[i];
    }
  }
  tft.setTextDatum(TL_DATUM);
}

// ==========================================
// HALAMAN 9: UPDATE FIRMWARE (OTA)
// ==========================================
static int ota_wait_step = 0;
static unsigned long ota_wait_last_ms = 0;
static unsigned long ota_auth_warn_until = 0;
static int ota_last_pct = -1;
static int ota_last_bar_w = -1;
static int ota_anim_pos = 0;
static int ota_anim_dir = 1;
static unsigned long ota_last_anim_ms = 0;

static bool ota_need_dots_clear = false;

void draw_ota_waiting_anim() {
  if (WiFi.status() != WL_CONNECTED) return;

  const char* dots[4] = { "", ".", "..", "..." };
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(C_SUCCESS, C_BAR);
  tft.setTextPadding(180);
  tft.drawString(String("Waiting Packet") + dots[ota_wait_step % 4], 120, 62, 2);
  tft.setTextPadding(0);

  if (ota_need_dots_clear) {
    tft.fillRect(16, 74, 208, 22, C_BAR);
    ota_need_dots_clear = false;
  }
  for (int i = 0; i < 4; i++) {
    int cx = 96 + (i * 16);
    uint16_t col = (i == (ota_wait_step % 4)) ? C_SEL : C_BG;
    tft.fillCircle(cx, 84, 4, col);
  }
  tft.setTextDatum(TL_DATUM);

  ota_wait_step = (ota_wait_step + 1) % 4;
}

void draw_update_firmware() {
  if (ui_state != last_ui_state) {
    tft.fillScreen(C_BG);
    draw_header("UPDATE FIRMWARE");
    ota_wait_step = 0;
    ota_wait_last_ms = millis();
    ota_auth_warn_until = 0;
    ota_need_dots_clear = false;

    if (WiFi.status() == WL_CONNECTED) {
      // Card 1: Status Waiting Packet
      tft.fillRoundRect(12, 44, 216, 56, 8, C_BAR);
      draw_ota_waiting_anim();

      // Card 2: Hostname & IP:Port
      tft.fillRoundRect(12, 110, 216, 66, 8, C_BAR);
      tft.setTextDatum(ML_DATUM);
      tft.setTextColor(C_MUTED, C_BAR);
      tft.drawString("Host:", 22, 128, 2);
      tft.drawString("IP:", 22, 156, 2);

      tft.setTextDatum(MR_DATUM);
      tft.setTextColor(C_TEXT, C_BAR);
      tft.drawString(String(get_ota_hostname()) + ".local", 218, 128, 2);
      tft.drawString(WiFi.localIP().toString() + ":" + String(get_ota_port()), 218, 156, 2);

      // Card 3: OTA Password
      tft.fillRoundRect(12, 186, 216, 68, 8, C_SEL);
      tft.setTextDatum(MC_DATUM);
      tft.setTextColor(C_TEXT, C_SEL);
      tft.drawString("OTA Password", 120, 204, 2);
      const char* pwd = get_ota_password();
      int pwd_font = (strlen(pwd) <= 10) ? 4 : 2;
      tft.drawString(pwd, 120, 232, pwd_font);

      // Footer
      tft.setTextColor(C_MUTED, C_BG);
      tft.drawString("Upload via Arduino IDE", 120, 276, 2);
      tft.drawString("Press BACK to cancel", 120, 298, 2);
    } else {
      tft.fillRoundRect(12, 50, 216, 210, 8, C_BAR);
      tft.setTextDatum(MC_DATUM);
      tft.setTextColor(C_DANGER, C_BAR);
      tft.drawString("Wi-Fi Disconnected", 120, 135, 2);
      tft.setTextColor(C_MUTED, C_BAR);
      tft.drawString("Connect to Wi-Fi first", 120, 162, 2);

      tft.setTextColor(C_MUTED, C_BG);
      tft.drawString("Press BACK to cancel", 120, 292, 2);
    }
    tft.setTextDatum(TL_DATUM);
  }
}

void draw_ota_transfer_start() {
  ota_last_pct = -1;
  ota_last_bar_w = -1;
  ota_anim_pos = 0;
  ota_anim_dir = 1;
  ota_last_anim_ms = millis();

  if (spi_mutex != NULL) xSemaphoreTake(spi_mutex, portMAX_DELAY);

  tft.fillScreen(C_BG);
  draw_header("UPDATING FIRMWARE");

  tft.fillRoundRect(12, 48, 216, 236, 12, C_BAR);

  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(C_TEXT, C_BAR);
  tft.drawString("Receiving Packet...", 120, 76, 2);

  // Track animasi transfer
  tft.fillRoundRect(30, 102, 180, 14, 7, C_BG);
  tft.fillRoundRect(33, 105, 42, 8, 4, C_SEL);

  // Track progress bar utama
  tft.fillRoundRect(24, 156, 192, 26, 13, C_BG);

  tft.setTextColor(C_TEXT, C_BAR);
  tft.drawString("0%", 120, 208, 4);

  tft.setTextColor(C_MUTED, C_BAR);
  tft.drawString("Starting transfer...", 120, 238, 2);

  tft.setTextColor(tft.color565(245, 158, 11), C_BAR);
  tft.drawString("Do not power off!", 120, 266, 2);

  tft.setTextDatum(TL_DATUM);

  if (spi_mutex != NULL) xSemaphoreGive(spi_mutex);
}

void draw_ota_transfer_progress(unsigned int progress, unsigned int total) {
  int pct = (total > 0) ? (int)((progress * 100ULL) / total) : 0;
  if (pct > 100) pct = 100;
  int bar_w = (total > 0) ? (int)((progress * 186ULL) / total) : 0;
  if (bar_w > 186) bar_w = 186;

  unsigned long now = millis();
  bool anim_due = (now - ota_last_anim_ms >= 80);
  bool bar_due = (pct != ota_last_pct || bar_w != ota_last_bar_w);
  if (!anim_due && !bar_due) return;

  if (spi_mutex != NULL) xSemaphoreTake(spi_mutex, portMAX_DELAY);

  if (anim_due) {
    ota_last_anim_ms = now;
    tft.fillRoundRect(30, 102, 180, 14, 7, C_BG);
    ota_anim_pos += (ota_anim_dir * 12);
    if (ota_anim_pos >= 132) {
      ota_anim_pos = 132;
      ota_anim_dir = -1;
    } else if (ota_anim_pos <= 0) {
      ota_anim_pos = 0;
      ota_anim_dir = 1;
    }
    tft.fillRoundRect(33 + ota_anim_pos, 105, 42, 8, 4, C_SEL);
  }

  if (bar_due) {
    if (bar_w >= 18) {
      tft.fillRoundRect(27, 159, bar_w, 20, 10, C_SEL);
    } else if (bar_w > 0) {
      tft.fillRoundRect(27, 159, 18, 20, 10, C_SEL);
    }

    if (pct != ota_last_pct) {
      tft.setTextDatum(MC_DATUM);
      tft.setTextColor(C_TEXT, C_BAR);
      tft.setTextPadding(80);
      tft.drawString(String(pct) + "%", 120, 208, 4);

      if (total > 0) {
        unsigned int kb_done = progress / 1024U;
        unsigned int kb_total = total / 1024U;
        tft.setTextColor(C_MUTED, C_BAR);
        tft.setTextPadding(180);
        tft.drawString(String(kb_done) + " / " + String(kb_total) + " KB", 120, 238, 2);
      }
      tft.setTextPadding(0);
      tft.setTextDatum(TL_DATUM);
      ota_last_pct = pct;
    }
    ota_last_bar_w = bar_w;
  }

  if (spi_mutex != NULL) xSemaphoreGive(spi_mutex);
}

void draw_ota_transfer_end() {
  if (spi_mutex != NULL) xSemaphoreTake(spi_mutex, portMAX_DELAY);

  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(C_SUCCESS, C_BAR);
  tft.setTextPadding(190);
  tft.drawString("Update Complete!", 120, 76, 2);
  tft.setTextPadding(0);

  tft.fillRoundRect(30, 102, 180, 14, 7, C_BG);
  tft.fillRoundRect(33, 105, 174, 8, 4, C_SUCCESS);

  tft.fillRoundRect(27, 159, 186, 20, 10, C_SUCCESS);

  tft.setTextColor(C_SUCCESS, C_BAR);
  tft.setTextPadding(80);
  tft.drawString("100%", 120, 208, 4);

  tft.setTextColor(C_TEXT, C_BAR);
  tft.setTextPadding(180);
  tft.drawString("Restarting device...", 120, 266, 2);
  tft.setTextPadding(0);
  tft.setTextDatum(TL_DATUM);

  if (spi_mutex != NULL) xSemaphoreGive(spi_mutex);
}

void draw_ota_notice(const char* title, bool redraw_full_page) {
  if (spi_mutex != NULL) xSemaphoreTake(spi_mutex, portMAX_DELAY);

  if (redraw_full_page) {
    last_ui_state = -1;
    draw_update_firmware();
    last_ui_state = ui_state;
  }

  ota_auth_warn_until = millis() + 4000;
  ota_need_dots_clear = true;
  tft.fillRoundRect(12, 44, 216, 56, 8, C_BAR);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(C_DANGER, C_BAR);
  tft.drawString(title ? title : "OTA Error!", 120, 62, 2);
  tft.setTextColor(C_MUTED, C_BAR);
  tft.drawString("Upload again in Arduino IDE", 120, 82, 2);
  tft.setTextDatum(TL_DATUM);

  if (spi_mutex != NULL) xSemaphoreGive(spi_mutex);
}

// ==========================================
// POPUPS
// ==========================================
void draw_wifi_confirm_popup(bool is_connect) {
  tft.fillRoundRect(16, 86, 208, 148, 14, C_BG);
  tft.fillRoundRect(20, 90, 200, 140, 12, C_BAR);
  tft.drawRoundRect(20, 90, 200, 140, 12, C_TEXT);
  tft.drawRoundRect(21, 91, 198, 138, 11, C_TEXT);

  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(C_TEXT, C_BAR);
  tft.drawString(is_connect ? "Connect WiFi?" : "Disconnect WiFi?", 120, 116, 2);

  String ssid_lbl = selected_ssid;
  if (ssid_lbl.length() > 22) ssid_lbl = ssid_lbl.substring(0, 20) + "..";
  tft.setTextColor(C_MUTED, C_BAR);
  tft.drawString(ssid_lbl, 120, 140, 2);

  uint16_t btn_col = is_connect ? C_SUCCESS : C_DANGER;
  tft.fillRoundRect(55, 168, 130, 36, 6, btn_col);
  tft.setTextColor(C_TEXT, btn_col);
  tft.drawString(is_connect ? "CONNECT" : "DISCONNECT", 120, 186, 2);
  tft.setTextDatum(TL_DATUM);
}

static void draw_payment_result_popup(bool success, uint64_t nominal, const char* reason, const char* order_id) {
  uint16_t accent = success ? C_SUCCESS : C_DANGER;

  tft.fillScreen(C_BG);
  tft.fillRoundRect(14, 24, 212, 272, 14, C_BAR);
  tft.drawRoundRect(14, 24, 212, 272, 14, accent);
  tft.drawRoundRect(15, 25, 210, 270, 13, accent);

  // Header banner
  tft.fillRoundRect(14, 24, 212, 46, 14, accent);
  tft.fillRect(14, 52, 212, 18, accent);

  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(C_TEXT, accent);
  tft.drawString(success ? "PEMBAYARAN BERHASIL" : "PEMBAYARAN GAGAL", 120, 47, 2);

  // Lingkaran ikon status (Centang atau Silang)
  tft.fillCircle(120, 106, 24, accent);
  if (success) {
    for (int d = -1; d <= 1; d++) {
      tft.drawLine(108, 106 + d, 117, 115 + d, C_TEXT);
      tft.drawLine(117, 115 + d, 133, 98 + d, C_TEXT);
    }
  } else {
    for (int d = -1; d <= 1; d++) {
      tft.drawLine(110, 96 + d, 130, 116 + d, C_TEXT);
      tft.drawLine(130, 96 + d, 110, 116 + d, C_TEXT);
    }
  }

  // Nominal pembayaran
  String nom_str = (nominal > 0) ? format_rupiah(nominal) : "QRIS Dinamis";
  int nom_font = (nom_str.length() <= 13) ? 4 : 2;
  tft.setTextColor(C_TEXT, C_BAR);
  tft.drawString(nom_str, 120, 156, nom_font);

  // Kotak keterangan alasan
  tft.fillRoundRect(24, 182, 192, 52, 8, C_BG);
  tft.setTextColor(C_MUTED, C_BG);
  tft.drawString("Keterangan:", 120, 197, 2);
  String rsn = (reason && reason[0] != '\0') ? String(reason) : (success ? "Pembayaran Diterima" : "Waktu QR Habis");
  if (rsn.length() > 24) rsn = rsn.substring(0, 22) + "..";
  tft.setTextColor(success ? C_SUCCESS : C_DANGER, C_BG);
  tft.drawString(rsn, 120, 219, 2);

  // Order ID (jika ada)
  if (order_id && order_id[0] != '\0') {
    String ord = String(order_id);
    if (ord.length() > 24) ord = ord.substring(0, 22) + "..";
    tft.setTextColor(C_MUTED, C_BAR);
    tft.drawString(ord, 120, 250, 2);
  }

  // Status audio / auto-idle
  tft.setTextColor(C_MUTED, C_BAR);
  tft.drawString(is_audio_active() ? "Memutar suara notifikasi..." : "Kembali ke layar utama...", 120, 276, 2);
  tft.setTextDatum(TL_DATUM);
}

// ==========================================
// MESIN LOGIKA STATE
// ==========================================
void update_ui() {
  if (spi_mutex != NULL) xSemaphoreTake(spi_mutex, portMAX_DELAY);
  static int last_monitored_ui_state = -1;

  if (last_monitored_ui_state == 6 && ui_state != 6) stop_web_server();
  if (last_monitored_ui_state == 9 && ui_state != 9) stop_ota();
  last_monitored_ui_state = ui_state;

  bool valid_action = false;

  bool is_connected = (WiFi.status() == WL_CONNECTED);
  static bool last_is_connected = false;
  if (is_connected != last_is_connected) {
    if (ui_state != 0) {
      refresh_header_status();
      if (ui_state == 2 || ui_state == 6 || ui_state == 8) {
        force_redraw = true;
      }
    }
    if (ui_state == 9) {
      if (is_connected) {
        start_ota();
      } else {
        stop_ota();
      }
      last_ui_state = -1;
      force_redraw = true;
    }
    last_is_connected = is_connected;
  }

  bool mqtt_conn = is_mqtt_connected();
  static bool last_mqtt_conn = false;
  if (mqtt_conn != last_mqtt_conn) {
    if (ui_state == 8) {
      force_redraw = true;
    }
    last_mqtt_conn = mqtt_conn;
  }

  if (env_info_consume_updated() && ui_state == 8) {
    force_redraw = true;
  }

  static bool last_time_ready = false;
  bool time_ready = (time(nullptr) >= 1700000000);
  if (time_ready != last_time_ready) {
    if (ui_state == 8) {
      force_redraw = true;
    }
    last_time_ready = time_ready;
  }

  bool dyn_active = false;
  uint64_t dyn_amount_copy = 0;
  char dyn_order_copy[64] = "";
  time_t dyn_exp_copy = 0;
  portENTER_CRITICAL(&qr_mux);
  if (dyn_qr_active) {
    dyn_active = true;
    dyn_amount_copy = dyn_qr_amount;
    strncpy(dyn_order_copy, dyn_order_id, sizeof(dyn_order_copy));
    dyn_exp_copy = dyn_qr_expires;
  }
  portEXIT_CRITICAL(&qr_mux);

  if (dyn_active && dyn_exp_copy > 0 && time(nullptr) >= dyn_exp_copy) {
    Serial.println("[QR] QR dinamis kedaluwarsa, tampilkan popup gagal & putar notif.");
    clear_dynamic_qr();
    dyn_active = false;
    play_payment_failed();
    show_payment_result(false, dyn_amount_copy, "Waktu QR Habis", dyn_order_copy);
  }

  if (pay_popup_active) {
    bool audio_busy = is_audio_active();
    if (audio_busy) pay_popup_saw_audio = true;
    unsigned long elapsed = millis() - pay_popup_start_ms;
    bool should_close = pay_popup_saw_audio
                        ? ((!audio_busy && elapsed >= 1000) || (elapsed >= 30000))
                        : (elapsed >= 3000);
    if (should_close) {
      pay_popup_active = false;
      pay_popup_saw_audio = false;
      ui_state = 0;
      last_ui_state = -1;
      force_redraw = true;
    }
  }

  if (ui_state == 0 && dyn_active && dyn_exp_copy > 0 && !pay_popup_active && !pay_popup_pending && !is_disconnect_popup && !is_connect_popup && !force_redraw) {
    if (millis() - last_qr_footer_ms >= 1000) {
      last_qr_footer_ms = millis();
      draw_dynamic_qr_footer(dyn_order_copy, dyn_exp_copy);
    }
  }

  // Refresh jam & sinyal header tanpa kedip (cek setiap 5 detik)
  static unsigned long last_hdr_refresh_ms = 0;
  if (millis() - last_hdr_refresh_ms >= 5000 && ui_state != 0 && !(ui_state == 9 && is_ota_updating())) {
    last_hdr_refresh_ms = millis();
    refresh_header_status();
    if (ui_state == 8) {
      force_redraw = true;
    }
  }

  // Animasi mode tunggu paket OTA
  if (ui_state == 9 && is_connected && !is_ota_updating() && !force_redraw) {
    if ((long)(millis() - ota_auth_warn_until) >= 0 && millis() - ota_wait_last_ms >= 400) {
      ota_wait_last_ms = millis();
      draw_ota_waiting_anim();
    }
  }

  if (ui_state == 2 && is_scanning) {
    if (!force_redraw && millis() - wifi_scan_last_ms >= 300) {
      wifi_scan_last_ms = millis();
      draw_wifi_scan_anim();
    }
    int16_t scan_res = WiFi.scanComplete();
    if (scan_res >= 0) {
      is_scanning = false;
      wifi_count = scan_res;
      wifi_index = 0;
      wifi_scroll = 0;
      force_redraw = true;
    } else if (scan_res == WIFI_SCAN_FAILED) {
      is_scanning = false;
      wifi_count = 0;
      force_redraw = true;
    }
  }

  if (is_disconnect_popup || is_connect_popup) {
    if (btn_back_pressed) {
      valid_action = true;
      is_disconnect_popup = false;
      is_connect_popup = false;
      force_redraw = true;
      last_ui_state = -1;
    } else if (btn_ok_pressed) {
      valid_action = true;
      if (is_disconnect_popup) {
        is_disconnect_popup = false;
        wifi_manual_disconnect = true;
        WiFi.setAutoReconnect(false);
        WiFi.disconnect(false);
      } else {
        is_connect_popup = false;
        wifi_manual_disconnect = false;
        WiFi.setAutoReconnect(true);
        WiFi.disconnect();
        if (connect_popup_open_wifi) {
          prefs.begin("settings", false);
          prefs.putString("wifi_ssid", selected_ssid);
          prefs.putString("wifi_pass", "");
          prefs.end();
          WiFi.begin(selected_ssid.c_str());
        } else {
          prefs.begin("settings", true);
          String saved_pass = prefs.getString("wifi_pass", "");
          prefs.end();
          WiFi.begin(selected_ssid.c_str(), saved_pass.c_str());
        }
      }
      ui_state = 2;
      force_redraw = true;
      last_ui_state = -1;
    }
    clear_button_flags();
  } else {
    // --- STATE 0: QRIS ---
    if (ui_state == 0) {
      // Saat QR pembayaran dinamis / popup hasil pembayaran aktif, semua tombol dikunci
      if (!dyn_active && !pay_popup_active && !pay_popup_pending && btn_back_pressed) {
        valid_action = true;
        tft.fillScreen(TFT_BLACK);  // BILAS LAYAR DULU: Solusi ampuh usir ghosting/burn-in LCD
        ui_state = 1;
        menu_index = 0;
        menu_scroll = 0;
        force_redraw = true;
      }
    }
    // --- STATE 1: MENU UTAMA ---
    else if (ui_state == 1) {
      if (btn_down_pressed || btn_up_pressed || btn_back_pressed || btn_ok_pressed) {
        valid_action = true;
      }
      if (btn_down_pressed) {
        menu_index++;
        if (menu_index > 6) {
          menu_index = 0;
          menu_scroll = 0;
        } else if (menu_index >= menu_scroll + 5) {
          menu_scroll++;
        }
        force_redraw = true;
      }
      if (btn_up_pressed) {
        menu_index--;
        if (menu_index < 0) {
          menu_index = 6;
          menu_scroll = 2;
        } else if (menu_index < menu_scroll) {
          menu_scroll--;
        }
        force_redraw = true;
      }
      if (btn_back_pressed) {
        ui_state = 0;
        force_redraw = true;
      }
      if (btn_ok_pressed) {
        if (menu_index == 0) {
          ui_state = 2;
          is_scanning = true;
          WiFi.mode(WIFI_STA);
          if (WiFi.status() != WL_CONNECTED) {
            WiFi.disconnect();
            delay(100);
          }
          WiFi.scanNetworks(true);
          force_redraw = true;
        } else if (menu_index == 1) {
          ui_state = 7;
          force_redraw = true;
        } else if (menu_index == 2) {
          ui_state = 4;
          force_redraw = true;
        } else if (menu_index == 3) {
          ui_state = 6;
          start_web_server();
          force_redraw = true;
        } else if (menu_index == 4) {
          ui_state = 8;
          env_info_request_refresh();
          force_redraw = true;
        } else if (menu_index == 5) {
          ui_state = 9;
          start_ota();
          force_redraw = true;
        } else if (menu_index == 6) {
          ui_state = 5;
          force_redraw = true;
        }
      }
    }
    // --- STATE 2: WIFI SCANNER ---
    else if (ui_state == 2) {
      if (btn_back_pressed) {
        valid_action = true;
        if (is_scanning) {
          WiFi.scanDelete();
          is_scanning = false;
        }
        ui_state = 1;
        force_redraw = true;
      }
      if (!is_scanning && wifi_count > 0) {
        if (btn_down_pressed || btn_up_pressed || btn_ok_pressed) {
          valid_action = true;
        }
        if (btn_down_pressed) {
          wifi_index++;
          if (wifi_index >= wifi_count) wifi_index = wifi_count - 1;
          if (wifi_index >= wifi_scroll + 5) wifi_scroll++;
          force_redraw = true;
        }
        if (btn_up_pressed) {
          wifi_index--;
          if (wifi_index < 0) wifi_index = 0;
          if (wifi_index < wifi_scroll) wifi_scroll--;
          force_redraw = true;
        }
        if (btn_ok_pressed) {
          selected_ssid = WiFi.SSID(wifi_index);
          prefs.begin("settings", true);
          String saved_ssid = prefs.getString("wifi_ssid", "");
          String saved_pass = prefs.getString("wifi_pass", "");
          prefs.end();

          if (WiFi.status() == WL_CONNECTED && selected_ssid == WiFi.SSID()) {
            is_disconnect_popup = true;
            force_redraw = true;
          } else if (selected_ssid == saved_ssid) {
            connect_popup_open_wifi = false;
            is_connect_popup = true;
            force_redraw = true;
          } else if (WiFi.encryptionType(wifi_index) == WIFI_AUTH_OPEN) {
            connect_popup_open_wifi = true;
            is_connect_popup = true;
            force_redraw = true;
          } else {
            input_password = "";
            kb_page = 0;
            kb_idx = 0;
            ui_state = 3;
            force_redraw = true;
          }
        }
      }
    }
    // --- STATE 3: KEYBOARD (GRID VISUAL) ---
    else if (ui_state == 3) {
      if (btn_up_pressed || btn_down_pressed || btn_ok_pressed || btn_ok_long_pressed || btn_back_pressed || btn_back_long_pressed) {
        valid_action = true;
      }
      if (btn_down_pressed) {
        kb_idx++;
        if (kb_idx >= 32) kb_idx = 0;
        force_redraw = true;
      }
      if (btn_up_pressed) {
        kb_idx--;
        if (kb_idx < 0) kb_idx = 31;
        force_redraw = true;
      }
      if (btn_ok_long_pressed || (btn_ok_pressed && kb_idx == 31)) {
        prefs.begin("settings", false);
        prefs.putString("wifi_ssid", selected_ssid);
        prefs.putString("wifi_pass", input_password);
        prefs.end();
        wifi_manual_disconnect = false;
        WiFi.setAutoReconnect(true);
        WiFi.disconnect();
        WiFi.begin(selected_ssid.c_str(), input_password.c_str());
        ui_state = 2;
        last_ui_state = -1;
        force_redraw = true;
      } else if (btn_ok_pressed) {
        if (kb_idx < 28) {
          if (input_password.length() < 63) {
            input_password += kb_pages[kb_page][kb_idx];
          }
        } else if (kb_idx == 28) {
          kb_page = (kb_page + 1) % 3;
        } else if (kb_idx == 29) {
          if (input_password.length() < 63) {
            input_password += ' ';
          }
        } else if (kb_idx == 30) {
          if (input_password.length() > 0) {
            input_password.remove(input_password.length() - 1);
          }
        }
        force_redraw = true;
      }
      if (btn_back_long_pressed) {
        ui_state = 2;
        force_redraw = true;
      } else if (btn_back_pressed) {
        if (input_password.length() > 0) {
          input_password.remove(input_password.length() - 1);
        } else {
          ui_state = 2;
        }
        force_redraw = true;
      }
    }
    // --- STATE 4: BRIGHTNESS ---
    else if (ui_state == 4) {
      if (btn_down_pressed || btn_up_pressed || btn_back_pressed) {
        valid_action = true;
      }
      if (btn_down_pressed) {
        lcd_brightness -= 25;
        if (lcd_brightness < 5) lcd_brightness = 5;
        ledcWrite(TFT_LED, lcd_brightness);
        force_redraw = true;
      }
      if (btn_up_pressed) {
        lcd_brightness += 25;
        if (lcd_brightness > 255) lcd_brightness = 255;
        ledcWrite(TFT_LED, lcd_brightness);
        force_redraw = true;
      }
      if (btn_back_pressed) {
        prefs.begin("settings", false);
        prefs.putInt("brightness", lcd_brightness);
        prefs.end();
        ui_state = 1;
        force_redraw = true;
      }
    }
    // --- STATE 5: RESET ---
    else if (ui_state == 5) {
      if (btn_back_pressed || btn_ok_pressed) {
        valid_action = true;
      }
      if (btn_back_pressed) {
        ui_state = 1;
        force_redraw = true;
      }
      if (btn_ok_pressed) {
        tft.fillScreen(C_BG);
        tft.setTextColor(C_SUCCESS, C_BG);
        tft.setTextDatum(MC_DATUM);
        tft.drawString("Resetting...", 120, 160, 2);

        play_reset_sound_blocking();  // Pastikan suara reset terputar sampai selesai

        prefs.begin("settings", false);
        prefs.clear();
        prefs.end();
        WiFi.disconnect(true, true);
        if (LittleFS.exists("/qris.jpg")) LittleFS.remove("/qris.jpg");
        ESP.restart();
      }
    }
    // --- STATE 6: UPLOAD ---
    else if (ui_state == 6) {
      if (btn_back_pressed) {
        valid_action = true;
        ui_state = 1;
        force_redraw = true;
      }
    }
    // --- STATE 7: VOLUME ---
    else if (ui_state == 7) {
      if (btn_down_pressed || btn_up_pressed || btn_back_pressed) {
        valid_action = true;
      }
      if (btn_down_pressed) {
        audio_volume -= 10;
        if (audio_volume < 0) audio_volume = 0;
        set_audio_volume(audio_volume);
        force_redraw = true;
      }
      if (btn_up_pressed) {
        audio_volume += 10;
        if (audio_volume > 100) audio_volume = 100;
        set_audio_volume(audio_volume);
        force_redraw = true;
      }
      if (btn_back_pressed) {
        prefs.begin("settings", false);
        prefs.putInt("volume", audio_volume);
        prefs.end();
        ui_state = 1;
        force_redraw = true;
      }
    }
    // --- STATE 8: DEVICE STATUS ---
    else if (ui_state == 8) {
      if (btn_back_pressed) {
        valid_action = true;
        ui_state = 1;
        force_redraw = true;
      }
    }
    // --- STATE 9: UPDATE FIRMWARE (OTA) ---
    else if (ui_state == 9) {
      if (!is_ota_updating() && btn_back_pressed) {
        valid_action = true;
        ota_auth_warn_until = 0;
        ui_state = 1;
        force_redraw = true;
      }
    }
  }

  if (valid_action) {
    play_keybeep_sound();
  }

  if (force_redraw) {
    bool draw_pay_res = false;
    bool res_ok = false;
    uint64_t res_nom = 0;
    char res_rsn[48] = "";
    char res_ord[48] = "";

    portENTER_CRITICAL(&qr_mux);
    if (pay_popup_pending) {
      pay_popup_pending = false;
      pay_popup_active = true;
      pay_popup_saw_audio = is_audio_active();
      pay_popup_start_ms = millis();
    }
    if (pay_popup_active && ui_state == 0) {
      draw_pay_res = true;
      res_ok = pay_popup_success;
      res_nom = pay_popup_amount;
      strncpy(res_rsn, pay_popup_reason, sizeof(res_rsn));
      strncpy(res_ord, pay_popup_order, sizeof(res_ord));
    }
    portEXIT_CRITICAL(&qr_mux);

    if (ui_state == 0) {
      if (draw_pay_res) {
        draw_payment_result_popup(res_ok, res_nom, res_rsn, res_ord);
      } else {
        display_qris();
      }
    }
    else if (ui_state == 1) draw_menu();
    else if (ui_state == 2) draw_wifi_scanner();
    else if (ui_state == 3) draw_keyboard();
    else if (ui_state == 4) draw_brightness();
    else if (ui_state == 5) draw_reset_confirm();
    else if (ui_state == 6) draw_upload_guide();
    else if (ui_state == 7) draw_volume();
    else if (ui_state == 8) draw_device_status();
    else if (ui_state == 9) draw_update_firmware();

    if (is_disconnect_popup) draw_wifi_confirm_popup(false);
    else if (is_connect_popup) draw_wifi_confirm_popup(true);

    last_ui_state = ui_state;
    force_redraw = false;
  }
  clear_button_flags();
  if (spi_mutex != NULL) xSemaphoreGive(spi_mutex);
}