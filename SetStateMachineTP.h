/*
  This file sets the state machines and training protocols.
*/

#ifndef _SetStateMachineTP_h
#define _SetStateMachineTP_h

// Define number of state machines, training protocols, and max number of stages
#define numStates            17           // Number of state machines
#define numTrainingProtocol  1            // Number of training protocol
#define maxNumStage          8            // Maximum number of stages in training protocols

//  List of all state machines
#define FOREACH_STATEMACHINE(SM)\
	SM(ToneConditioning)\
	SM(Joystick)\
	SM(JoystickLick)\
	SM(OneThirdPress)\
	SM(HalfPress)\
	SM(TwoThirdPress)\
	SM(FullPress)\
	SM(AnglePress)\
	SM(DailyWater)\
	SM(WeeklyWater)\
	SM(HouseLightsOn)\
	SM(HouseLightsOff)\
	SM(HouseLightsOnToneWater)\
	SM(BlinkLightsToneWater)\
	SM(JoystickNS)\
	SM(DoNothing)\
	SM(FreeWater)\


/*0		SM(ToneConditioning)\
	1 	SM(Joystick)\
	2 	SM(JoystickLick)\
	3 	SM(OneThirdPress)\
	4 	SM(HalfPress)\
	5 	SM(TwoThirdPress)\
	6 	SM(FullPress)\
	7 	SM(AnglePress)\
	8 	SM(DailyWater)\
	9 	SM(WeeklyWater)\
	10	SM(HouseLightsOn)\
	11	SM(HouseLightsOff)\
	12	SM(HouseLightsOnToneWater)\
	13	SM(BlinkLightsToneWater)\
	14	SM(JoystickNS)\
	15	SM(DoNothing)\
	16	SM(FreeWater)\*/

// Define enum list of state machines (integer value = 0,1,2,...,numStates-1)
#define GENERATE_ENUM(x) x,
typedef enum {
  FOREACH_STATEMACHINE(GENERATE_ENUM)
} stateMachine;

// Training protocols
stateMachine trainingProtocol [numTrainingProtocol][maxNumStage][2] =  {
	// Training protocol #1, id = 0
	{
		// {ToneConditioning,      JoystickNS},
		// {Joystick,              JoystickNS},
		// {JoystickLick,          DoNothing},
		// {OneThirdPress,         DoNothing},
		// {HalfPress,         		DoNothing},
		// {TwoThirdPress,         DoNothing},
		// {FullPress,             DoNothing},
		{AnglePress,            DoNothing}
		// {FreeWater,             FreeWater}   // overnight free water: use this line alone instead
	},
	// Training protocol #2, id = 1
	// {
	// 	// {ToneConditioning,      JoystickNS},
	// 	// {Joystick,              JoystickNS},
	// 	{JoystickLick,          DoNothing},
	// 	{HalfPress,             DoNothing},
	// 	{FullPress,             DoNothing},
	// 	{AnglePress,            DoNothing}
	// }
};

#endif
