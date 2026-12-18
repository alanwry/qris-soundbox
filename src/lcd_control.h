#ifndef LCD_CONTROL_H
#define LCD_CONTROL_H

#include <stdint.h>
#include <time.h>

void init_lcd();
void update_ui();  // Dipanggil terus menerus di Task Network/UI
void display_qris();
void set_dynamic_qr(const char* qr_str, uint64_t amount, const char* order_id, time_t expires_epoch);
void clear_dynamic_qr();

// Fungsi tampilan OTA Firmware Update
void draw_ota_transfer_start();
void draw_ota_transfer_progress(unsigned int progress, unsigned int total);
void draw_ota_transfer_end();
void draw_ota_notice(const char* title, bool redraw_full_page);

#endif