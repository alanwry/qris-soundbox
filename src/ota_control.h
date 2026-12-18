#ifndef OTA_CONTROL_H
#define OTA_CONTROL_H

#include <stdint.h>
#include <Arduino.h>

void start_ota();
void stop_ota();
void ota_loop();

bool is_ota_active();
bool is_ota_updating();

const char* get_ota_hostname();
const char* get_ota_password();
uint16_t get_ota_port();
String get_fw_version();

#endif
