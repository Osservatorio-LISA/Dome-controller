/** 
 * This file contains the list of all Json keys of the API 
 */

#ifndef _J_SON_KEYS_
#define _J_SON_KEYS_

/* status & error keys*/
const char* J_DOME_STATUS 			             = "status";
const char* J_DOME_ERROR_REASON 		    	 = "reason";
const char* J_DOME_ERROR_CODE			 		 = "code";

/* dome status */
const char* J_ENCODER_CURRENT_POSITION_TKS       = "currentPosInTicks";
const char* J_ENCODER_CURRENT_POSITION_DEG       = "currentPosInDegrees";
const char* J_ENCODER_FULL_ROTATION_TKS          = "numberOfTicksPerFullRotation";
const char* J_ENCODER_TARGET_POSITION_TKS        = "targetPosInTicks";
const char* J_ENCODER_TARGET_POSITION_DEG        = "targetPosInDegrees";
const char* J_MOTOR_TIME_SINCE_MOVE				 = "timeSinceLastMove";
const char* J_MOTOR_DIRECTION                    = "domeDirection";
const char* J_MOTOR_SPINNING		             = "isDomeSpinning";

/* dome micro controller status & info */
const char* J_DOME_FIRMWARE_VERSION 		     = "firmware";
const char* J_DOME_UPTIME				         = "uptime";
const char* J_DOME_ESP_MODEL				 	 = "esp-model";
const char* J_DOME_ESP_CORE_COUNT		 		 = "esp-core-counts";

/* used to send a single ok status */
const char* J_STATUS_OK = "{\"status\":\"ok\"}";


#endif //_J_SON_KEYS_