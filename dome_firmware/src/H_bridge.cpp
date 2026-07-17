#include "dome_config.h"

#ifndef _H_BRIDGE_CPP_
#define _H_BRIDGE_CPP_

/////////////////////////////////////////////////////// INIT /////////////////////////////////////////////////////// 
void H_bridge_init(){
	pinMode (motor.S1_pin, OUTPUT);
	pinMode (motor.S2_pin, OUTPUT);
	H_bridge_stop();
	Serial.println(F("H-bridge Initialized"));
}  
/////////////////////////////////////////////////////// MOVE ///////////////////////////////////////////////////////


void H_bridge_move(Direction dir){
	switch (dir){
	case CCW:
		digitalWrite(motor.S1_pin, HIGH);
		digitalWrite(motor.S2_pin, LOW);
		digitalWrite(LED_BUILTIN,  HIGH);
		portENTER_CRITICAL(&encoder.mutex);
		motor.spinning = true;
		motor.direction = Direction::CCW;
		portEXIT_CRITICAL(&encoder.mutex);
		break;

	case CW:
		digitalWrite(motor.S1_pin, LOW);
		digitalWrite(motor.S2_pin, HIGH);
		digitalWrite(LED_BUILTIN,  HIGH);
		portENTER_CRITICAL(&encoder.mutex);
		motor.spinning = true;
		motor.direction = Direction::CW;
		portEXIT_CRITICAL(&encoder.mutex);
		break;
	
	default:
		H_bridge_stop();
		break;
	}
}

void H_bridge_stop(){
	digitalWrite(motor.S1_pin, LOW);
	digitalWrite(motor.S2_pin, LOW);
	digitalWrite(LED_BUILTIN,  LOW);

	motor.last_move_time = millis();

	delay(200);

	motor.spinning = false;
	motor.direction = UNKNOWN;
}

bool H_bridge_home_calibration(){
	Serial.println(F("Start Homing operation..."));


	if( limitSwitch.pressed || !digitalRead(limitSwitch.PIN) ){
		Serial.println(F("Dome is already at home"));
		Encoder_clear_all_target_positions();
		H_bridge_stop();
		return true;
	}
	static Direction last_homing_direction = UNKNOWN;

	/** even tough home calibration is used when current position could be wrong
	 * and should not depend on current position we can still use it to try finding 
	 * the shortest path */
	if(encoder.currentPosition > 0 && encoder.fullRotation > 0 && ((encoder.currentPosition % encoder.fullRotation) > (encoder.fullRotation*.5))){
		last_homing_direction = CW;
		H_bridge_move(Direction::CW);
	}
	else if(encoder.currentPosition == 0 && last_homing_direction != UNKNOWN){
		/* if we give twice homing position, since the system overshoot by a bit it will do a 360 rotation */
		last_homing_direction = (last_homing_direction == CW ? CCW : CW);
		H_bridge_move(last_homing_direction);
	}
	else {
		last_homing_direction = CCW;
		H_bridge_move(Direction::CCW); //note: this is used also if fullRotation or CurrentPosition is invalid
	}

	limitSwitch.pressed = false; //resetting condition
	unsigned long start = millis();
	
	///NOTE: De Morgan's rule on !(limitSwitch.pressed || !digitalRead(limitSwitch.PIN))
	while(!limitSwitch.pressed && digitalRead(limitSwitch.PIN)){
		//safety timeout
		if((millis() - start) > FIVE_MINUTES_MS){ //5 minutes in millis
			H_bridge_stop();
			Encoder_clear_all_target_positions();
			Encoder_clear_all_HW_counters();
			Serial.println(F("[ERROR] Homing Timeout"));
			#ifdef USE_WIFI
				tcp_send_error_message("home_calibration exceeded 5 minutes timeout", Tcp_error_codes::HOMING_CALIBRATION_TIMEOUT_TCP_ERROR_CODE);
			#endif //USE_WIFI
			return false;
		}
		#ifdef USE_WIFI
		static unsigned long lastHandle = 0;
		if (millis() - lastHandle > 50 ){
			http_server.handleClient();
			lastHandle = millis();
		}
		#endif	
		delay(10);
	}

	H_bridge_stop();

	Encoder_clear_all_target_positions();
	Encoder_clear_all_HW_counters();
	Encoder_update();

	encoder.currentPosition = 0;
	encoder.currentDegrees  = 0;


	Serial.println(F("Homing operation complete"));
#ifdef USE_WIFI
	JsonDocument doc;
	doc[J_DOME_STATUS] = "ok";
	doc[J_ENCODER_CURRENT_POSITION_TKS] = encoder.currentPosition;
	doc[J_ENCODER_CURRENT_POSITION_DEG] = encoder.currentDegrees;
	tcp_send_message(doc);
#endif //USE_WIFI
	return true;
}


bool H_bridge_handle_automatic_control(){

	if(encoder.targetPosition == ENCODER_NO_TARGET_POSITION) return false;

	if(abs(encoder.currentPosition - encoder.targetPosition) <= ENCODER_ACCURACY){
		H_bridge_stop();
		Encoder_clear_all_target_positions();
#ifdef USE_WIFI
		JsonDocument doc;
		doc[J_DOME_STATUS] = "ok";
		doc[J_ENCODER_CURRENT_POSITION_TKS] = encoder.currentPosition;
		doc[J_ENCODER_CURRENT_POSITION_DEG] = encoder.currentDegrees;
		tcp_send_message(doc);
#endif //USE_WIFI
		return true;
	}
	return false;
}


void H_bridge_handle_diagnostic_operations(){
	if(cout_full_rotation_requested){
      Encoder_countTicksFullRotation();
      cout_full_rotation_requested = false;
    }
    if(homing_requested || bttExternalReset.pressed || bttReset.pressed){
	  bttExternalReset.pressed = bttReset.pressed = false;
      H_bridge_home_calibration();
      homing_requested = false;
    }
}
/////////////////////////////////////////////////////// MANUAL ///////////////////////////////////////////////////////

#ifdef USE_BUTTONS

void H_bridge_handle_manual_control(){
	if(motor.manual_control == false) return;

	bool CW  = bttClockwise.pressed;
	bool CCW = bttCounterClockwise.pressed;

	if(encoder.targetPosition != ENCODER_NO_TARGET_POSITION){
		Encoder_clear_all_target_positions();
	}

#ifdef USE_OLED_DISPLAY
		static bool print_once = true;
        if( CW  && print_once )  display.displayMessage(bttClockwise.message);
		if( CCW && print_once ) display.displayMessage(bttCounterClockwise.message);
		print_once = false;
#endif //USE_OLED_DISPLAY

	if (CW || CCW) {
		motor.direction = CW ? Direction::CW : Direction::CCW;
        H_bridge_move(motor.direction);
    } else {
        H_bridge_stop();
        motor.manual_control = false; 
#ifdef USE_OLED_DISPLAY
		print_once = true;
#endif
    }
}
#endif //USE_BUTTONS

Direction H_bridge_hw_direction(){
	bool S1_CCW = fast_digitalRead(motor.S1_pin);
	bool S2_CW  = fast_digitalRead(motor.S2_pin);

	Direction current_direction = S1_CCW ? Direction::CCW : S2_CW ? Direction::CW : Direction::UNKNOWN;

	return current_direction;
}


#endif //_H_BRIDGE_CPP_