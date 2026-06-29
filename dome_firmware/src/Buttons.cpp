#include "dome_config.h"

#ifndef _BUTTONS_CPP_
#define _BUTTONS_CPP_


void IRAM_ATTR bttClickISR(void* arg){
	Button* btn = static_cast<Button*>(arg);
	if(!btn->isr_enabled) return;
		btn->isr_enabled = false;
	btn->pressed = fast_digitalRead(btn->PIN);
	motor.manual_control = true;
}

void IRAM_ATTR limitSwitchISR(void* arg){
	Button* btn = static_cast<Button*>(arg);
	if(!btn->isr_enabled) return;
		btn->isr_enabled = false;
	btn->pressed = !fast_digitalRead(btn->PIN);
}


void all_buttons_init(){
	#ifdef USE_BUTTONS
	//setting pinMode
	pinMode (bttReset.PIN, 			  INPUT_PULLDOWN);
	pinMode (bttExternalReset.PIN,    INPUT_PULLDOWN);
	pinMode (bttClockwise.PIN,        INPUT_PULLDOWN);
	pinMode (bttCounterClockwise.PIN, INPUT_PULLDOWN);
	#endif //USE_BUTTONS
	pinMode (limitSwitch.PIN,         INPUT_PULLUP);  
	//clearing internal flags
	#ifdef USE_BUTTONS
	detachInterrupt (digitalPinToInterrupt(bttReset.PIN));
	detachInterrupt (digitalPinToInterrupt(bttClockwise.PIN));
	detachInterrupt (digitalPinToInterrupt(bttCounterClockwise.PIN));
	detachInterrupt (digitalPinToInterrupt(bttExternalReset.PIN));
	#endif //USE_BUTTONS
	detachInterrupt (digitalPinToInterrupt(limitSwitch.PIN));
	
	//clearing buffer GPIO
	#ifdef USE_BUTTONS
	digitalRead(bttReset.PIN);	
	digitalRead(bttExternalReset.PIN);	
	digitalRead(bttClockwise.PIN);
	digitalRead(bttCounterClockwise.PIN);
	#endif //USE_BUTTONS
	digitalRead(limitSwitch.PIN);	
	//attaching ISR
	#ifdef USE_BUTTONS
	attachInterruptArg (digitalPinToInterrupt(bttReset.PIN),            bttClickISR,(void*)&bttReset, 			 CHANGE);
	attachInterruptArg (digitalPinToInterrupt(bttClockwise.PIN),        bttClickISR,(void*)&bttClockwise, 		 CHANGE);
	attachInterruptArg (digitalPinToInterrupt(bttCounterClockwise.PIN), bttClickISR,(void*)&bttCounterClockwise, CHANGE);
	attachInterruptArg (digitalPinToInterrupt(bttExternalReset.PIN),    bttClickISR,(void*)&bttExternalReset,    CHANGE);
	#endif //USE_BUTTONS
 	attachInterruptArg (digitalPinToInterrupt(limitSwitch.PIN),      limitSwitchISR,(void*)&limitSwitch,        FALLING);
	Serial.println("Buttons initialized");
}

void buttons_enable_all_buttons_isrs(){
	bttReset.isr_enabled = true;
	bttClockwise.isr_enabled = true;
	bttCounterClockwise.isr_enabled = true;
	bttExternalReset.isr_enabled = true;
	limitSwitch.isr_enabled = true;
}

#endif //_BUTTONS_CPP_