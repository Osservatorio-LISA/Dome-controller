#include <Arduino.h>

//for simulation: https://www.tinkercad.com/things/iAXyv27oW6f-domesimulatortest/editel

// Encoder sectors
#define ENCODER_1 21
#define ENCODER_2 22
#define ENCODER_3 23
// end_run pin
#define END_PIN 25
// encoder interrupt
#define LED_INT 2
// H_bridge pins
#define S1 26
#define S2 27

//full rotation logic
const int max_full_rotation = 120;
//single ticks logic
int tick_counter = 0;
const int full_ticks_rotation = 3 * max_full_rotation; 
/** sector continuity handler
 *  the array loops within itself so if you are in sector 1 and go back you go to 3 */
int encoders[] = {ENCODER_1, ENCODER_2, ENCODER_3};
int current_sector = 0;
//rotation direction
bool CW = false;
bool CCW = false;
//handle printf
bool has_rotated = false;
//handle single limit switch pulse
bool single_press = false;



void setup() {
  Serial.begin(9600);
#ifndef ARDUINO_AVR_UNO
  pinMode (S1, INPUT_PULLDOWN);
  pinMode (S2, INPUT_PULLDOWN);
#else //arduino does not have input_pulldown, you have to pull it down yourself 
  pinMode (S1, INPUT);
  pinMode (S2, INPUT);
#endif
  pinMode (ENCODER_1, OUTPUT);
  pinMode (ENCODER_2, OUTPUT);
  pinMode (ENCODER_3, OUTPUT);
  pinMode (LED_INT,OUTPUT);
  pinMode (END_PIN,OUTPUT);
}

//Rotates Clock Wise 1 sector
void CW_rotation(){
  digitalWrite(encoders[current_sector], LOW);
  digitalWrite(LED_INT, LOW);
  delay(50);
  digitalWrite(encoders[current_sector], HIGH);
  digitalWrite(LED_INT, HIGH);
  delay(500);
  //each sector count as a tick
  tick_counter = (tick_counter + 1) % (full_ticks_rotation + 1);
  //updating current_sector
  current_sector = (current_sector + 1) % 3;
  has_rotated = true;
}

//Rotates Counter Clock Wise 1 sector
void CCW_rotation(){
  digitalWrite(encoders[current_sector], LOW);
  digitalWrite(LED_INT, LOW);
  delay(50);
  digitalWrite(encoders[current_sector], HIGH);
  digitalWrite(LED_INT, HIGH);
  delay(500);
  //each sector count as a tick
  if((--tick_counter) < 0){
    tick_counter = full_ticks_rotation;
  }
  //updating current_sector
  if(--current_sector < 0 ){
    current_sector = 2;
  }
  has_rotated = true;
}

void loop() {
  CCW = digitalRead(S1);
  CW  = digitalRead(S2);
  if( CW && !CCW ){
    CW_rotation();
  } else if( CCW && !CW ){
    CCW_rotation();
  }
  if(has_rotated){
    Serial.print("tick! ->");Serial.print(tick_counter);Serial.print("/");Serial.print(full_ticks_rotation);
    Serial.print("  Encoder: ");Serial.println(current_sector);
    has_rotated = false;
  }
  if(tick_counter == 0 && single_press == false){
    digitalWrite(END_PIN, LOW);
    Serial.println("End of run activated");
    single_press = true;
  } else if(tick_counter != 0){
     single_press = false;
     digitalWrite(END_PIN, HIGH);
  }
}