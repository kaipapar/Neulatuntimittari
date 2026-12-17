/* Waveshare e-paper display interface. */
#pragma once

#include <stdint.h>

void setup_waveshare();
void setup_ui();
void update_display_cell(uint8_t row, uint8_t column, const char *value);
void print_status(uint8_t index); // 0=active, 1=standby, 2=sleep
void print_stylus(uint8_t stylus);
void print_hours(uint16_t hours);
void print_last_sync(int64_t epoch_seconds);
void print_wifi_status(bool connected);
void print_outbox_status(uint8_t status, uint16_t queued_sessions);
