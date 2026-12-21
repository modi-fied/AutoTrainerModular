/*
  This file declares the variables as well as functions used in the code.
*/

#ifndef _DeclareVariables_h
#define _DeclareVariables_h


// #include <Time.h>               // Provides timekeeping functionality for Arduino and Teensy
#include <TimeLib.h>            // Provides timekeeping functionality for Arduino and Teensy
#include <TimeAlarms.h>         // Runs functions at specific times
#include <stdlib.h>             // Standard library for C/C++
#include <SD.h>                 // to create files on the SD card

PeriodicTimer analogInterruptTimer(GPT1);

bool transmitting = false;
bool enqueueing = false;
bool pauseInterrupts = false;
bool interruptPrints = true;
void floatPrint(float, bool);
bool saveAnalogData = false; // This variable will be turned to true in statemachines where the data is to be recorded

const int FLUSH_SD_AFTER_TICKS = 100;
volatile int sdTicks = 0;
// IntervalTimer queueTransmitTimer;
File analogSdFile;
String filename = "";
volatile int postBufferFlag = 0;
volatile int postBufferTicks = 0;
volatile int waitForReturnFlag = 0;
volatile int threshCrossed = 0;
bool saveSd;
int afterBuffer;

void analogSetup();

struct AnglePressStruct { 
	double upper = 20;                 			// Upper boundary of the target 
	double lower = -20;                         // lower boundary of the target  
	double target; 			       		   		// target for the given session 
	double angles[1000] = {0.0};   	 					// Normal trial angle presses for the session 
	int blockClampSeqNumber;               		// Value between 1 and 8 which would determine whether a block-clamp sequence would be present within this session 
	int numRewardedBlockClampTrials = 0;       // Number of probablisitic rewarded trials within the current session
	int numNormGoodDistTrials = 0;	   			// Number of normal trials with good distance and reward
	int numNormGoodAngTrials = 0;
	int numNorm_goodDist_goodAngTrials = 0;
	int blockClampIndex = 1;	 						// To randomize the order of blockClamps after every third blockClamp or 8 sessions
	int numOfBlockClampTrials = 0;        // Number of block-clamp trials if this is a block-clamp session 
	int numofMiniClampTrials = 0; 				// Number of mini-clamp trials
	int numofRewardedMiniClampTrials = 0;
	int trialCounter = 0;                     	// counts the number of trials that have elapsed so far 
	int prevMiniClamp = -4;                		// Previous start of miniclamp trial 
	int miniclampStart = -4;               		// Indicates the trial that the miniclamp started on, -1 otherwise 
	int sessionNumber = 0;					    			// Number of sessions so far 
	int numSessOnTarget = 0;				   				// Number of sessions with same target 
	int numNormTrials = 0;										// Number of normal trials
  int blockClampSessOrder[8] = {1, 2, 3, 4, 5, 6, 7, 8};		// Session number order for the block-clamp sessions, it is reset once the blockClampSequence has reached the end.
  int ToneAndRewardCounter = 0;							//Number of normal trials with tone followed by reward (further contingent on lick)
  int ToneButNoRewardCounter = 0;						//Number of normal trials with tone NOT followed by reward
  int NoToneButRewardCounter = 0;						//Number of normal trials reward was given (further contingent on  lick) without a preceding tone
  int NoToneNoRewardCounter = 0;						//Number of normal trials with no tone and no reward
} AnglePressVar = {};

#define maxNumAlarms 20         // Maximum number of alarms {update TimeAlarms.h too}

// Define string list of state machine for reporting or printing, print name by calling stateMachineName[currentStateMachine]
#define GENERATE_STRING(x) #x,
static const char *stateMachineName[] = {
    FOREACH_STATEMACHINE(GENERATE_STRING)
};

// Preprocessor operators to create state machine functions and a list of them
#define MAKE_FN_DECLARE(x) void x ## Machine (void);
#define FUNCTION_DECLARE(x) MAKE_FN_DECLARE(x)
#define MAKE_FN_NAME(x) x ## Machine,
#define FUNCTION_NAME(x) MAKE_FN_NAME(x)

// Declare state machine functions
FOREACH_STATEMACHINE(FUNCTION_DECLARE);

// Declare list of state machine functions, How to use: stateMachineFunc[i]();
void (*stateMachineFunc[numStates])() = {
FOREACH_STATEMACHINE(FUNCTION_NAME)
};

// Reset an array values to zero
#define resetToZero(a) memset( a , 0 , sizeof(a) );

// Training protocols [previous, current, next]
int previousTrainingProtocol = -1;    // Previous Training Protocol
int currentTrainingProtocol  =  0;    // Current Training Protocol
int nextTrainingProtocol     = -1;    // Next Training Protocol

// Initialize current stage of all training protocols to first stage
int currentStage[numTrainingProtocol] = {0};

// Alarm type <Tag 000> && <Tag 001>
typedef enum {Training, Special, Utility, Disable, Void} alarmType;

// Alarm struct <Tag 002>
struct alarmStruct {
    AlarmID_t     id;        // Alarm id { = 0, 1, 2, 3, ..., }
    alarmType     type;      // Alarm type {Training, Special, Utility, Disable, Void}
    int           protocol;  // Training protocol number {0, 1, 2, 3, ...}
    stateMachine  startSM;   // Starting state machine
    stateMachine  endSM;     // Ending state machine
    stateMachine  specialSM; // Special state machine
} alarms[maxNumAlarms]={0,Void,-1,DoNothing,DoNothing,DoNothing};

#define sigH(T1,T2,T) ((T-T1)*(T-T2) < 0 ? true : false)
#define totSec(H,M,S) (H*3600+M*60+S)

// Alarm struct for house light ON or OFF
struct timeLightStruct {
  int H1, M1, S1, H2, M2, S2, H3, M3, S3;
  stateMachine E1, E2, E3;
  bool applied;
} ligS = {-1,-1,-1,-1,-1,-1,-1,-1,-1,DoNothing,DoNothing,DoNothing,false};

// Number of allocated alarms
uint8_t numAlarms = 0;
AlarmID_t currentAlarmId;

// State machines [previous, current, next]
stateMachine previousStateMachine;      // Previous state machine
stateMachine currentStateMachine;       // Current state machine
stateMachine nextStateMachine;          // Next state machine
bool changeStateMachine;                // Change state machine flag

// Starting and ending state machines of sessions
stateMachine startStateMachine = DoNothing;          // Starting state machine
stateMachine endStateMachine   = DoNothing;          // Ending state machine

// State machine timing variables
unsigned long stateMachineStartTime = millis();   // Local start time of a state machine [ms]
int entryTime = now();                            // Local start time of a state machine [s]
int stateStop = 0;                                // A boolean to stop a state machine (0: continue, 1: stop)

// Daily and weekly reward variables
int dailyQuota;             // Daily quota for pulses of water (each pulse is 0.01 mL of water)
int weeklyQuota;            // Currently there is no weekly quota
int dailyIntake;            // Daily intake of water
int weeklyIntake;           // Weekly intake of water
// int rewardTime;             // Standard reward delivery time in milliseconds [ms]


// Teensy hourly update to RPi [initial time log]
unsigned long timeStampTeensy = now();

// ---- Millisecond-precision epoch timestamps for ReportData() / K, lines ----
// Set to false to instantly revert K, lines to the original whole-second
// epoch timestamp (now()), e.g. if downstream analysis scripts choke on the
// new "<seconds>.<milliseconds>" format.
bool useMsEpoch = true;

// epochSecondsAtLastSync/millisAtLastSync anchor whole-second epoch time to
// a millis() snapshot, both captured together the moment the RPi sends a
// time-sync ('T...') message (see serialEvent() in GeneralFunctions.h).
// GetEpochNow() uses this anchor plus the millis() elapsed since then to
// compute a millisecond-precision epoch time between syncs.
unsigned long epochSecondsAtLastSync = 0;
unsigned long millisAtLastSync = 0;

// True while a state machine is reading its config lines from the RPi
// (requestAnglePressConfig / requestDistancePressConfig). serialEvent() does
// nothing while it is set, so it cannot take bytes out of the config lines.
// On Teensy, Serial.available() and Serial.readStringUntil() call yield(),
// and yield() calls serialEvent() -- without this flag serialEvent() can run
// in the middle of a config read. Set/cleared only by beginSerialConfigRead()
// and endSerialConfigRead() in GeneralFunctions.h.
volatile bool serialConfigReadActive = false;

// serialEvent() ignores a time-sync value below this (2020-01-01 00:00:00).
// A real sync is always far above it. A lower value means the 'T' came from
// some other text (e.g. the T in "numSessOnTarget=1" gave 1970-01-01 00:00:01).
const long minValidSyncTime = 1577836800L;

// Clock based interrupts (parameterless function, time in milliseconds)
// IntervalTimer toDoTimer[1];

// Initialize hardware properties
void CreateHDW_DI(DI_HDW&, String, uint8_t, OnInterruptFunc, int);
void CreateHDW_DO(DO_HDW&, String, uint8_t, uint8_t);
void CreateHDW_AI(AI_HDW&, String, uint8_t, double, int, int);
void CreateHDW_AO(AO_HDW&, String, uint8_t);

// Daily alarm function (HH, MM, SS, AlarmType, TrainingProtocol, StartStateMachine, EndStateMachine, SpecialStateMachine)
void SetDailyAlarms(int, int, int, alarmType, int, stateMachine, stateMachine, stateMachine);

// Weekly alarm function (Day, HH, MM, SS, AlarmType, TrainingProtocol, StartStateMachine, EndStateMachine, SpecialStateMachine)
void SetWeeklyAlarms(timeDayOfWeek_t DOW, int, int, int, alarmType, int, stateMachine, stateMachine, stateMachine);

// Alarm callback function
void AlarmCallBack();

// Set initial alarms
void SetInitialAlarms();

// Run starting and ending state machines
void RunStartANDEndStateMachine(stateMachine *);

// Advance current stage of current training protocol
void AdvanceCurrentStage(bool);

// End current state machine
void EndCurrentStateMachine();

// End curreny training protocol
void EndCurrentTrainingProtocol();

// Get the upcoming non-session state machine of current stage of upcoming training protocol
void GetUpcomingNonSessionStateMachine();

// Get the current non-session state machine of current stage of current training protocol
void GetCurrentNonSessionStateMachine();

// Function to give reward with number of rewards as input (e.g. number of water pulses)
void GiveReward(int);

// Function to check array size and report error if size exceeds
void CheckArraySize(String, int, int);

// Function to sync initial time of Teensy microcontroller
void SyncInitialTime();

// Function to display clock in serial output
void DigitalClockDisplay();

// Function to print digits of current time [called inside DigitalClockDisplay]
void PrintClockDigits(int);

// Function called at the beginning of each state machine to set up variables
void InitializeStateMachine();

// Function to report data to the Teensy 3.6 serial terminal
void ReportData(int,int,int);

// Computes current epoch time as whole seconds + millisecond remainder,
// anchored to the most recent time sync (see useMsEpoch/millisAtLastSync above)
void GetEpochNow(unsigned long&, unsigned int&);

// Prints an epoch time value from GetEpochNow(): "<seconds>.<ms>" if useMsEpoch
// is true, or just "<seconds>" (unchanged, original format) if false
void PrintEpochValue(Print&, unsigned long, unsigned int);

// Function called at every state and substate machine loop to check for alarms to allow for termination
void HouseKeeping(unsigned long);

// Function to clear all digital input values
void ClearDigitalInputValues();

// Function to clear all analog input triggers
void ClearAnalogTriggers();

// Clock based interrupt parameterless function
void analogInterruptHandler();

// Set initial variables
void SetInitialVariables();

// Set hardware configuration
void SetHardwareConfig();

// Wait for serial and analog USB connections
void WaitForSerialConnections();

// Print the Teensy CrashReport if the last restart was caused by a fault
void ReportCrash();

// Send initial information to invertPin
void FinalSetup();

// Modified delay function to push serial queue elements out of Teensy
void delayHK(unsigned long);

// Set sound configuration
void SetSoundConfig();

#endif
