/*
main.cpp
Karri Korsu 2025
https://github.com/kaipapar/Neulatuntimittari
*/
#if 1
#include "display/waveshare.h"
#include "sensor/dist.h"
#include "sensor/reed.h"
#include "sensor/button.h"
#include "storage/csv.h"
#include "time/time.h"
#include "sleep/sleep.h"
#include "dataflow/dataflow.h"

#include <stdio.h>
#include <debug_serial.h>

// Set LED_BUILTIN if it is not defined by Arduino framework
#ifndef LED_BUILTIN
#define LED_BUILTIN 2
#endif

// \# of cycles from deep sleep to wake.
RTC_DATA_ATTR int boot_cnt = 0;

// Macro to pack two bits into one value
#define STATE(s1, s2) (((s1) << 1) | (s2))
// helpers for reading the states
#define GET_S1(state) (((state) >> 1) & 1)
#define GET_S2(state) (((state) >> 0) & 1)



// Initialize hardware, persistent storage, the session data flow, and its initial Wi-Fi indicator.
void setup()
{
  setup_waveshare();
  Serial.begin(9600);

  setup_ui();
  print_status(2);
  setup_dist();
  setup_reed();
  setup_btn();
  setup_littlefs();
  print_wifi_status(false);
  dataflow::begin_session();
  print_wifi_status(dataflow::wifi_connected());
  print_last_sync(dataflow::last_sync_epoch_seconds());
  const dataflow::OutboxStatus initialOutbox = dataflow::outbox_status();
  print_outbox_status(initialOutbox.code, initialOutbox.queued_sessions);
  // initialize LED digital pin as an output.
  pinMode(LED_BUILTIN, OUTPUT);
  boot_cnt++;
}
// Poll sensors, track active intervals, and refresh the Wi-Fi glyph when link state changes.
void loop()
{
  int64_t start_time = 0;  // stores time since
  int64_t active_time = 0; // amount of time spent active in ms
  int8_t reed_state = -2;
  int8_t dist_state = -2;
  uint8_t sensorStatus = STATE(0, 0); // 00:both off, 10: reed on dist off, 01: opposite of before, 11: both on. Does the EOL char mess this up?
  uint32_t lastWifiUiUpdate = 0;
  bool lastWifiUiState = dataflow::wifi_connected();
  hours_active id_hours;
  
  get_struct_csv(&id_hours);
  DebugPrintln(id_hours.hours[id_hours.active]);
  DebugPrint("^hours on startup");
  print_hours(convert_ms_h(id_hours.hours[id_hours.active]));
  print_stylus(id_hours.active);
  delay(4000); // give time to poll reed on startup
  while (1)
  {
    if (millis() - lastWifiUiUpdate >= 3000) {
      const bool connected = dataflow::wifi_connected();
      if (connected != lastWifiUiState) {
        print_wifi_status(connected);
        lastWifiUiState = connected;
      }
      lastWifiUiUpdate = millis();
    }
    reed_state = is_reed_active();
    dist_state = is_dist_active();
    if ((reed_state != 0 && reed_state != 1) ||
        (dist_state != 0 && dist_state != 1))
    {
      DebugPrintln("::::: ERROR, sensor states are not valid");
      DebugPrintPair("main.cpp.line68: dist_state: ", dist_state);
      DebugPrintPair("main.cpp.line69: reed_state: ", reed_state);      
      reed_state = 0;
      dist_state = 0;
    }

    sensorStatus = STATE(reed_state, dist_state);
    DebugPrintPair("main.cpp.line75: dist_state, reed_state: ", sensorStatus);
    //print_array(id_hours.hours); //maybe doesn't have time to exec next lines
    DebugPrintPair("main.cpp:80:stylus:",id_hours.active);
    if (id_hours.active < 0 || id_hours.active > 10){
      DebugPrintPair("main.cpp:81:invalid stylus:",id_hours.active);
      id_hours.active = 0;
    }
    DebugPrintPair("main.cpp.86: button state: ", digitalRead(BTN_PIN));
    switch (sensorStatus)
    {
    case STATE(0, 0):
      /* both off, push hours to file, reset timer, going to sleep */
      if (start_time != 0) {
        const int64_t interval_end = current_time_ms();
        const uint64_t interval_duration = interval_end > start_time ? interval_end - start_time : 0;
        active_time += interval_duration;
        dataflow::end_interval(interval_end, interval_duration);
        start_time = 0;
      }
      DebugPrintPair("main.cpp.line83: active stylus: ",id_hours.active);
      DebugPrintPair("main.cpp.line84: hours prelog: ", id_hours.hours[id_hours.active]);
      log_hours(active_time, &id_hours.hours[id_hours.active]); // should point to the correct needle id hours
      save_struct_csv(&id_hours);
      delay(100); // give time for saving 
      print_status(2);
      //print_hours(convert_ms_m(id_hours.hours[id_hours.active])); // prints minutes for easier testing
      print_hours(convert_ms_h(id_hours.hours[id_hours.active])); // prints hours
      DebugPrintPair("main.cpp.line89: hours postlog: ", id_hours.hours[id_hours.active]);
      dataflow::finish_session(current_time_ms());
      {
        print_last_sync(dataflow::last_sync_epoch_seconds());
        const dataflow::OutboxStatus finalOutbox = dataflow::outbox_status();
        print_outbox_status(finalOutbox.code, finalOutbox.queued_sessions);
      }
      // timer is reset upon boot
      //get_struct_csv(&id_hours);
      go_sleep(1, (gpio_num_t)REED_PIN);
      break;
    case STATE(0, 1):
      /* distance sensor on but reed is off, stop timer */
      if (start_time != 0) {
        const int64_t interval_end = current_time_ms();
        const uint64_t interval_duration = interval_end > start_time ? interval_end - start_time : 0;
        active_time += interval_duration;
        dataflow::end_interval(interval_end, interval_duration);
      }
      start_time = 0;
      print_status(1);
      if (btn_release(&id_hours) == 0){
        // update waveshare prints
        print_hours(id_hours.hours[id_hours.active]);        
        print_stylus(id_hours.active);
      };

      break;
    case STATE(1, 0):
      /* reed is on but distance sensor is off, stop timer */
      // DebugPrintln("reed is on but distance sensor is off, stop timer");
      if (start_time != 0) {
        const int64_t interval_end = current_time_ms();
        const uint64_t interval_duration = interval_end > start_time ? interval_end - start_time : 0;
        active_time += interval_duration;
        dataflow::end_interval(interval_end, interval_duration);
      }
      start_time = 0;
      print_status(1);
      if (btn_release(&id_hours) == 0){
        // update waveshare prints
        print_hours(id_hours.hours[id_hours.active]);
        print_stylus(id_hours.active);
      }      
      break;
    case STATE(1, 1):
      /* both sensors are on, start timer */
      // DebugPrintln("both sensors are on, start timer: timer status::::");
      if (start_time == 0) {
        start_time = current_time_ms();        
        dataflow::begin_interval(static_cast<uint8_t>(id_hours.active), start_time);
      }
      //start_time = !start_time ? current_time_ms() : 0;
      print_status(0);
      zero_btn_timestamp();
      ////DebugPrintln(start_time);
      break;
    default:
      break;
    }
  }
};

#endif
