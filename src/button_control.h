#ifndef BUTTON_CONTROL_H
#define BUTTON_CONTROL_H

// Flag global yang akan dibaca oleh LCD UI
extern volatile bool btn_back_pressed;
extern volatile bool btn_down_pressed;
extern volatile bool btn_up_pressed;
extern volatile bool btn_ok_pressed;

extern volatile bool btn_ok_long_pressed;
extern volatile bool btn_back_long_pressed;

void init_buttons();
void update_buttons();
void clear_button_flags();  // Dipanggil setelah UI merespon tombol

#endif