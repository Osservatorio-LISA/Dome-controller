#include "dome_config.h"
#include "logos.h"

#ifdef USE_OLED_DISPLAY

#ifndef _OLED_DISPLAY_CPP_
#define _OLED_DISPLAY_CPP_

DomeDisplayOled::DomeDisplayOled() : secondRow(0), rowCounter(0), display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET) {
}


void DomeDisplayOled::initDisplay(){
  ////////////////////////OLED INITIALIZATION////////////////////////////
  /*
  Serial.println("Checking I2C lines status...");
  if (digitalRead(SDA_PIN) == LOW || digitalRead(SCL_PIN) == LOW) {
    Serial.println(F("[ ERROR ] I2C bus is stuck LOW! Check hardware/pullups. Skipping OLED."));
    return;
  }
  */
  Serial.println("Initializing display...");
  if(!Wire.begin(SDA_PIN, SCL_PIN)){
    Serial.println("Error in Wire initialisation");
    return;
  }

  // SSD1306_SWITCHCAPVCC = generate display voltage from 3.3V internally
  if(!display.begin(SSD1306_SWITCHCAPVCC, SCREEN_ADDRESS)) 
  {
    Serial.println(F("SSD1306 allocation failed")); 
    return;
  } 
  /*
  // display.begin returns true even if display is not present
  Wire.beginTransmission(SCREEN_ADDRESS);
  byte error = Wire.endTransmission();

  if (error != 0) {
    Serial.println(F("[ WARNING ] Oled display not responding"));
    return;
  }
  */
  // Show initial display buffer contents on the screen --
  // the library initializes this with an Adafruit splash screen.
  display.display();
  delay(100);
  display.clearDisplay();

  //show custom logo
  display.drawBitmap((128 - splash1_width) / 2, ((64 - splash1_height) / 2)+10,
              custom_logo, splash1_width, splash1_height, 1);

  display.setTextSize(1);
  display.setTextColor(WHITE);    
}

void DomeDisplayOled::printStatusBar(int wifi_status, int Dome_position){
  display.setCursor(0, 0);
  display.println("LISA Dome Controller");
  display.display();
  delay(3000); // Pause for 3 seconds to allow serial connection
  display.clearDisplay();
  printWifiStatus(wifi_status);//print the wifi status in the first row
  printPositionStatus(Dome_position);//print the position status in the second row
  display.display();
}


/// @brief Simple Function that manages the display with two separate columns of 6 rows plus the yellow first row at the top
/// @param message string to be displayed in the log columns
void DomeDisplayOled::displayMessage( String message ) {
  display.setTextSize(1);
  display.setTextColor(WHITE);

  if (secondRow) { // when we exceed the space on the first column move to the second
    display.setCursor(64, rowCounter + 16);
    display.println(message);
    rowCounter += 8;
  } else {//print on the first column
    display.setCursor(0, rowCounter+16);
    display.println(message);
    rowCounter += 8;
    //check if we need to print on the second column
    if(rowCounter >= 48) {  
      secondRow = 1;
      rowCounter = 0;
    }
  }
   
  if (secondRow && rowCounter == 56) {
    //when the log part is full reset it
    display.fillRect(0,16,128,48,BLACK);
    //print the message just received in the firs column
    display.setCursor(0, 16);
    display.println(message);
    //
    rowCounter = 8;
    secondRow = false;
  }
  
}


 /// @brief called to update the first row of the display with the current IP address (at the moment not used)
 /// @param display 
 void DomeDisplayOled::printWifiStatus(int wifi_Status, String serverIP){
    display.fillRect(0, 0, 128, 6, BLACK); //to clear the previous row
    display.setTextSize(1);
    display.setTextColor(WHITE);
    display.setCursor(7, 0);
    #ifdef USE_WIFI
    bool status = (wifi_Status == WL_CONNECTED) ? true : false;
    #else
    String status = false;
    #endif
    display.drawBitmap(0,0, status ? wifi_connected : wifi_disconnected, 7, 7, WHITE);
    display.print(" ser:");
    display.println(serverIP.c_str());
 }

/// @brief Updates the second row of the display with the current position of the telescope and the target position
/// @param display the display object
/// @param encoder the encoder object
/// @param LISA the telescope object
void DomeDisplayOled::printPositionStatus(int position){
  display.fillRect(0, 7, 128, 9, WHITE);//to clear the previous row
  display.setTextSize(1);
  display.setTextColor(BLACK);
  display.setCursor(1, 8);
  display.print("POS ");
  display.print(position);
  display.drawCircle(46, 8, 1, BLACK); //symbol for degrees
  display.setCursor(60, 8);
}

void DomeDisplayOled::updateDisplay(uint16_t update_period_ms ){
  static uint16_t last_update = 0;
  if(millis() - last_update > update_period_ms){
    #ifdef USE_WIFI
    printWifiStatus(WiFi.status(), tcp_server_IP);
    #endif
    printPositionStatus(encoder.currentPosition);
    last_update = millis();
    display.display();
  }
}
    
#endif //_OLED_DISPLAY_CPP_

#endif // USE_OLED_DISPLAY