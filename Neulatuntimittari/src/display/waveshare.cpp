/*
waveshare epaper display functionality
Karri Korsu 2025
https://github.com/kaipapar/Neulatuntimittari
*/

#include "display/waveshare.h"

#include <GxEPD2_BW.h>
#include <GxEPD2_3C.h>
#include <GxEPD2_4C.h>
#include <GxEPD2_7C.h>
#include <Fonts/FreeMonoBold9pt7b.h>
#include <stdio.h>
#include <time.h>
#include "display/GxEPD2_display_selection_new_style.h"
#include "display/GxEPD2_display_selection.h"
#include "display/GxEPD2_display_selection_added.h"

namespace {
constexpr uint8_t GRID_COLUMNS = 3;
constexpr uint8_t GRID_ROWS = 3;
constexpr int16_t GRID_MARGIN = 6;
constexpr int16_t CELL_GAP = 3;
constexpr int16_t LABEL_BASELINE = 18;
constexpr int16_t VALUE_BASELINE = 39;

const char *const CELL_LABELS[GRID_ROWS][GRID_COLUMNS] = {
    {"Status", "Stylus #", "Stylus h"},
    {"Last sync", "Wi-Fi", "Outbox"},
    {"HHMM", "DDMMYY", "Queue"},
};

void cell_bounds(uint8_t cell, int16_t &x, int16_t &y, int16_t &w, int16_t &h) {
  const uint8_t row = cell / GRID_COLUMNS;
  const uint8_t column = cell % GRID_COLUMNS;
  const int16_t usableWidth = display.width() - 2 * GRID_MARGIN - (GRID_COLUMNS - 1) * CELL_GAP;
  const int16_t usableHeight = display.height() - 2 * GRID_MARGIN - (GRID_ROWS - 1) * CELL_GAP;
  w = usableWidth / GRID_COLUMNS;
  h = usableHeight / GRID_ROWS;
  x = GRID_MARGIN + column * (w + CELL_GAP);
  y = GRID_MARGIN + row * (h + CELL_GAP);
  if (column == GRID_COLUMNS - 1) w = display.width() - GRID_MARGIN - x;
  if (row == GRID_ROWS - 1) h = display.height() - GRID_MARGIN - y;
}

void draw_cell(uint8_t cell, const char *value, bool drawLabel) {
  if (cell >= GRID_ROWS * GRID_COLUMNS) return;
  int16_t x, y, w, h;
  cell_bounds(cell, x, y, w, h);
  display.setPartialWindow(x, y, w, h);
  display.firstPage();
  do {
    display.fillScreen(GxEPD_WHITE);
    display.drawRect(x, y, w, h, GxEPD_BLACK);
    display.setTextColor(GxEPD_BLACK);
    display.setTextSize(1);
    if (drawLabel) {
      display.setCursor(x + 5, y + LABEL_BASELINE);
      display.print(CELL_LABELS[cell / GRID_COLUMNS][cell % GRID_COLUMNS]);
    }
    if (value && value[0]) {
      display.setCursor(x + 5, y + VALUE_BASELINE);
      display.print(value);
    }
  } while (display.nextPage());
}
}

void setup_waveshare() {
  display.init(115200, true, 2, false);
  display.setRotation(3);
  display.setFont(&FreeMonoBold9pt7b);
  display.setTextColor(GxEPD_BLACK);
  display.setTextSize(1);
}

// Draw a stable 3x3 frame once. Individual data updates redraw only their own cell.
void setup_ui() {
  display.setFullWindow();
  display.firstPage();
  do {
    display.fillScreen(GxEPD_WHITE);
    for (uint8_t cell = 0; cell < GRID_ROWS * GRID_COLUMNS; ++cell) {
      int16_t x, y, w, h;
      cell_bounds(cell, x, y, w, h);
      display.drawRect(x, y, w, h, GxEPD_BLACK);
      display.setCursor(x + 5, y + LABEL_BASELINE);
      display.print(CELL_LABELS[cell / GRID_COLUMNS][cell % GRID_COLUMNS]);
    }
  } while (display.nextPage());
}

void update_display_cell(uint8_t row, uint8_t column, const char *value) {
  if (row >= GRID_ROWS || column >= GRID_COLUMNS) return;
  draw_cell(row * GRID_COLUMNS + column, value, true);
}

void print_status(uint8_t index) {
  static const char *const status[] = {"active", "standby", "sleep"};
  update_display_cell(0, 0, index < 3 ? status[index] : "Error");
}

void print_stylus(uint8_t stylus) {
  char value[5];
  snprintf(value, sizeof(value), "%u", stylus);
  update_display_cell(0, 1, value);
}

void print_hours(uint16_t hours) {
  char value[8];
  snprintf(value, sizeof(value), "%u h", hours);
  update_display_cell(0, 2, value);
}

void print_last_sync(int64_t epochSeconds) {
  char timeText[6] = "";
  char dateText[7] = "";
  if (epochSeconds > 0) {
    const time_t seconds = static_cast<time_t>(epochSeconds);
    struct tm utc;
    gmtime_r(&seconds, &utc);
    strftime(timeText, sizeof(timeText), "%H%M", &utc);
    strftime(dateText, sizeof(dateText), "%d%m%y", &utc);
  }
  update_display_cell(1, 0, epochSeconds > 0 ? "Available" : "Never");
  update_display_cell(2, 0, timeText);
  update_display_cell(2, 1, dateText);
}

void print_wifi_status(bool connected) {
  int16_t x, y, w, h;
  cell_bounds(4, x, y, w, h);
  display.setPartialWindow(x, y, w, h);
  display.firstPage();
  do {
    display.fillScreen(GxEPD_WHITE);
    display.drawRect(x, y, w, h, GxEPD_BLACK);
    display.setTextColor(GxEPD_BLACK);
    display.setTextSize(1);
    display.setCursor(x + 5, y + LABEL_BASELINE);
    display.print(CELL_LABELS[1][1]);
    const int16_t iconX = x + w / 2;
    const int16_t iconY = y + 23;
    display.drawLine(iconX - 18, iconY, iconX, iconY + 13, GxEPD_BLACK);
    display.drawLine(iconX, iconY + 13, iconX + 18, iconY, GxEPD_BLACK);
    display.drawLine(iconX - 11, iconY + 5, iconX, iconY + 14, GxEPD_BLACK);
    display.drawLine(iconX, iconY + 14, iconX + 11, iconY + 5, GxEPD_BLACK);
    display.fillCircle(iconX, iconY + 19, 2, GxEPD_BLACK);
    if (!connected) display.drawLine(iconX - 19, iconY - 5, iconX + 19, iconY + 22, GxEPD_BLACK);
  } while (display.nextPage());
}

void print_outbox_status(uint8_t status, uint16_t queued) {
  int16_t x, y, w, h;
  cell_bounds(5, x, y, w, h);
  display.setPartialWindow(x, y, w, h);
  display.firstPage();
  do {
    display.fillScreen(GxEPD_WHITE);
    display.drawRect(x, y, w, h, GxEPD_BLACK);
    display.setTextColor(GxEPD_BLACK);
    display.setTextSize(1);
    display.setCursor(x + 5, y + LABEL_BASELINE);
    display.print(CELL_LABELS[1][2]);
    const int16_t iconX = x + w / 2;
    const int16_t iconY = y + 24;
    if (status == 2) { // Pending: arrow up.
      display.drawLine(iconX, iconY + 15, iconX, iconY, GxEPD_BLACK);
      display.drawLine(iconX, iconY, iconX - 9, iconY + 9, GxEPD_BLACK);
      display.drawLine(iconX, iconY, iconX + 9, iconY + 9, GxEPD_BLACK);
    } else if (status == 1) { // Empty: checkmark.
      display.drawLine(iconX - 11, iconY + 8, iconX - 3, iconY + 16, GxEPD_BLACK);
      display.drawLine(iconX - 3, iconY + 16, iconX + 12, iconY, GxEPD_BLACK);
    } else { // Error: crossed mark.
      display.drawLine(iconX - 9, iconY, iconX + 9, iconY + 18, GxEPD_BLACK);
      display.drawLine(iconX + 9, iconY, iconX - 9, iconY + 18, GxEPD_BLACK);
    }
  } while (display.nextPage());
  char count[8];
  snprintf(count, sizeof(count), "%u", queued);
  update_display_cell(2, 2, count);
}
