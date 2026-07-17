#include "dome_config.h"

#ifndef _ENCODER_CPP_
#define _ENCODER_CPP_


void Encoder_init(){
    // initializing HW counters
    Encoder_config_HW_counter(PCNT_UNIT_0, encoder.Sector_1_pin);
    Encoder_config_HW_counter(PCNT_UNIT_1, encoder.Sector_2_pin);
    Encoder_config_HW_counter(PCNT_UNIT_2, encoder.Sector_3_pin);

    //get critical data from Esp_flash memory
    encoder.currentPosition = Encoder_getIntData("currentPosition");
    encoder.fullRotation    = Encoder_getIntData("fullRotation");

    ///DEBUG:
    encoder.currentPosition = 0;
    encoder.fullRotation = ENCODER_MEASURED_FULL_COUNT_ROTATION;
    ///

    if(encoder.fullRotation == ENCODER_NO_FULL_ROTATION || encoder.fullRotation == ENCODER_FAILED_GET_DATA){
        Serial.println("No full rotation data found, setting counted value"); 
        encoder.fullRotation = ENCODER_MEASURED_FULL_COUNT_ROTATION;
        encoder.currentPosition = 0;
    }
    else if(encoder.currentPosition == ENCODER_NO_CURRENT_POSITION || encoder.currentPosition == ENCODER_FAILED_GET_DATA){
        Serial.println("No current position data found, resetting position");
        while(!H_bridge_home_calibration()){
            Serial.println("New attempt...");
        }
        encoder.currentPosition = 0;
    }

    assert(encoder.currentPosition != ENCODER_FAILED_GET_DATA);
    assert(encoder.fullRotation    != ENCODER_FAILED_GET_DATA);

    Serial.print("Current position: ");
    Serial.println(encoder.currentPosition);
    encoder.currentDegrees = Encoder_convertTicksToDegrees(encoder.currentPosition);
    Serial.print("     In degrees: ");
    Serial.println(encoder.currentDegrees);
    Serial.print("Number of encoder clicks for a full rotation: ");
    Serial.println(encoder.fullRotation);

    Serial.println("Encoder initialized");
}

/* --------------------------------------------- LOW LEVEL ENCODER ------------------------------------------*/
void Encoder_config_HW_counter(pcnt_unit_t unit, uint8_t gpio){
    pinMode(gpio, INPUT_PULLUP);
    pcnt_config_t pcnt_config = {
        .pulse_gpio_num = gpio,
        .ctrl_gpio_num  = PCNT_PIN_NOT_USED, // no control pin
        .lctrl_mode     = PCNT_MODE_KEEP,
        .hctrl_mode     = PCNT_MODE_KEEP,   
        .pos_mode       = PCNT_COUNT_DIS,   // watch for fall only
        .neg_mode       = PCNT_COUNT_INC,   // increment on falling 
        .counter_h_lim  = (int16_t)  32768, // 2^15-1
        .counter_l_lim  = (int16_t)  0,     /// is this ok?
        .unit           = unit,
        .channel        = PCNT_CHANNEL_0           
    };
    pcnt_unit_config(&pcnt_config);

    //adding a anti-glitch filter 
    /* we are ignoring pulses for ENCODER_PCNT_FILTER_MS */
    pcnt_set_filter_value(unit, pdMS_TO_TICKS(ENCODER_PCNT_FILTER_MS));
    pcnt_filter_enable(unit);

    pcnt_counter_clear(unit);
    pcnt_counter_resume(unit);
}

int16_t Encoder_get_abs_HW_counters(){
    int16_t s1_count = 0, s2_count = 0, s3_count = 0;
    portENTER_CRITICAL(&encoder.mutex);
    pcnt_get_counter_value(PCNT_UNIT_0, &s1_count);
    pcnt_get_counter_value(PCNT_UNIT_1, &s2_count);
    pcnt_get_counter_value(PCNT_UNIT_2, &s3_count);
    portEXIT_CRITICAL(&encoder.mutex);  
    return abs(s1_count + s2_count + s3_count);
}

void Encoder_clear_all_HW_counters(){
    portENTER_CRITICAL(&encoder.mutex);
    pcnt_counter_clear(PCNT_UNIT_0);
    pcnt_counter_clear(PCNT_UNIT_1);
    pcnt_counter_clear(PCNT_UNIT_2);
    portEXIT_CRITICAL(&encoder.mutex);
}

bool Encoder_evaluate_and_update_current_position(){

    int16_t delta_ticks = Encoder_get_abs_HW_counters();
    static Direction last_direction = motor.direction;

    if(delta_ticks == 0) return false; //there was no movement

    int32_t new_position = encoder.currentPosition + delta_ticks * static_cast<int8_t>(last_direction);

    if(motor.direction == Direction::UNKNOWN){
        /**
        * i don't know why but using top most buttons will not set interrupts so 
        * the only thing we can try is to get direction from pins.
        */
        motor.direction = H_bridge_hw_direction();
    }
    last_direction = motor.direction;

    ///DEBUG:
    Serial.print("current_position: ");Serial.println(encoder.currentPosition);
    Serial.print("motor_direction: "); Serial.println(motor.direction);
    Serial.print("delta_ticks:  "); Serial.println(delta_ticks);
    Serial.print("new_position: "); Serial.println(new_position);
    ///

    /** 
     * since i cannot guarantee that encoder.fullRotation is 100% accurate
     * i just add them, if we cross limitswitch currentposition 
     * will be set to 0 thus not loosing accuracy 
     * some check is necessary, ERROR_MARGIN is currently 5
     */
    if(new_position > encoder.fullRotation + ERROR_MARGIN){
        Serial.println("error, out of bounds");
        H_bridge_stop();
        #ifdef USE_WIFI
            tcp_send_error_message("out of bounds: position in tks is more than full ticks rotation", Tcp_error_codes::POSITION_OUT_OF_BOUNDS_TCP_ERROR_CODE );
        #endif //USE_WIFI
        #ifdef USE_OLED_DISPLAY
            display.displayMessage("OUT OF BOUNDS");
        #endif//USE_OLED_DISPLAY
    } 
    else if(new_position < 0){
        new_position += encoder.fullRotation + 1;
    }

    encoder.currentPosition = new_position;
    //Convert data to degrees 
    encoder.currentDegrees = Encoder_convertTicksToDegrees(encoder.currentPosition);

    // reset all counters
    Encoder_clear_all_HW_counters();
    return true;
}

void Encoder_update(){
    /** 
     * if dome is still on limitSwitch limitSwitch.pressed || !digitalRead(limitSwitch.PIN)
     * will constantly be true thus spamming "end of run reached" ad "END OF RUN".
     * setting a bool and checking it is way less CPU consuming than Serial.print.
     */
    static bool limitSwitchHandled = false;
    if(limitSwitch.pressed || !digitalRead(limitSwitch.PIN)){
        if(!limitSwitchHandled){
            Serial.println("end of run reached");
            #ifdef USE_OLED_DISPLAY
                display.displayMessage("END OF RUN");
            #endif //USE_OLED_DISPLAY
            encoder.currentPosition = 0;
            limitSwitchHandled = true;
        }
        limitSwitch.pressed = false;
    } else {
        limitSwitchHandled = false;
    }

    bool needSave = Encoder_evaluate_and_update_current_position();

    if(needSave && (millis() - motor.last_move_time > TWO_SECONDS_MS)){
       Encoder_saveData("currentPosition", encoder.currentPosition);
    }
    return; 
}
/* ----------------------------------------------------------------------------------------------------------*/
/* --------------------------------------------- HIGH LEVEL ENCODER -----------------------------------------*/
int32_t Encoder_convertTicksToDegrees(int32_t ticks){
    int degrees;
    if (encoder.fullRotation==0){
        Serial.println("Full rotation data not found.");
        return 0;
    }
    if(ticks<0){
        return ((ticks*360)/(encoder.fullRotation )) + 360;
    }
return (ticks*360)/(encoder.fullRotation);
}

int32_t Encoder_convertDegreesToTicks ( int32_t deg ){
    int ticks;
    if (encoder.fullRotation==0){
        Serial.println("Full rotation data not found.");
        return 0;
    }
    if(deg < 0 ){
        return ((deg * encoder.fullRotation) / 360) + encoder.fullRotation;
    }
    return (deg * encoder.fullRotation) / 360;
} 

void Encoder_set_target_abs( uint16_t target_ticks ){

    if(encoder.currentPosition == ENCODER_NO_CURRENT_POSITION){
        
		//  Serial.println("no current position, resetting to 0");
		//  while(!H_bridge_home_calibration()){
		//  	Serial.println("Could not reset to 0");
		//  	Serial.println("new attempt");
		//  } 
        #ifdef USE_WIFI
        tcp_send_error_message("unknown current position in 'Encoder_set_target_abs'", Tcp_error_codes::NO_CURRENT_POSITION_TCP_ERROR_CODE);
        #endif
        Encoder_clear_all_target_positions();
        return;
	}

	const int16_t half_full_ticks = encoder.fullRotation * 0.5; 
	static Direction move_dir = UNKNOWN;

	if(encoder.prev_target_ticks == ENCODER_NO_TARGET_POSITION && encoder.prev_target_ticks != target_ticks){
		encoder.prev_target_ticks = target_ticks;
		uint16_t full_rotation = encoder.fullRotation; //we assume that here fullRotation >= 0 -> no reading flash errors

		//getting target normalized
		int16_t target = encoder.prev_target_ticks % full_rotation;
		if( target < 0 ) target += full_rotation;

		encoder.targetPosition = target;
		encoder.targetDegrees  = Encoder_convertTicksToDegrees(encoder.targetPosition);

        // if we set target position == current position we exit immediately
        if(H_bridge_handle_automatic_control()) return;


		int16_t diff = target - encoder.currentPosition;
		if( diff > half_full_ticks ){
			diff -= full_rotation;
		}
		else if(diff < -half_full_ticks){
			diff += full_rotation;
		}

		if(diff > 0) move_dir = CW;
		else if(diff < 0) move_dir = CCW;
		else return;

		H_bridge_move(move_dir);
	} 
}

void Encoder_set_target_rel( int16_t angle_ticks){

    if(encoder.currentPosition == ENCODER_NO_CURRENT_POSITION){
		Serial.println("no current position, resetting to 0");
		while(!H_bridge_home_calibration()){
			Serial.println("Could not reset to 0");
			Serial.println("new attempt");
		} 
	}

	if(encoder.prev_angle_ticks == ENCODER_NO_TARGET_POSITION && encoder.prev_angle_ticks != angle_ticks){
	 	encoder.prev_angle_ticks = angle_ticks;

		int16_t goto_angle = angle_ticks % encoder.fullRotation;
        /// DEBUG:
		Serial.print("goto: ");Serial.println(goto_angle);
		Serial.print("Cp  : ");Serial.println(encoder.currentPosition);
        /// 
		if(goto_angle > 0){
			encoder.targetPosition = (encoder.currentPosition + goto_angle) % encoder.fullRotation;
			encoder.targetDegrees = Encoder_convertTicksToDegrees(encoder.targetPosition);
		}
		else if(goto_angle < 0){
			//since goto_angle is negative + -> -
			int temp = encoder.currentPosition + goto_angle;
			encoder.targetPosition = ( temp >= 0 ) ? (temp) : (encoder.fullRotation + temp);
			encoder.targetDegrees = Encoder_convertTicksToDegrees(encoder.targetPosition);
		}
        /// DEBUG:
		Serial.print("targ_pos: ");Serial.println(encoder.targetPosition);
        ///
        // if we set target position == current position we exit immediately
        if(H_bridge_handle_automatic_control()) return;
        // else we actuate h_bridge
		H_bridge_move(goto_angle > 0 ? Direction::CW : goto_angle < 0 ? Direction::CCW : Direction::UNKNOWN);
	}
}

void Encoder_clear_all_target_positions(){
	encoder.targetPosition    = ENCODER_NO_TARGET_POSITION;
	encoder.targetDegrees     = ENCODER_NO_TARGET_POSITION;
	encoder.prev_angle_ticks  = ENCODER_NO_TARGET_POSITION;
	encoder.prev_target_ticks = ENCODER_NO_TARGET_POSITION;
}

int32_t Encoder_countTicksFullRotation() {
    int32_t ticks = 0;

#ifdef USE_OLED_DISPLAY
        display.displayMessage("CNT TICKS...");
#endif //USE_OLED_DISPLAY
    /** bring the dome to the starting position */
    H_bridge_home_calibration();
    Encoder_clear_all_HW_counters();
    /** start rotation of dome until limitswitch is pressed */
    Serial.println("Starting rotation to count fullRot.");
    H_bridge_move(CCW);
    
    limitSwitch.pressed = false;
    unsigned long start = millis();
    //delay(1000); //DEBUG

    while (true){
        if(millis() - start > TWO_MINUTES_MS){
            Serial.println("FullRotation Timeout");
            ticks = -1;
            break;
        }
        if (millis() - start > THIRTY_SECONDS_MS) { //minimum delay to avoid false positive
            if(limitSwitch.pressed || !fast_digitalRead(limitSwitch.PIN)){
                limitSwitch.pressed = false;
                break;
            }
        }  else {
            limitSwitch.pressed = false;
        }
#ifdef USE_WIFI
		static unsigned long lastHandle = 0;
		if (millis() - lastHandle > 50 ) {
			http_server.handleClient();
			lastHandle = millis();
		}
#endif //USE_WIFI
        delay(10); //avoid watchdog
    }

    Serial.println("DONE");
    #ifdef USE_OLED_DISPLAY
    display.displayMessage("DONE!");
    #endif
    /** Turn off the motor after the dome has made a full rotation */
    H_bridge_stop();

    /** if ticks is -1 timeout was reached */
    if(ticks == -1){
        ticks = ENCODER_FAILED_GET_DATA;
        encoder.fullRotation = ENCODER_NO_FULL_ROTATION;
        Encoder_clear_all_target_positions();
#ifdef USE_WIFI
        tcp_send_error_message("countTicksFullRotation exceeded 5 minutes timeout", Tcp_error_codes::NO_FULL_ROTATION_TCP_ERROR_CODE);
#endif //USE_WIFI
    } else {
        /* updating  */
        ticks = Encoder_get_abs_HW_counters();
        Serial.print("Ticks counted:");
        Serial.println(ticks);
        Encoder_saveData("fullRotation", ticks);
        encoder.fullRotation = ticks;
        encoder.currentPosition = 0;
        /* sending results */
#ifdef USE_WIFI
        JsonDocument doc;
        doc[J_DOME_STATUS] = "ok";
        doc[J_ENCODER_FULL_ROTATION_TKS] = ticks;
        doc[J_ENCODER_CURRENT_POSITION_DEG] = 0;
        doc[J_ENCODER_CURRENT_POSITION_TKS] = 0;
        tcp_send_message(doc);
#endif //USE_WIFI
    }

    return ticks;
}


//////////////////// DEBUG!!! AVOID CONSUMING FLASH //////////////////////////////////
void Encoder_saveData (const char *key , int32_t data){
    /*
  esp_flash.begin("LISA", RW_MODE ); 

    if(strcmp(key, "fullRotation") == 0){
        esp_flash.putInt("fullRotation", data);
        Serial.println("Full rotation data saved.");
    } else if( strcmp(key, "currentPosition") == 0) {
        esp_flash.putInt("currentPosition", data);
        Serial.println("Current position data saved.");
#ifdef USE_OLED_DISPLAY
        display.displayMessage("POS SAVE");
#endif //USE_OLED_DISPLAY
    } else {
        Serial.printf("Invalid key value");
    }

    esp_flash.end();
    */
}

int32_t  Encoder_getIntData (const char* key){
    int32_t rv = ENCODER_FAILED_GET_DATA;
    esp_flash.begin("LISA", RO_MODE ); 

    if(strcmp(key, "fullRotation") == 0){
        rv = (int32_t)esp_flash.getInt("fullRotation",  ENCODER_NO_FULL_ROTATION );
    } else if( strcmp(key, "currentPosition") == 0) {
        rv = (int32_t)esp_flash.getInt("currentPosition", ENCODER_NO_CURRENT_POSITION );
    } else {
        Serial.printf("Invalid key value");
    }
    esp_flash.end();

    /// DEBUG:
    Serial.printf("returning %d\n", rv);
    /// 

    return rv;
}


#endif // _ENCODER_CPP_