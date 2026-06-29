/** @file server.cpp
 *  @author Alessandro Maryni
 * 
 * @brief Implementation of HTTP & TCP functions in dome_config.h
 * 
 * OVERVIEW:
 * This API follows the REST (Representational State Transfer) architecture for requests,
 * while responses are dispatched via TCP connection to the LISA main controller. 
 * This decoupled approach allows for better modularity within the LISA ecosystem.
 * 
 * WORKFLOW:
 * To extend or use this architecture, a basic understanding of <WebServer.h> is required.
 * 
 * 1. CALLBACKS & ROUTING
 *    To enable the server to answer a client request, each request must be 'mapped' 
 *    to a specific function. This process is called 'routing':
 *    
 *    http_server.on("/your/path", HTTP_METHOD, callback_function);
 *      
 *    Each `http_server.on()` call registers a (Path, Method) pair into an internal list.
 *    When a request arrives, the server dispatches it by searching this list linearly:
 *    - If a match is found, the associated callback function is executed.
 *    - If no match exists, the `.onNotFound()` handler is triggered (defaulting to 404).
 *    
 *    NOTE: Since the search is linear, registration order matters for performance 
 *    and to prevent "shadowing" (where a generic path might accidentally catch 
 *    a request intended for a more specific one).
 * 
 * 2. INPUT VALIDATION
 *    Query parameters are used to refine requests (e.g., filtering GET keys or 
 *    specifying units for a PUT command). 
 *    - Use `http_server.hasArg("key")` to check for URL parameters (?key=value).
 *    - Use `http_server.arg("key")` to access the value of that parameter.
 *    - To access the request body, use the HTTP_BODY macro instead of a specific "key".
 * 
 * 3. RESPONSES (Two-Layer System)
 *    This system issues TWO separate responses to ensure robust communication:
 *    - HTTP RESPONSES : Used for transmission status ONLY. 
 *      If the request is valid, return HTTP_STATUS_OK, HTTP_STATUS_OK_NO_BODY, 
 *      or HTTP_STATUS_ACCEPTED (if processing takes time). 
 *      The HTTP response should be sent as early as possible to free the connection.
 *      
 *    - TCP RESPONSES : Used for data payload ONLY. 
 *      This layer carries the actual status and data keys.
 *      NOTE: To be valid, every TCP message MUST include a "status" field set to 
 *      "ok" or "offline". Any other value is treated as an error by the controller.
 */

#include "dome_config.h"
#ifdef USE_WIFI

/** Handle tcp events */
bool tcp_connect(){
    if(tcp_client.connected()) return true;
    for(size_t attempt = 0; attempt < MAX_ATTEMPT; ++attempt) {
        if(tcp_client.connect(tcp_server_IP.c_str(), tcp_server_port)){
            return true;
        }
        delay(250);
    }
    return false;
}

bool tcp_send_message( JsonDocument& doc ){
    String msg;
    serializeJson(doc,msg);
    return tcp_send_message(msg);
}

bool tcp_send_message(const char* msg){
    String s_msg = msg;
    return tcp_send_message(s_msg);
}

bool tcp_send_message( String & msg ){ 
    if(!tcp_client || !tcp_client.connected()){
        tcp_connect();
    }
    /* 
    This won't work because in ESP32 there is not a tx buffer per say
    Data is send to FreeRTOS that will handle the message
    calling this function will always return 0 in an ESP32

    if(tcp_client.availableForWrite() < msg.length() + 2) {
        Serial.println(F("tcp TX buffer is full"));
        return false;
    }
    */

    msg = TCP_MESSAGE_BEGIN_CHAR + msg + TCP_MESSAGE_END_CHAR;

    Serial.print("sending: ");Serial.println(msg);
    size_t sent_bytes = tcp_client.write(msg.c_str());

    if(sent_bytes != msg.length() ){
        Serial.println(F("could not send message"));
        return false;
    }
    return true;
}

void tcp_send_error_message(const char* error_reason, const int error_code = 0){
    JsonDocument error;
    error[J_DOME_STATUS]       = "error";
    error[J_DOME_ERROR_REASON] = error_reason;
    error[J_DOME_ERROR_CODE]   = error_code;
    tcp_send_message(error);
}

void tcp_disconnect( const char* exit_msg = nullptr ){
    if(tcp_client.connected()){
        if(exit_msg!=nullptr){
            String ext = exit_msg;
            tcp_send_message(ext);
        }
        tcp_client.flush();
        tcp_client.stop();
    }
}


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

/** Handle http events */
void http_init(){
    if(WiFi.status() != WL_CONNECTED){
        Serial.println(F("could not initialize web, no wifi"));
        return;
    }

    Serial.println(F("Server initialisation"));

    /*  root */ 
    http_server.on("/", [](){
        http_server.send(HTTP_STATUS_OK, F("text/plain"), F("welcome to LISA dome!"));
    });

    /* status */
    http_server.on("/status/encoder", HTTP_GET, http_encoder_GET_query);
    http_server.on("/status/motor"  , HTTP_GET, http_motor_GET);
    http_server.on("/status/system" , HTTP_GET, http_system_GET);
    http_server.on("/status"        , HTTP_GET, http_status_GET); /** NOTE: 'root' paths must be at the end! */

    /* position */
    http_server.on("/position" , HTTP_PUT, http_position_PUT);
    http_server.on("/position" , HTTP_GET, http_position_GET);

    /* display */
    http_server.on("/display", HTTP_POST, http_display_POST);

    /* operations */
    http_server.on("/operations/reboot"              , HTTP_POST, http_reboot_POST);
    http_server.on("/operations/reset"               , HTTP_POST, http_reset_POST);
    http_server.on("/operations/homing"              , HTTP_POST, http_homing_POST);
    http_server.on("/operations/backup"              , HTTP_POST, http_backup_POST);
    http_server.on("/operations/calibrate-rotation"  , HTTP_POST, http_calibrate_rotation_POST);
    http_server.on("/operations/emergency-stop"      , HTTP_ANY , http_emergency_stop_ANY);

    /* network */
    http_server.on("/network/tcp-socket"   , HTTP_PUT , http_tcp_socket_PUT);
    http_server.on("/network/tcp-socket"   , HTTP_GET , http_tcp_socket_GET);


    /* diagnostic */
    http_server.on("/diagnostic/heartbeat", HTTP_GET, http_heartbeat_GET);

    /* Not Found */
    http_server.onNotFound([](){
        String method_str;
        switch (http_server.method()) {
            case HTTP_GET:     method_str = "GET";    break;
            case HTTP_POST:    method_str = "POST";   break;
            case HTTP_PUT:     method_str = "PUT";    break;
            case HTTP_DELETE:  method_str = "DELETE"; break;
            default:           method_str = "UNKNOWN";break;
        }
        Serial.printf("NOT_FOUND: %s %s\n", method_str, http_server.uri().c_str());
        http_server.send(HTTP_STATUS_NOT_FOUND);
    });

    http_server.begin();
    Serial.println(F("http_Server started!"));
}
  
// ========================================== STATUS ========================================== //
//http://dome/encoder?key=status&key=curretPosition&...
void http_encoder_GET_query(){
    http_server.send(HTTP_STATUS_OK_NO_BODY);
    JsonDocument doc;
    doc[J_DOME_STATUS] = "ok";

    uint8_t error_count = 0;
    bool send_all = (http_server.args() == 0);
    /* requested keys flags*/
    bool req_cur_deg = send_all, req_cur_tks = send_all, 
         req_tar_deg = send_all, req_tar_tks = send_all,
         req_full    = send_all, req_spin    = send_all;

    /* single pass O(N) */
    if (!send_all) {
        for (uint8_t i = 0; i < http_server.args(); i++) {
            if (http_server.argName(i) == "key") {
                String val = http_server.arg(i);
                if (val == J_ENCODER_CURRENT_POSITION_DEG) req_cur_deg = true;
                else if (val == J_ENCODER_CURRENT_POSITION_TKS) req_cur_tks = true;
                else if (val == J_ENCODER_TARGET_POSITION_DEG)  req_tar_deg = true;
                else if (val == J_ENCODER_TARGET_POSITION_TKS)  req_tar_tks = true;
                else if (val == J_ENCODER_FULL_ROTATION_TKS)    req_full    = true;
                else if (val == J_MOTOR_SPINNING)               req_spin    = true;
            } else {
                error_count = 0;
            }
        }
    }
    
    portENTER_CRITICAL(&encoder.mutex);
    if (req_cur_deg) doc[J_ENCODER_CURRENT_POSITION_DEG] = encoder.currentDegrees;
    if (req_cur_tks) doc[J_ENCODER_CURRENT_POSITION_TKS] = encoder.currentPosition;
    if (req_tar_deg) doc[J_ENCODER_TARGET_POSITION_DEG]  = (encoder.targetDegrees == ENCODER_NO_TARGET_POSITION) ? -1 : encoder.targetDegrees;
    if (req_tar_tks) doc[J_ENCODER_TARGET_POSITION_TKS]  = (encoder.targetPosition == ENCODER_NO_TARGET_POSITION) ? -1 : encoder.targetPosition;
    if (req_full)    doc[J_ENCODER_FULL_ROTATION_TKS]    = encoder.fullRotation;
    if (req_spin)    doc[J_MOTOR_SPINNING]               = motor.spinning;
    portEXIT_CRITICAL(&encoder.mutex);  

    if (error_count) doc["unknown-keys"] = error_count;
    tcp_send_message(doc);
}

void http_motor_GET(){
    http_server.send(HTTP_STATUS_OK_NO_BODY);
    JsonDocument doc;
    doc[J_DOME_STATUS] = "ok"; 
    portENTER_CRITICAL(&encoder.mutex);
    doc[J_MOTOR_DIRECTION] = motor.direction;
    doc[J_MOTOR_SPINNING]  = motor.spinning;
    doc[J_MOTOR_TIME_SINCE_MOVE] = millis() - motor.last_move_time;
    portEXIT_CRITICAL(&encoder.mutex); 
    tcp_send_message(doc);
}

void http_system_GET(){
    http_server.send(HTTP_STATUS_OK_NO_BODY);
    JsonDocument doc;
    doc[J_DOME_STATUS]            = "ok";
    doc[J_DOME_FIRMWARE_VERSION]  = FIRMWARE_VERSION;
    doc[J_DOME_UPTIME]            = esp_timer_get_time();
    doc[J_DOME_ESP_MODEL]         = ESP.getChipModel(); //class ESP makes it easier
    doc[J_DOME_ESP_CORE_COUNT]    = ESP.getChipCores(); 
    tcp_send_message(doc);
}

void http_status_GET(){
    http_server.send(HTTP_STATUS_OK_NO_BODY);
    JsonDocument doc;
    doc[J_DOME_STATUS] = "ok"; 
    portENTER_CRITICAL(&encoder.mutex);
    doc[J_MOTOR_DIRECTION] = motor.direction;
    doc[J_MOTOR_SPINNING]  = motor.spinning;
    doc[J_MOTOR_TIME_SINCE_MOVE] = millis() - motor.last_move_time;
    doc[J_ENCODER_CURRENT_POSITION_DEG] = encoder.currentDegrees;
    doc[J_ENCODER_CURRENT_POSITION_TKS] = encoder.currentPosition;
    doc[J_ENCODER_TARGET_POSITION_DEG] = (encoder.targetDegrees  == ENCODER_NO_TARGET_POSITION ) ? -1 : encoder.targetDegrees;
    doc[J_ENCODER_TARGET_POSITION_TKS] = (encoder.targetPosition == ENCODER_NO_TARGET_POSITION) ? -1 : encoder.targetPosition;
    doc[J_ENCODER_FULL_ROTATION_TKS] = encoder.fullRotation;
    portEXIT_CRITICAL(&encoder.mutex); 
    tcp_send_message(doc);
}
// ========================================== POSITION ========================================== //

//query (optional) [unit=deg/tks/all]
void http_position_GET(){
    if(http_server.args() > 1) { 
        http_server.send(HTTP_STATUS_BAD_REQUEST, F("text/plain"), F("Too many arguments"));
        return;
    }

    JsonDocument doc;
    doc[J_DOME_STATUS] = "ok";
    
    String unit = http_server.arg("unit");

    if(unit == "deg"){
        portENTER_CRITICAL(&encoder.mutex);
        doc[J_ENCODER_CURRENT_POSITION_DEG] = encoder.currentDegrees;
        portEXIT_CRITICAL(&encoder.mutex);
    } else if(unit == "tks"){
        portENTER_CRITICAL(&encoder.mutex);
        doc[J_ENCODER_CURRENT_POSITION_TKS] = encoder.currentPosition;
        portEXIT_CRITICAL(&encoder.mutex);
    } else if(unit == ""){ // default : we send both
        portENTER_CRITICAL(&encoder.mutex);
        doc[J_ENCODER_CURRENT_POSITION_TKS] = encoder.currentPosition;
        doc[J_ENCODER_CURRENT_POSITION_DEG] = encoder.currentDegrees;
        portEXIT_CRITICAL(&encoder.mutex);
    } else {
        http_server.send(HTTP_STATUS_BAD_REQUEST, F("text/plain"), F("Invalid unit"));
        return;
    }
    http_server.send(HTTP_STATUS_OK_NO_BODY);
    tcp_send_message(doc);
}


//query [mode=abs/rel & unit=deg/tks & (required) value=(angle)]
void http_position_PUT(){
    if(http_server.args() < 1) { 
        http_server.send(HTTP_STATUS_BAD_REQUEST, F("text/plain"), F("Too few arguments"));
        return;
    }
    if(!http_server.hasArg("value")){
        http_server.send(HTTP_STATUS_BAD_REQUEST, F("text/plain"), F("Missing 'value' arg"));
        return;
    }
    JsonDocument doc;
    doc[J_DOME_STATUS] = "ok";
    int32_t val   = http_server.arg("value").toInt();
    String unit   = http_server.hasArg("unit") ? http_server.arg("unit") : "deg";
    String mode   = http_server.hasArg("mode") ? http_server.arg("mode") : "abs";
    Serial.print("/position ");Serial.print(unit); Serial.print(val);Serial.println(mode);
    if (unit == "deg") {
        if (mode == "abs") {
            Encoder_set_target_abs_deg(val);
        } else if(mode == "rel"){
            Encoder_set_target_rel_deg(val);
        } else {
            http_server.send(HTTP_STATUS_BAD_REQUEST, F("text/plain"), F("invalid 'mode' arg value"));
            return;
        }
    } else if (unit == "tks") {
        if (mode == "abs") {
            Encoder_set_target_abs(val);
        } else if (mode == "rel") {
            Encoder_set_target_rel(val);
        } else {
            http_server.send(HTTP_STATUS_BAD_REQUEST, F("text/plain"), F("invalid 'mode' arg value"));
            return;
        }
    } else {
        http_server.send(HTTP_STATUS_BAD_REQUEST, F("text/plain"), F("invalid 'unit' arg value"));
        return;
    }

    http_server.send(HTTP_STATUS_ACCEPTED);
    doc[J_ENCODER_TARGET_POSITION_DEG]  = encoder.targetDegrees;
    doc[J_ENCODER_CURRENT_POSITION_DEG] = encoder.currentDegrees;
    tcp_send_message(doc);
}
// ========================================== DISPLAY ========================================== //

void http_display_POST(){
    /* 
    in an http query spaces becomes '%20' or '+'. since it is a POST an could not be done in a
    browser anyway we just search for the message in the body

    message in the body should be plain text
    */
    if(!http_server.hasArg(HTTP_BODY)){
        http_server.send(HTTP_STATUS_OK);
        String msg = http_server.arg(HTTP_BODY);
#ifdef USE_OLED_DISPLAY
        display.displayMessage(msg);
#else
        Serial.println(msg);
#endif //USE OLED DISPLAY
    } else {
        http_server.send(HTTP_STATUS_BAD_REQUEST, F("text/plain"), F("no message in body"));
        return;
    }
}

// ========================================== OPERATIONS ========================================== //

void http_reboot_POST(){
    http_server.send(HTTP_STATUS_OK_NO_BODY);
    /*fist we save current position and rotation*/
    Encoder_saveData("currentPosition", encoder.currentPosition);
    Encoder_saveData("fullRotation", encoder.fullRotation);
    /*send a tcp message*/
    tcp_send_message("{\"status\":\"offline\"}");
    /*now we soft reboot esp_32*/
    ESP.restart();
}

void http_reset_POST(){
    http_server.send(HTTP_STATUS_ACCEPTED);
    Encoder_clear_all_target_positions();
    homing_requested = false;
    cout_full_rotation_requested = false;
    tcp_send_message();
}

void http_homing_POST(){
    http_server.send(HTTP_STATUS_OK_NO_BODY);
    Encoder_clear_all_target_positions();
    homing_requested = true;
    tcp_send_message();
}

void http_backup_POST(){
    http_server.send(HTTP_STATUS_OK_NO_BODY);
    Encoder_saveData("currentPosition", encoder.currentPosition);
    Encoder_saveData("fullRotation", encoder.fullRotation);
    tcp_send_message();
}

void http_calibrate_rotation_POST(){
    http_server.send(HTTP_STATUS_OK_NO_BODY);
    cout_full_rotation_requested = true;
    tcp_send_message();

}

void http_emergency_stop_ANY(){
    http_server.send(HTTP_STATUS_OK_NO_BODY);
    H_bridge_stop();
    Encoder_clear_all_target_positions();
    homing_requested = false;
    cout_full_rotation_requested = false;
    Serial.println(F("[ WARNING ] emergency stop! "));
    tcp_send_message();
}

// ========================================== NETWORK ========================================== //

void http_tcp_socket_PUT(){
    if( http_server.args() < 1 || http_server.args() > 2 ){
        http_server.send(HTTP_STATUS_BAD_REQUEST, F("text/plain"), F("invalid number of arguments\n/system/config-tcp-socket?IP=...&port=..."));
        return;
    } else if(!http_server.hasArg("IP") || !http_server.hasArg("port")){
        http_server.send(HTTP_STATUS_BAD_REQUEST, F("text/plain"), F("Missing IP or/and port argument\n/system/config-tcp-socket?IP=...&port=..."));
        return;
    }
    String IP = http_server.arg("IP");
    uint16_t port = (uint16_t) http_server.arg("port").toInt();
    struct in_addr dst;
    // lwip_inet_pton returns 1 if the address was successfully converted
    if(lwip_inet_pton(AF_INET, IP.c_str() , &dst) != 1){
        http_server.send(HTTP_STATUS_BAD_REQUEST, F("text/plain"), F(" invalid IP "));
        return;
    }
    http_server.send(HTTP_STATUS_OK, F("text/plain"), F("OK"));

    tcp_server_IP = IP;
    tcp_server_port = port;
    Serial.print("[ Config ]\nIP:");Serial.println(tcp_server_IP);
    Serial.print("port:");Serial.println(tcp_server_port);

    tcp_send_message(J_STATUS_OK);
}

/** 
 * NOTE: we send json here via http because if tcp is not config
 * we wouldn't be able to get the message
 */
void http_tcp_socket_GET(){
    JsonDocument doc;
    String msg;
    doc[J_DOME_STATUS] = "ok";
    doc["IP"] = tcp_server_IP;
    doc["port"] = tcp_server_port;
    serializeJson( doc , msg );
    http_server.send(HTTP_STATUS_OK, "application/json", msg);
    tcp_send_message(msg);
}
// ========================================== DIAGNOSTIC ========================================== //


void http_heartbeat_GET(){
    if (tcp_server_IP == "None" || tcp_server_port == 0){
        JsonDocument doc;
        String msg;
        doc["method"] = "PUT";
        doc["path"]   = "/network/tcp-socket";
        doc["reason"] = "server TCP socket not configured yet";
        serializeJson( doc , msg );
        http_server.send(HTTP_STATUS_RETRY_WITH, "application/json", msg);
        
    } else {
        http_server.send(HTTP_STATUS_OK_NO_BODY);
        /** heart beat requires A tcp message,
         *  we send status so that we can keep global state of the server ok */
        /** NOTE: if it's too heavy or useless send just the position
         *  http_position_GET();
         */
        http_status_GET();
    }
}

#endif //USE_WIFI