#ifndef _SetHardwareConfig_h
#define _SetHardwareConfig_h

// calibration values ported from PhotometryBox_2/Rasmalai/AutoTrainerModular/SetHardwareConfig.h (pin wiring unchanged, only these calibration values adopted)
double origin_x = VoltToBin(2.435);  // resting position voltage:
double origin_y = VoltToBin(2.300);  // resting position voltage:
// int min_y = VoltToBin(1.045);
double lever_max_mm = 22;				// Maximum possible distance of lever in mm
// int lever_max_bits = origin_y - min_y;			// Maximum possible distance of lever in bits
double lever_max_bits = VoltToBin(1.400);			// Maximum possible distance of lever in bits

int rewardTime = 28;  // 43ms = 100uL/pulse
int waterPulses = 2;

double ai_threshold = origin_y - 0.25 * lever_max_bits;   //ai_threshold is 15% of max possible distance
double ai_threshold_analog = origin_y - 0.25 * lever_max_bits;   //ai_threshold is 15% of max possible distance
double origin_return_threshold = origin_y - 0.10 * lever_max_bits;  // used to check return of joystick back to origin
double vthresh = 2;					// Speed threshold in bits.
int interruptCycles = 5;			//denotes the number of reads to be averaged before speed calc

// Declare Hardware pins;
DI_HDW LickDI;
DO_HDW HouseRedDO, HouseGreenDO, HouseBlueDO, CamLeftDO, CamRightDO, WaterDO, IRLightDO, GPIOOutDO, RedLED_DO, Session_DO;
AI_HDW JoystickX, JoystickY;
AO_HDW SpeakerPwdAO, SpeakerUnRewAO;

// Declare interrupt handles for digital inputs
void Interrupt_LickDI();

// config hardware function
void SetHardwareConfig() {
	saveSd = false;  // save analog data to SD card instead of sending it to the RPi
	afterBuffer = 2000;  // save these many ticks of analog data after value is back below threshold

	analogSetup();

	// Digital Inputs
	CreateHDW_DI(LickDI, "LickDI", 24, Interrupt_LickDI, CHANGE); // Lick sensor

	// Digital Outputs
	// Camera Lights
	CreateHDW_DO(CamLeftDO,  "CamLeftDO",  2, invertY); 
	CreateHDW_DO(CamRightDO, "CamRightDO", 2, invertY);
	
	CreateHDW_DO(HouseRedDO,   "HouseRedDO",    3, invertY);
	CreateHDW_DO(HouseGreenDO, "HouseGreenDO",  4, invertY);
	CreateHDW_DO(HouseBlueDO,  "HouseBlueDO",   5, invertY);
	
	CreateHDW_DO(RedLED_DO,  "RedLED_DO",  14, invertN);

	CreateHDW_DO(WaterDO,   "WaterDO",    7, invertY); // Solenoid Valve
	CreateHDW_DO(IRLightDO, "IRLightDO",  9, invertY); // IR Light
	CreateHDW_DO(GPIOOutDO, "GPIOOutDO", 21, invertN);

	CreateHDW_DO(Session_DO, "Session_DO", 20, invertN);

	// Analog Inputs
	// setting directions: 0-rising , 1-falling, -1 to not monitor for triggers
	// Joystick x and y inputs
	CreateHDW_AI(JoystickX, "JoystickX", 18, 0.02, -1, -1); // check pin numbers
	CreateHDW_AI(JoystickY, "JoystickY", 16, 0.03, ai_threshold_analog, 1);
	// CreateHDW_AI(JoystickY, "JoystickY", 16, 0.03, -1, -1);  //no analog trigger
	// use averaging of 5 samples. interruptCycles defined in HardwareClass.cpp
	JoystickX.useAveraging = true;
	JoystickY.useAveraging = true;

	// Analog Outputs
	CreateHDW_AO(SpeakerPwdAO, "SpeakerPwdAO", 23); 
	SpeakerPwdAO.anWriteFrq(4000); // controls speaker frequency
	SpeakerPwdAO.off(0);
	CreateHDW_AO(SpeakerUnRewAO, "SpeakerUnRewAO", 22);
	SpeakerUnRewAO.anWriteFrq(6000); // controls speaker frequency
	SpeakerUnRewAO.off(0);
}

// -------------------------------------- Interrupt_LickDI()
void Interrupt_LickDI() {
//   volatile unsigned long when = millis()-stateMachineStartTime;
 	LickDI.value = LickDI.diRead();
//   ReportData(LickDI.pinNum, LickDI.value, when);
};


#endif
