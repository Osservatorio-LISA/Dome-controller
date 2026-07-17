/** @file dome_config.cpp
 * @author Alessandro Maryni
 * 
 * @brief hosts all data types, function definition and pin config
*/
#ifndef _CONFIG_H_
#define _CONFIG_H_

#undef USE_BUTTONS
#define USE_BUTTONS

#undef  USE_OLED_DISPLAY
#define USE_OLED_DISPLAY

#undef USE_WIFI
#define USE_WIFI

/** ------------------------ BUGS AND TODOS -----------------------------------
 *  BUGS:
 *  The firmware works fine in simulation upon uploading it to the hardware some problems acurred:
 *   - User exposed buttons are connected directly to H-bridge skipping the ESP32 or comes with too low voltage,
 * 	   can be verified by the absent of prints when moving dome manually. Maybe check hardware pinout, I copied
 * 	   Castagno's one but maybe he changed something after latest commit.
 *   - When counting full rotation it will exit the loop as if limit_switch was pressed even though it didn't
 * 	   this bug does not appear in homing operation
 *   - Oled display seems to stop working after some uploads but i didn't change Oled display code that much
 *     from previous code and I most importantly did't change Init operations
 *   
 * 	TODOS:
 * 	 - it would be nice to be able to stop homing or countin operation if someone 
 * 	   presses any buttons, this should be easy to add just brake loop if manual_control is true
 * 	   but since I am unable to test it I will not add this feature.
 *   - Count again full_count_rotation
 * 
 */


////////////////////////////////// DEFINES ///////////////////////////////////////////////////
/**
 * For versioning we use the convention 'Major.minor.patch':
 * - Major is used if changes introduces backword API incompatibilities.
 * - Minor is used for all changes that don't introduce backword API incompatibility.
 * - patch is used for bug fixing or minor changes
 */
#define FIRMWARE_VERSION "4.1.0"

/* max error allowed in position calculations expressed in ticks, should be >= 0*/
#define ENCODER_ACCURACY 1
/* 
 * Max error allowed after current position exceeds max calculated ticks (using Encoder_countTicksFullRotation) 
 * Before throwing an error.
 */
#define ERROR_MARGIN 5

/* Useful time conversions */

#define TWO_SECONDS_MS  2000
#define FOUR_SECONDS_MS 4000
#define THIRTY_SECONDS_MS 30000
#define TWO_MINUTES_MS  120000
#define FIVE_MINUTES_MS 300000

#define US_TO_MS 1000 		//converts micro seconds into milliseconds, use with us();
#define US_TO_S  1000000	//converts micro seconds into seconds     , use with us();

#define MS_TO_S  1000   	//converts milli seconds into seconds	  , use with millis();

/* Types declarations */
typedef enum direction_t {
  CCW = -1,
  UNKNOWN,
  CW,
} Direction;

extern bool homing_requested;
extern bool cout_full_rotation_requested;

//////////////////////////////////////////////////////////////////////////////////////////////

#include "soc/soc.h"
#include "soc/gpio_reg.h"
#include "esp_timer.h"

/** @brief a 1 clock operation to read from a GPIO 
 * 	use instead of digitalRead() in ISR, since this function read directly GPIO register
 * 	it is good practice to initialize the pin via pinMode(PIN, INPUT); */
/// @param PIN the pin to read from
inline bool fast_digitalRead(int PIN){
    if (PIN < 32) {
        return (REG_READ(GPIO_IN_REG) & (1UL << PIN)) != 0;
    } else {
        return (REG_READ(GPIO_IN1_REG) & (1UL << (PIN - 32))) != 0;
    }
}

/** @brief 250 clock cycle operation to get time since reset (~100 less than millis() )
 * use instead of millis() in ISR, note that returns the time in microseconds
 */
inline uint32_t us(){
	return (uint32_t)esp_timer_get_time();
}
////////////////////////////////// HTTP & TCP //////////////////////////////////////////////////
#ifdef USE_WIFI
/** NOTE: for better info on how to use http & tcp functions read start of server.cpp */

#include <WiFi.h>
#include <WebServer.h>
#include <ArduinoJson.h>
#include <lwip/sockets.h> //used to parse IPv4 address

/*---------------------------------- Http status codes --------------------------------------  */
#define HTTP_STATUS_OK 		    200 //request is ok and response is in body
#define HTTP_STATUS_ACCEPTED    202 //request is accepted but not processed yet
#define HTTP_STATUS_OK_NO_BODY  204 //request is ok but there is no http body <- our case, response is TCP
#define HTTP_STATUS_BAD_REQUEST 400 // syntax errors in the call		
#define HTTP_STATUS_NOT_FOUND 	404 // page not found
#define HTTP_STATUS_RETRY_WITH  449 // Microsoft extention, used if tcp is not yet calibrated by heartbeat
/*---------------------------------- Tcp error codes --------------------------------------  */
typedef enum {
	CRASH_TCP_ERROR_CODE = -10,
	NO_FULL_ROTATION_TCP_ERROR_CODE,
	NO_CURRENT_POSITION_TCP_ERROR_CODE,
	HOMING_CALIBRATION_TIMEOUT_TCP_ERROR_CODE,
	POSITION_OUT_OF_BOUNDS_TCP_ERROR_CODE,
	//erro messages should be always negative
	__tcp_error_coders_count__
} Tcp_error_codes;
static_assert(__tcp_error_coders_count__ <= 0 && "tcp_error_codes values are greater or equal than zero ");

/*---------------------------------- Tcp message markers --------------------------------------  */
#define TCP_MESSAGE_BEGIN_CHAR '@'
#define TCP_MESSAGE_BEGIN_STR "@"
#define TCP_MESSAGE_END_CHAR '$'
#define TCP_MESSAGE_END_STR "$"
#define TCP_MESSAGE_DATA_LEN 128

/* 
to check if a request has a body you should use
	http_server.hasArg("plain");
this define makes it clearer
*/
#define HTTP_BODY "plain"

/** 
 http_structure level 2 REST (no Hypermedia content):
 /dome/						   
    /status/                   <- GET: return complete status dump in Json format
        encoder/               <- GET: current_positions, targets, ticks     
										-query (optional)[key=key_name for each desired key]
        motor/                 <- GET: if we are spinning, direction other
        system/                <- GET: uptime, firmware versione, esp data

    /position/                 <- PUT: sets target position 
										- query (required) [mode=abs/rel & unit=deg/tks & value=(angle)]
										NOTE: this is not pure REST, here mode,unit&value should be in the body
											  of the request. This way is more efficient since we do not allocate 
											  the body in ram and we do not parse it. Might change it later.
                               <- GET: get positions         
							   			- query (optional) [unit=deg/tks]

	/display/                  <- POST: display custom message on dome display,
										message must be raw text in body

    /operations/               <- atomic actions and maintenance (POST because it's not idempotent)
        reboot                 <- POST: reboot hardware
		reset                  <- POST: software reset
        homing                 <- POST: request homeing calibration
        backup                 <- POST: saves current position to EEPROM
		calibrate-rotation     <- POST: request full rotation ticks count
		emergency-stop		   <- ANY:  halts the dome
		
	/network/
		tcp-socket 	   		   <- PUT:  sets tcp-server socket config (ip , port),
										ip is necessary, port is 7000 by default
										set this params via query (not 100% REST but saves ram. Might change it later.)
							   <- GET: get current tcp socket

    /diagnostic/               <- diagnostic operation
        heartbeat              <- GET: quick connectivity check
 */

/** define to help with sending and receiving 
 * @note const char* so it is saved once in eeprom
*/
extern const char* J_DOME_STATUS;
extern const char* J_DOME_ERROR_REASON;
extern const char* J_DOME_ERROR_CODE;
extern const char* J_ENCODER_CURRENT_POSITION_TKS;
extern const char* J_ENCODER_CURRENT_POSITION_DEG;
extern const char* J_ENCODER_FULL_ROTATION_TKS;
extern const char* J_ENCODER_TARGET_POSITION_TKS;
extern const char* J_ENCODER_TARGET_POSITION_DEG;
extern const char* J_MOTOR_TIME_SINCE_MOVE;
extern const char* J_MOTOR_DIRECTION;
extern const char* J_MOTOR_SPINNING;
extern const char* J_DOME_FIRMWARE_VERSION;
extern const char* J_DOME_UPTIME;
extern const char* J_DOME_ESP_MODEL;
extern const char* J_DOME_ESP_CORE_COUNT;

extern const char* J_STATUS_OK ;

/* max tcp connection attempts before throwing and error*/
#define MAX_ATTEMPT 30

extern WebServer  http_server;

extern String  tcp_server_IP;
extern uint16_t tcp_server_port;
extern WiFiClient tcp_client;

/** Handle tcp events */ 
bool tcp_connect();
bool tcp_send_message( String & msg);
bool tcp_send_message( const char* msg = J_STATUS_OK);
bool tcp_send_message( JsonDocument& doc );
void tcp_send_error_message(const char* error_reason, const int error_code);
void tcp_disconnect( char* exit_msg = nullptr );

/** Handle http events */
void http_init();
// status // 
void http_encoder_GET_query();
void http_motor_GET();
void http_system_GET();
void http_status_GET();
// position //
void http_position_GET();
void http_position_PUT();
// display //
void http_display_POST();
// operations  //
void http_reboot_POST();
void http_reset_POST();
void http_homing_POST();
void http_backup_POST();
void http_calibrate_rotation_POST();
void http_emergency_stop_ANY();
// network //
void http_tcp_socket_PUT();
void http_tcp_socket_GET();
// diagnostic //
void http_heartbeat_GET();


#endif //USE_WIFI
//////////////////////////////////////////////////////////////////////////////////////////////

////////////////////////////////// BUTTONS ///////////////////////////////////////////////////
#ifdef USE_BUTTONS	

#include <stdint.h>
#include <Wire.h>
#include <WString.h>

#define BUTTON_DEBOUNCE_TIME_MS 50 

struct Button {
	const uint8_t PIN; 		// pin of the micro controller connected to the button
	volatile bool pressed; 	//actual status of the button
	volatile bool isr_enabled;
	volatile uint32_t time_since_last_press;
	const char*   message;  //message that gets displayed on the oled screen 
	//constructor
	Button(uint8_t btn_pin , const char* btn_message) : PIN( btn_pin ), message(btn_message){
		time_since_last_press = 0;
		pressed = false;
		isr_enabled = true;
	};
};

extern bool needUpdate ; 			//
extern Button limitSwitch ;			//external button to indicate that the dome is at limit 
#ifdef USE_BUTTONS
extern Button bttReset ;			//onboard 'reset' button to reset the dome's position
extern Button bttExternalReset ;	//external 'reset' button to reset the dome's position
extern Button bttClockwise ;		//external button to move dome ClockWise
extern Button bttCounterClockwise ;	//external button to move dome Counter Clock Wise


/// @brief ISR that updates all button status
void IRAM_ATTR bttClickISR(void* Button);

#endif //USE_BUTTONS
/// @brief ISR for limitswitch
void IRAM_ATTR limitSwitchISR(void* Button);

void all_buttons_init();
void buttons_enable_all_buttons_isrs();

#endif //USE_BUTTONS
//////////////////////////////////////////////////////////////////////////////////////////////////////

////////////////////////////////////////// ENCODER ///////////////////////////////////////////////////
/**
 * @brief Encoder Management System
 * This module manages the dome's position tracking using the ESP32 Hardware 
 * Pulse Counter (PCNT) peripheral. By offloading the pulse counting to the 
 * hardware layer, it prevents Wi-Fi and HTTP network operations signals from 
 * halting ISRs of the single-core CPU, missing ticks.
 */
#include <Preferences.h>
#include "driver/pcnt.h"

#define RO_MODE false
#define RW_MODE true

#define ENCODER_NO_DATA 				 0
#define ENCODER_FAILED_GET_DATA          -1
#define ENCODER_NO_CURRENT_POSITION      -2
#define ENCODER_NO_FULL_ROTATION		 -3
#define ENCODER_NO_TARGET_POSITION 		 -999

#define ENCODER_MEASURED_FULL_COUNT_ROTATION 451 

#define ENCODER_PCNT_FILTER_MS 50


struct Encoder {

	uint8_t Sector_1_pin;
	uint8_t Sector_2_pin;
	uint8_t Sector_3_pin;

	/// @note unt32_t would be better but i need negative values for errors, 31 bits should be enough
	int32_t currentPosition;  ///current position in ticks
	int32_t currentDegrees;   ///current position in degrees
	int32_t fullRotation;     ///number of encoder rotation corresponding to a full rotation of the dome

	int16_t prev_target_ticks;
	int16_t prev_angle_ticks;

	int32_t targetPosition;   ///desired position in ticks
	int32_t targetDegrees;	  ///desired position in degrees

	portMUX_TYPE mutex;	      //mutex for safe read of data

	Encoder(uint8_t sect1_pin, uint8_t sect2_pin , uint8_t sect3_pin ){
		currentPosition = currentDegrees = fullRotation = ENCODER_NO_DATA;
		targetDegrees = targetPosition = ENCODER_NO_TARGET_POSITION;
		prev_target_ticks = prev_angle_ticks = ENCODER_NO_TARGET_POSITION;

		Sector_1_pin = sect1_pin;
		Sector_2_pin = sect2_pin;
		Sector_3_pin = sect3_pin;

		mutex = portMUX_INITIALIZER_UNLOCKED;
	}
};

extern Preferences esp_flash;
extern Encoder 	   encoder;

void Encoder_init();

/**  LOW LEVEL ENCODER FUNCTIONS
 * this code is responsible for interpreting the three phase encoder of
 * dome and evaluating current position
*/
void    Encoder_config_HW_counter(pcnt_unit_t unit, uint8_t gpio);
int16_t Encoder_get_abs_HW_counters();
void    Encoder_clear_all_HW_counters();
bool    Encoder_evaluate_and_update_current_position();
void 	Encoder_update();

/**  HIGH LEVEL ENCODER FUNCTIONS
 * this code is responsible for evaluating targets positions and conversions
 * between position units
 */
int32_t Encoder_convertTicksToDegrees( int32_t ticks );
int32_t Encoder_convertDegreesToTicks( int32_t deg   );
void 	Encoder_set_target_abs( uint16_t target_ticks );
void 	Encoder_set_target_rel( int16_t angle_ticks);
void    Encoder_clear_all_target_positions();

inline void Encoder_set_target_abs_deg( uint16_t target_deg ){
	return Encoder_set_target_abs( Encoder_convertDegreesToTicks(target_deg % 360));
}
inline void Encoder_set_target_rel_deg( int16_t angle_deg ){
	return Encoder_set_target_rel( Encoder_convertDegreesToTicks(angle_deg % 360));
}
int32_t Encoder_countTicksFullRotation();

/** EEPROM interface */
int32_t  Encoder_getIntData (const char* key);
void     Encoder_saveData (const char *key , int32_t data);

//////////////////////////////////////////////////////////////////////////////////////////////////////

/////////////////////////////////////////// H-BRIDGE /////////////////////////////////////////////////
struct H_Bridge{
	uint8_t S1_pin;
	uint8_t S2_pin;

	bool spinning;
	unsigned long last_move_time;
	Direction direction;
	volatile bool manual_control;

	H_Bridge( uint8_t S1Pin, uint8_t S2Pin ) : S1_pin(S1Pin), S2_pin(S2Pin) , direction(UNKNOWN){
		last_move_time = 0;
		spinning = false;
		manual_control = false;
	};
};	

extern H_Bridge motor;

void H_bridge_init();
void H_bridge_move(Direction dir);
void H_bridge_stop();

bool H_bridge_home_calibration();

Direction H_bridge_hw_direction();

bool H_bridge_handle_automatic_control();
void H_bridge_handle_diagnostic_operations();

#ifdef USE_BUTTONS
	void H_bridge_handle_manual_control();
#endif //USE_BUTTONS

//////////////////////////////////////////////////////////////////////////////////////////////////////

///////////////////////////////////////// OLED DISPLAY ///////////////////////////////////////////////
#ifdef USE_OLED_DISPLAY

#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

#define SCREEN_WIDTH 128 /// OLED display width, in pixels
#define SCREEN_HEIGHT 64 /// OLED display height, in pixels
#define OLED_RESET -1 /// Reset pin # (or -1 if sharing Arduino reset pin)
#define SCREEN_ADDRESS 0x3C ///Oled Screen Address for initialization

class DomeDisplayOled {
public:
	String currentData; // Used to hold the l needUpdate data from server
    String FirstRow; // Used to hold the string that appears in the first display row
    bool secondRow; // indicates if the message should be displayed in the second row
    int rowCounter; // Used to print to the to the correct row

    DomeDisplayOled();
    ~DomeDisplayOled(){};

    void initDisplay();
    void printStatusBar(int wifi_status, int Dome_position);
    void displayMessage(String message);
    void printWifiStatus(int wifi_Status, String serverIP = "None");
    void printPositionStatus(int position);
	void updateDisplay(uint16_t update_period_ms = 500);

private:
    Adafruit_SSD1306 display;
};

extern DomeDisplayOled display;

#endif //USE_OLED_DISPLAY
//////////////////////////////////////////////////////////////////////////////////////////////////////

/*--------------------------------------- PIN SECTION --------------------------------------------- */


#if defined(CONFIG_IDF_TARGET_ESP32S2)
	#define LED_INTEGRATED 15 	///LED pin
	#define S1_PIN 11 			///Selector pin 1 for the relays
	#define S2_PIN 9 			///Selector pin 2 for the relays
#else //ESP32_devkitV1
	#define LED_INTEGRATED 2	 ///LED pin
	#define S1_PIN 			16 	 ///Selector pin 1 for the relays
	#define S2_PIN 			17 	 ///Selector pin 2 for the relays
#endif // defined(CONFIG_IDF_TARGET_ESP32S2)
#ifdef USE_OLED_DISPLAY
	#if defined(CONFIG_IDF_TARGET_ESP32S2)
		#define SCL_PIN 39			///I2C SCL pin
		#define SDA_PIN 37			///I2C SDA pin
	#else //ESP32_devkitV1
		#define SCL_PIN 32 			///I2C SCL pin
		#define SDA_PIN 33 			///I2C SDA pin
	#endif // defined(CONFIG_IDF_TARGET_ESP32S2)
#endif //USE_OLED_DISPLAY

#ifdef USE_BUTTONS
	#if defined(CONFIG_IDF_TARGET_ESP32S2)
		#define BTT_CW     18 		///Clockwise button pin
		#define BTT_CCW    16 		///Counter Clockwise button pin
		#define BTT_RST    33 		///position Reset button pin
		#define BTT_EXT_RST 7		///external position reset button	
	#else //ESP32_devkitV1
		#define BTT_CW      25 		///Clockwise button pin
		#define BTT_CCW     26 		///Counter Clockwise button pin
		#define BTT_RST 	18 		///position Reset button pin
		#define BTT_EXT_RST 19 		///external position reset button
	#endif // defined(CONFIG_IDF_TARGET_ESP32S2)
#endif // USE_BUTTONS

#if defined(CONFIG_IDF_TARGET_ESP32S2)
	#define BTT_END    35 	    ///Limit switch button pin
#else //ESP32_devkitV1
	#define BTT_END 	 4 		///Limit switch button pin
#endif // defined(CONFIG_IDF_TARGET_ESP32S2)

#if defined(CONFIG_IDF_TARGET_ESP32S2)
	#define ENCODER1 10 ///Encoder pin
	#define ENCODER2 3 ///Encoder pin
	#define ENCODER3 5 ///Encoder pin
#else //ESP32_devkitV1	
	#define ENCODER1 21 		///Encoder pin interrupt needed
	#define ENCODER2 22 		///Encoder pin interrupt needed
	#define ENCODER3 23 		///Encoder pin interrupt needed
#endif // defined(CONFIG_IDF_TARGET_ESP32S2)

#endif // _CONFIG_H_