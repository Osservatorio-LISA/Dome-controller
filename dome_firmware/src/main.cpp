/** @file main.cpp
 * @author Alessandro Maryni
 * 
 * @brief Entry point of firmware
 * 
 * OVERVIEW:
 * This file contains main setup and execution of Dome firmware.
 * - initializes buttons, encoder, h_bridge, oled_display, http_server drivers
 * - handle Wifi initialisation and crash recognition
 * - executes main loop
 */


#include "dome_config.h"
#include "Json_key_names.h" 

#include <rom/rtc.h>
#include <esp_system.h>

/* -------------------------------------------------------------  Buttons.cpp dependencies ------------------------------------------------------------- */
Button bttReset(BTT_RST, "RESET");					        //onboard 'reset' button to reset the dome's position
Button bttExternalReset(BTT_EXT_RST, "RESET");		  //external 'reset' button to reset the dome's position
Button bttClockwise(BTT_CW, "MANUAL CW");			      //external button to move dome ClockWise
Button bttCounterClockwise(BTT_CCW, "MANUAL CCW");	//external button to move dome Counter Clock Wise
Button limitSwitch(BTT_END, "END REACHED");			    //external button to indicate that the dome is at limit 
/* -------------------------------------------------------------  Encoder.cpp dependencies -------------------------------------------------------------- */
Preferences esp_flash;
Encoder 	  encoder(ENCODER1, ENCODER2, ENCODER3);
/* -------------------------------------------------------------  H_bridge.cpp dependencies ------------------------------------------------------------- */
bool homing_requested             = false;
bool cout_full_rotation_requested = false;
H_Bridge    motor(S1_PIN, S2_PIN);
/* -------------------------------------------------------------  DomeDisplayOled.cpp dependencies ------------------------------------------------------ */
#ifdef USE_OLED_DISPLAY
DomeDisplayOled display;
#endif
/* -------------------------------------------------------------  Server.cpp dependencies --------------------------------------------------------------- */
#ifdef USE_WIFI

#include "WiFi_credentials.h" // define SSID and PWD in this file (in .gitignore)

const char* ssid = SSID;
const char* password = PWD;
String tcp_server_IP     = "None";
uint16_t tcp_server_port = 0;

WebServer  http_server(80);
WiFiClient tcp_client;
#endif //USE_WIFI

bool commandsPrinted = false; //serial commands
bool angle_move      = false;
bool target_move     = false;

/* -------------------------------------------------------------  main.cpp dependencies ------------------------------------------------------------- */

RTC_DATA_ATTR size_t crash_counter;
RTC_DATA_ATTR esp_reset_reason_t last_crash_reason;
RTC_DATA_ATTR bool crash_pending_report;

void Check_reset_reason();
void Handle_pending_crash();
void Handle_serial();
/*================================================================== SETUP =========================================================================*/
void setup(){
  Serial.begin(115200);
  unsigned long startUsb = millis();
  while (!Serial && (millis() - startUsb < FOUR_SECONDS_MS)) {
     delay(10);
  }
  Serial.println(F("initializing dome..."));
  delay(200);
  Check_reset_reason();
  //WiFi init
#ifdef USE_WIFI
  WiFi.begin(ssid, password);
  uint8_t attempt = 0;
  while(WiFi.status() != WL_CONNECTED){
    delay(1000);
    attempt++;
    if(attempt > MAX_ATTEMPT){
      Serial.println(F("could not connect to Wifi"));
      break;
    }
  }
  if(WiFi.status() == WL_CONNECTED)
    Serial.println(F("Wifi OK!"));
#endif //USE_WIFI

  // h_bridge init
  H_bridge_init();
  // encoder init
  Encoder_init();
  // buttons init
  all_buttons_init();

  #ifdef USE_WIFI
  http_init(); 
  if(WiFi.status() == WL_CONNECTED)
    Serial.print("IP: ");Serial.println(WiFi.localIP());
  #endif//USE_WIFI

  //display init
  #ifdef USE_OLED_DISPLAY
  display.initDisplay();
  #ifdef USE_WIFI
  display.printStatusBar(WiFi.status(), encoder.currentDegrees);
  #else
  display.printStatusBar(0 , encoder.currentDegrees); //NOTE: wifi_status value is irrelevant, 0 just because
  #endif
  #endif

  delay(200);

  Serial.println(F("-- Dome Initialized --"));
}
/*================================================================== LOOP =========================================================================*/

void loop(){ 
  /* Hw handling */
  Handle_pending_crash();
  buttons_enable_all_buttons_isrs();

  /*update encoder*/
  Encoder_update();

  /* movement */
  H_bridge_handle_automatic_control();
  H_bridge_handle_manual_control();

  /* Communications */
#ifdef USE_WIFI
  http_server.handleClient();
#endif
  Handle_serial();

  /* Diagnostic */
  H_bridge_handle_diagnostic_operations();

  /*updating display*/
  #ifdef USE_OLED_DISPLAY
  display.updateDisplay();
  #endif // USE_OLED_DISPLAY
}
/*================================================================== HELPING FUNCTIONS =========================================================================*/

void Check_reset_reason(){
  esp_reset_reason_t r = esp_reset_reason();

  if(r == ESP_RST_POWERON){
    crash_counter = 0;
    last_crash_reason = r;
    crash_pending_report = false;
    Serial.println(F("[ INFO ] rtc memory initialized"));
  }
  else if(r == ESP_RST_SW || r == ESP_RST_DEEPSLEEP || r == ESP_RST_EXT){
    //valid restart reason, no crash detected
    if (!crash_pending_report) {
      last_crash_reason = r;
    }
  } else {
    crash_pending_report = true;
    last_crash_reason = r;
    crash_counter++;
    Serial.print("HEY! something went wrong");
    /* we must stop the dome if it's moving and reset any target_position*/
    H_bridge_stop();
    Encoder_clear_all_target_positions();
  }
}


void Handle_pending_crash(){
  if(!crash_pending_report) return;

  if(bttExternalReset.pressed || bttReset.pressed){
    /* a way to stop printing stuff when no WiFi */
    crash_pending_report = false;
    return;
  }

  Serial.println(F("---- CRASH DETECTED ----"));
  Serial.print("Crash Reason: "); Serial.println(String(last_crash_reason).c_str());
  Serial.print("Crash count: ") ; Serial.println(crash_counter);

  #ifdef USE_OLED_DISPLAY
  static bool once = true;
  if(once){
    // Inizializza o usa l'istanza globale del tuo display per mostrare il crash
    display.displayMessage(F("CRASH"));
    display.displayMessage("ID: " + String((int)last_crash_reason));
    display.displayMessage("Count: " + String(crash_counter));
    once = false;
  }
#endif  

#ifdef USE_WIFI
  if(WiFi.status() == WL_CONNECTED) {
    if(tcp_connect()){
      tcp_send_error_message(String(last_crash_reason).c_str(), Tcp_error_codes::CRASH_TCP_ERROR_CODE);
      crash_pending_report = false;
    }
  }
#else
  crash_pending_report = false;
#endif //USE_WIFI

}

void Handle_serial(){
  if (!commandsPrinted) {
    Serial.println(F("\nAvailable commands:"));
    Serial.println(F("r: reset position"));
    Serial.println(F("c: count ticks for a full rotation"));
    Serial.println(F("s: save data to EEPROM"));
    Serial.println(F("t: print position data on serial"));
    Serial.println(F("z: force update of position data on display"));
    Serial.println(F("w: display message test"));
    Serial.println(F("G: [position] goto position"));
    Serial.println(F("g: save full rotation data to EEPROM"));
    Serial.println(F("R: current position state reset"));
    Serial.println(F("A: [angle] move angle amount"));
    Serial.println(F("D: restart automatic mode"));
    Serial.println(F("X: crash system, USE FOR DEBUG ONLY!"));
    commandsPrinted = true;
  }
  if (Serial.available() > 0){
    char inByte = Serial.read();
    switch(inByte){
    case 'r':
      H_bridge_home_calibration();
      break;
    
    case 'R':
      Serial.println(F("CurrentPosition forced to 0"));
      noInterrupts();
      encoder.currentPosition = 0;
      interrupts();
      break;
    
    case 'c':
      cout_full_rotation_requested = true;
      break;

    case 's':
      Encoder_saveData("currentPosition", encoder.currentPosition);
      break;
    
    case 't':
      Encoder_update();
      Serial.print(F("Encoder current position   : "));Serial.println(encoder.currentPosition);
      Serial.print(F("Encoder Current degrees    : "));Serial.println(encoder.currentDegrees);
      Serial.print(F("Encoder full rotation ticks: "));Serial.println(encoder.fullRotation);
      break;

    case 'h':
      homing_requested = true;
      break;

    case 'z':
      Serial.println(F("Updating display position"));
#ifdef USE_OLED_DISPLAY
      display.printPositionStatus(encoder.currentDegrees);
#endif
      break;

    case 'w':
#ifdef USE_OLED_DISPLAY
      display.displayMessage("test");
      display.displayMessage("COUNT TICKS");
#endif
      break;
    
    case 'G':
      {
        if(motor.spinning) break;
        int targ_pos = Serial.parseInt();
        Encoder_set_target_abs(targ_pos); 
        target_move = true;       
      }
      break;
    
    case 'A':
      {
        if (motor.spinning) break; 
        int angle = Serial.parseInt();

        Encoder_set_target_rel(angle);       
        angle_move = true; 
      }
      break;

    case 'g':
      Encoder_saveData("fullRotation", encoder.fullRotation);
      break;

    case 'D':
      Serial.println(F("resetting all target params"));
      /**i've noticed that in some combination of commands
       * encoder_move_to and encoder_move_ticks get dead locked
       * and stop working. while i try to understand why this happen
       * you can reset internal param to unlock them hopefully
       * 
       * [update] i think i found the problem and i should have fix it,
       * still leaving this code cos it's useful.
      */
      Encoder_clear_all_target_positions();
      break;

    case 'X':{
      int x;
      assert(&x == NULL);
      }
      break;
    default:
      Serial.println(F("Command not recognized"));
      commandsPrinted = false;
      break;
    }
    /* svuota il buffer */
    while (Serial.available() > 0) { 
        Serial.read(); 
    }
  }
}