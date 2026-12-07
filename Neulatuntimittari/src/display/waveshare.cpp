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
// select the display class and display driver class in the following file (new style):
#include "display/GxEPD2_display_selection_new_style.h"
// or select the display constructor line in one of the following files (old style):
#include "display/GxEPD2_display_selection.h"
#include "display/GxEPD2_display_selection_added.h"

#include "time/time.h"

void setup_waveshare(){
    //display.init(115200); // default 10ms reset pulse, e.g. for bare panels with DESPI-C02
  display.init(115200, true, 2, false); // USE THIS for Waveshare boards with "clever" reset circuit, 2ms reset pulse
  display.setRotation(3);
  display.setFont(&FreeMonoBold9pt7b);
  display.setTextColor(GxEPD_BLACK);
  display.setTextSize(2,2);
}

void print_time_now() // not in use
{
  int16_t tbx, tby; uint16_t tbw, tbh;
  char *time_now = current_time_str();
  display.getTextBounds(time_now, 0, 0, &tbx, &tby, &tbw, &tbh);
  // center the bounding box by transposition of the origin:
  uint16_t wh = FreeMonoBold9pt7b.yAdvance;
  uint16_t wy = wh;
  uint16_t x = 0;
  uint16_t y = wy;
  display.firstPage();
  display.setFullWindow();
  display.setCursor(x, y);
  display.print(time_now);
  display.nextPage();
  display.setCursor(x, display.height()/1.5);
  display.print(time_now);
  display.nextPage();
  // display.clearScreen();
  display.hibernate();
  
}

void setup_ui() {
// Setting up static UI elements
  const char * static_elements[] = {"Status","Stylus #", "Wear Hours"};
  uint16_t y, x;
  y = x = 0;
  y = FreeMonoBold9pt7b.yAdvance + 10;
  x = 5;
  display.firstPage();
  display.setFullWindow();
  do {
    display.setCursor(x, y);
    display.print(static_elements[0]);
    display.setCursor(x, y+40);
    display.print(static_elements[1]);
    display.setCursor(x, y+80);
    display.print(static_elements[2]);
  }while (display.nextPage());
}

void update_dist() // not in use
{
// updating dynamic UI elements
  uint16_t x = display.width() / 3;
  uint16_t y = 0;
  uint16_t w = 50;
  uint16_t h = 30;  
  display.setPartialWindow(x,y,w,h);
  display.firstPage();
  //DebugPrintln("Updating dist *****");
  //DebugPrint("Dist status::: ");
  // //DebugPrintln(dist_status);
  do {
    display.fillScreen(GxEPD_WHITE);
    display.fillRect(x, y, w, h, GxEPD_BLACK);
    display.setTextColor(GxEPD_WHITE);

    display.setCursor(x,y+FreeMonoBold9pt7b.yAdvance);
    // display.print(dist_status);

  }while (display.nextPage());  
}

/*Generic function for waveshare prints 
  min y dist between two elements= */
void update_screen(uint16_t input,
                  uint16_t y,
                  uint16_t x,
                  uint16_t w,
                  uint16_t h){
  if(x==0){
    x=display.width()-w;
  }
  display.setPartialWindow(x,y,w,h);
  display.firstPage();

  do {
    display.fillScreen(GxEPD_WHITE);
    display.fillRect(x, y, w, h, GxEPD_BLACK);
    display.setTextColor(GxEPD_WHITE);
    display.setCursor(x+5,y+7+FreeMonoBold9pt7b.yAdvance);
    display.print(input);

  }while (display.nextPage());  
}

void update_screen_str(const char* input,
                  uint16_t y,
                  uint16_t x,
                  uint16_t w,
                  uint16_t h){

}

void print_status(uint8_t index){
  const char* status_str[] = {"Active", "Deactive", "Sleep"};
  int16_t x = display.width() / 2;
  int16_t w = display.width()-x;
  int16_t y = 10;
  int16_t h = 30;
  display.setPartialWindow(x,y,w,h);
  display.firstPage();

  do {
    display.fillScreen(GxEPD_WHITE);
    display.fillRect(x, y, w, h, GxEPD_BLACK);
    display.setTextColor(GxEPD_WHITE);

    display.setCursor(x,y+7+FreeMonoBold9pt7b.yAdvance);
    display.print(status_str[index]);

  }while (display.nextPage());  

}
void print_stylus(uint8_t stylus){
  int16_t x = display.width() * 0.75;
  int16_t w = (display.width()-x)/2;
  int16_t y = 50;
  int16_t h = 30;
  display.setPartialWindow(x,y,w,h);
  display.firstPage();

  do {
    display.fillScreen(GxEPD_WHITE);
    display.fillRect(x, y, w, h, GxEPD_BLACK);
    display.setTextColor(GxEPD_WHITE);

    display.setCursor(x,y+7+FreeMonoBold9pt7b.yAdvance);
    display.print(stylus);

  }while (display.nextPage());  
}
void print_hours(uint16_t hours){
  int16_t x = display.width() * 0.75;
  int16_t w = display.width()-x;
  int16_t y = 110;
  int16_t h = 30;
  display.setPartialWindow(x,y,w,h);
  display.firstPage();

  do {
    display.fillScreen(GxEPD_WHITE);
    display.fillRect(x, y, w, h, GxEPD_BLACK);
    display.setTextColor(GxEPD_WHITE);

    display.setCursor(x,y+7+FreeMonoBold9pt7b.yAdvance);
    display.print(hours);

  }while (display.nextPage());  
}

// Draw a compact Wi-Fi glyph; a diagonal slash marks a disconnected link.
void print_wifi_status(bool connected) {
  const int16_t x = display.width() - 30;
  const int16_t y = 45;
  display.setPartialWindow(x, y, 30, 25);
  display.firstPage();
  do {
    display.fillRect(x, y, 30, 25, GxEPD_WHITE);
    display.drawLine(x + 5, y + 7, x + 15, y + 15, GxEPD_BLACK);
    display.drawLine(x + 15, y + 15, x + 25, y + 7, GxEPD_BLACK);
    display.drawLine(x + 9, y + 11, x + 15, y + 16, GxEPD_BLACK);
    display.drawLine(x + 15, y + 16, x + 21, y + 11, GxEPD_BLACK);
    display.fillCircle(x + 15, y + 20, 1, GxEPD_BLACK);
    if (!connected) {
      display.drawLine(x + 4, y + 3, x + 26, y + 23, GxEPD_BLACK);
    }
  } while (display.nextPage());
}
