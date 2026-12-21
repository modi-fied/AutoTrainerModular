> "An animal's eyes have the power to speak a great language." ~Martin Buber

Table of Contents
=================

* [Experiment Setup](#experiment-setup)  
      * [1. Declaration of State Machines and Training   Protocols](#1-declaration-of-state-machines-and-training-protocols)  
      * [2. Set Initial Variables](#2-set-initial-variables)  
      * [3. Set Hardware Configuration](#3-set-hardware-configuration)  
      * [4. Set Initial Alarms](#4-set-initial-alarms)  
      * [5. DI, DO, AI, AO Member Functions and Variables](#5-di-do-ai-ao-member-functions-and-variables)  
         * [5.1. DI Member Functions and Variables (example on LeverDI)](#51-di-member-functions-and-variables-example-on-leverdi)  
         * [5.2. DO Member Functions and Variables (example on WaterDO)](#52-do-member-functions-and-variables-example-on-waterdo)  
         * [5.3. AI Member Functions and Variables (example on LeverAI)](#53-ai-member-functions-and-variables-example-on-leverai)  
         * [5.4. AO Member Functions and Variables (example on SpeakerPwdAO)](#54-ao-member-functions-and-variables-example-on-speakerpwdao)  
      * [6. Writing State Machines](#6-writing-state-machines)  
         * [6.1. BlinkLightsToneWaterMachine State Machine in TwoTap Experiment](#61-blinklightstonewatermachine-state-machine-in-twotap-experiment)  
         * [6.2. NosePokeMachine State Machine in TwoTap Experiment](#62-nosepokemachine-state-machine-in-twotap-experiment)  
      * [7. Submit OpCon Experiments Remotely](#7-submit-opcon-experiments-remotely)  
         * [7.1. Install Python and required libraries](#71-install-python-and-required-libraries)  
         * [7.2. Define experiment settings](#72-define-experiment-settings)  
         * [7.3. Submit OpCon job remotely](#73-submit-opcon-job-remotely)  
         * [7.4. Get job results remotely](#74-get-job-results-remotely)  
      * [8. Camera Setup](#8-camera-setup)  
         * [8.1. How the camera files fit together](#81-how-the-camera-files-fit-together)  
         * [8.2. Enabling a camera in userInfo.in](#82-enabling-a-camera-in-userinfoin)  
         * [8.3. camInfoM.in settings reference](#83-caminfomin-settings-reference)  
         * [8.4. Recording modes: Buffer vs Continuous vs Full continuous](#84-recording-modes-buffer-vs-continuous-vs-full-continuous)  
         * [8.5. Live web preview](#85-live-web-preview)  
* [Tags](#tags)  

## Experiment Setup

#### 1. Declaration of State Machines and Training Protocols

In `SetStateMachineTP.h` file, specify the following parameters,

```c++
#define numStates           15            // Number of state machines
#define numTrainingProtocol  1            // Number of training protocols
#define maxNumStage          7            // Maximum number of stages in training protocols
```

The description of parameters is written in front of them.
Next, specify name of state machines (SM) as the following,

```c++
#define FOREACH_STATEMACHINE(SM)             \
        SM(NosePoke)                         \
        SM(ToneConditioning)                 \
        SM(ToneTapTraining)                  \
        SM(TapTraining)                      \
        SM(TapProb60)                        \
        SM(TapProb30)                        \
        SM(TwoTap)                           \
        SM(TapNonSession)                    \
        SM(DailyWater)                       \
        SM(WeeklyWater)                      \
        SM(HouseLightsOn)                    \
        SM(HouseLightsOff)                   \
        SM(HouseLightsOnToneWater)           \
        SM(BlinkLightsToneWater)             \
        SM(DoNothing)                        \
```

In the above code snippet, the first SM is `NosePoke` and the last one is `DoNothing`.
The state machine `DoNothing` should always be listed as one of the state machines.

Next, specify the training protocols (TP) with the defined SMs as the following,

```c++
stateMachine trainingProtocol [numTrainingProtocol][maxNumStage][2] =  {
// Training protocol #1, id = 0
{
{NosePoke,               TapNonSession},
{ToneConditioning,       TapNonSession},
{ToneTapTraining,        TapNonSession},
{TapTraining,            DoNothing},
{TapProb60,              DoNothing},
{TapProb30,              DoNothing},
{TwoTap,                 DoNothing}
},
// Training protocol #2, id = 1
/*{
{NosePoke,               TapNonSession},
{ToneConditioning,       TapNonSession},
{ToneTapTraining,        TapNonSession},
{TapTraining,            DoNothing},
{TapProb60,              DoNothing},
{TapProb30,              DoNothing},
{TwoTap,                 DoNothing}
},*/
};
```

In the above code snippet, there are two TPs with `id=0` and `id=1`.
Each TP has two columns,

- The first column is the list of stages
(e.g. the first stage in the first TP is `NosePoke` and the last stage is `TwoTap`).
- The second column is the list of non-session SMs associated with each stage.
For example, the subject will enter the `TapNonSession` SM at the end of training session in
`NosePoke` stage. If a stage does not have any non-session SM, simply put `DoNothing` SM.

The second TP is commented out and can be defined based on user specified SMs.

**Note** Since a 3D array is used for definition of TP, the
length of each TP should be the same. If number of stages are not the same, scale all TPs
with the one with most SMs, and use `DoNothing` to match other TP length.

In the `StateMachineHeaders.h` file, the header file for each SM in
`StateMachines` folder will be included automatically upon experiment submission.

The definition of each state machine is explained in the next sections.


#### 2. Set Initial Variables

In `SetInitialVariables.h` file, specify the following,


```c++
// Current training protocol [index=0,1,2,...]
currentTrainingProtocol  =  0;

// Current stage of current training protocol [index=0,1,2,...]
currentStage[currentTrainingProtocol] = 0;

// Current state machine of current stage of current training protocol
currentStateMachine  = trainingProtocol[currentTrainingProtocol][currentStage[currentTrainingProtocol]][1];

dailyQuota   =  1500;   // Daily quota
weeklyQuota  = 10500;   // Weekly quota
rewardTime   =    60;   // Reward time in microsecond
```

Note the following,
- The default current TP (`currentTrainingProtocol`) is 0.
- The default current stage (`currentStage`) of current TP is 0.
- The default current SM (`currentStateMachine`) of current stage of current TP is the associated non-session SM.
- The `dailyQuota` is the quota for the number of reward pulses per day.
- The `weeklyQuota` is the weekly reward quota (in number of pulses).
- The `rewardTime` is the reward delivery time in microsecond (ms). Use calibration to find the accurate timing.

#### 3. Set Hardware Configuration

In `SetHardwareConfig.h` file, specify hardware configurations. There are four
different hardware types,
- Digital Input (DI)
- Digital Output (DO)
- Analog Input (AI)
- Analog Output (AO)

**Digital Input (DI)**:

For a DI hardware (e.g. `LeverDI`), first declare it at the top of
 `SetHardwareConfig.h` file as,

```c++
DI_HDW LeverDI;
```

Then use the following function to define its details,

```c++
CreateHDW_DI(LeverDI, "LeverDI", 19, Interrupt_LeverDI, CHANGE);
```

where,

- `LeverDI` is the variable name of the DI hardware.
- `"LeverDI"` is the name (string) of the DI hardware.
- `19` is the pin number of the DI hardware on the Teensy board.
- `Interrupt_LeverDI` is the interrupt handler for the DI hardware.
- `CHANGE` is the interrupt mode for the DI hardware (other cases: `RISING`, `FALLING`).

The interrupt handler should be declared at the top of
 `SetHardwareConfig.h` file as,

```c++
void Interrupt_LeverDI();
```

and define it at the end of `SetHardwareConfig.h` file as,

```c++
 void Interrupt_LeverDI(){
   volatile unsigned long when = millis()-stateMachineStartTime;
   LeverDI.value = LeverDI.diRead();
   ReportData(LeverDI.pinNum, LeverDI.value, when);
   if (LeverDI.isOn()){
     LeverDI.eventTimes[2] = LeverDI.eventTimes[1];
     LeverDI.eventTimes[1] = LeverDI.eventTimes[0];
     LeverDI.eventTimes[0] = when;
   }
 };
```

In the above interrupt handler,
- First the time of the hardware interrupt is logged.
- The value of the DI hardware is read.
- The value of the DI hardware is reported to serial output.
- The last three values of the DI hardware are logged.


**Digital Output (DO)**:

For a DO hardware (e.g. `HouseRedDO`), first declare it at the top of
  `SetHardwareConfig.h` file as,

```c++
DO_HDW HouseRedDO;
```

Then use the following function to define its details,

```c++
CreateHDW_DO(HouseRedDO, "HouseRedDO", 5, invertY);
```

where,

- `HouseRedDO` is the variable name of the DO hardware.
- `"HouseRedDO"` is the name (string) of the DO hardware.
- `5` is the pin number of the DO hardware on the Teensy board.
- `invertY` indicates whether the DO hardware is inverted or not.

**Analog Input (AI)**:

For a AI hardware (e.g. `LeverAI`), first declare it at the top of
  `SetHardwareConfig.h` file as,

```c++
AI_HDW LeverAI;
```

Then use the following function to define its details,

```c++
CreateHDW_AI(LeverAI, "LeverAI", 18, 0.02);
```

where,

- `LeverAI` is the variable name of the AI hardware.
- `"LeverAI"` is the name (string) of the AI hardware.
- `18` is the pin number of the AI hardware on the Teensy board.
- `0.02` is the noise level of the AI hardware in volt.

To define AI triggers, use the following function,

```c++
LeverAI.enTrigger(RISING, 0.05, saveY);
```

where the AI trigger is set to `RISING` mode (or `FALLING`) and the trigger base
is `0.05` volt. The `saveY` flag enables analog file saving with this trigger.

**Analog Output (AO)**:

For a AO hardware (e.g. `SpeakerPwdAO`), first declare it at the top of
  `SetHardwareConfig.h` file as,

```c++
AO_HDW SpeakerPwdAO;
```

Then use the following function to define its details,

```c++
CreateHDW_AO(SpeakerPwdAO, "SpeakerPwdAO", 20);
```

where,

- `SpeakerPwdAO` is the variable name of the AO hardware.
- `"SpeakerPwdAO"` is the name (string) of the AO hardware.
- `20` is the pin number of the AO hardware on the Teensy board.

#### 4. Set Initial Alarms

In `SetInitialAlarms.h` file, specify initial alarms. Alarms define schedule for
training and other user-defined activities. There are four type of alrams,

1. `Training`: regular training session.
2. `Special`: special session (e.g., daily water or weekly water)
3. `Utility`: service state machines (e.g., HouseLightsOn, HouseLightsOff, ...)
4. `Disable`: disable current active alarm

The format of the daily alarms is,

```c++
SetDailyAlarms(HH, MM, SS, AlarmType, TP, starting_SM,  ending_SM, special_SM);
```

where,
- `HH`, `MM`, and `SS` are the hour (24 HR format) , minute, and second for alarm time.
- `AlarmType` is the type of alarm: `Training`, `Special`, `Utility`, `Disable`
- `TP` is the index of training protocol (0,1,2, ...).
- `starting_SM` is the starting state machine in the session.
- `ending_SM` is the ending state machine in the session.
- `special_SM` is the special state machine in the session.

In the following example for `Training` alarm,

```c++
SetDailyAlarms( 2, 30,  0, Training, 0, BlinkLightsToneWater, HouseLightsOff, DoNothing);
SetDailyAlarms( 3, 10,  0, Disable, -1, DoNothing, DoNothing, DoNothing);
```

The first line defines a `Training` alarm at `02:30:00 AM` that starts with
`BlinkLightsToneWater` SM and ends with `HouseLightsOff` SM. The training protocol
is `0` and the code will run the SM of the current stage of the TP=`0`.
The alarm ends on `03:10:00 AM` with `Disable` alarm. Since the TP for `Disable`
alarm is set to `-1`, it does not change the current TP. Therefore, after the
`Disable` alarm, the code will run the non-session SM of the current stage of
the current TP.

In the following example for `Special` alarm,

```c++
SetDailyAlarms( 5,  0,  0, Special, -1, HouseLightsOnToneWater, HouseLightsOff, DailyWater);
SetDailyAlarms( 5, 30,  0, Disable, -1, DoNothing, DoNothing, DoNothing);
```

The TP for the start and end of alarm is `-1`. It means that the `Special` alarm
does not change the current TP. The special SM in this example is `DailyWater`.

In the following example for `Utility` alarm,

```c++
SetDailyAlarms( 6,  0,  0, Utility, -1, HouseLightsOn,  DoNothing, DoNothing);
```

There is not `Disable` alarm since it is designed to run quickly without changing the
current stage or current TP.

Another type of alarm is a weekly alarm. For example in the following example,

```c++
SetWeeklyAlarms(dowMonday, 4,  0,  0, Special, -1, HouseLightsOnToneWater, HouseLightsOff, WeeklyWater);
SetWeeklyAlarms(dowMonday, 5,  0,  0, Disable, -1, DoNothing, DoNothing, DoNothing);
```

A weekly alarm is set at `04:00:00 AM` on `Monday`. It will stop at `05:00:00 AM`. Since the TP
is `-1`, this alarm does not change the current TP.

**Note**: More alarm types will be added in the next software releases.


#### 5. DI, DO, AI, AO Member Functions and Variables

There are several variables and functions for each hardware class that makes the hardware library very flexible and custom-designed to our needs. The following lists variables/functions for each hardware class.

##### 5.1. DI Member Functions and Variables (example on LeverDI)

**Important Members**

- `LeverDI.isOn()`                    | Return True if ON, Return False if OFF
- `LeverDI.clear()`                   | Clear pin value (value = LOW)
- `LeverDI.eventTimes[3]`             | Buffer array holding the last three ON event times
- `LeverDI.detachInterruptHandler()`  | Detach interrupt handler of pin
- `LeverDI.attachInterruptHandler(LeverDI.pinInterruptHandler)` | Attach interrupt handler of pin

**Other Members**

- `LeverDI.pinName`                   | Pin name (e.g., LeverDI, LickDI)
- `LeverDI.pinNum`                    | Pin number on Teensy board
- `LeverDI.pinTyp`                    | Hardware type (Digital or Analog)
- `LeverDI.pinMod`                    | Pin mode (INPUT or OUTPUT)
- `LeverDI.pinInterruptHandler`       | Pin interrupt handler
- `LeverDI.interruptMode`             | Pin interrupt mode (HIGH, LOW, RISING, FALLING)
- `LeverDI.pinTag`                    | Pin tag (for future consideration)
- `LeverDI.diRead()`                  | Read the value of digital pin
- `LeverDI.value`                     | Value of pin (1: HIGH, 0: LOW)

##### 5.2. DO Member Functions and Variables (example on WaterDO)

**Important Members**

- `WaterDO.on()`                 | Turn on digital pin
- `WaterDO.off()`                | Turn off digital pin
- `WaterDO.isOn()`               | Return True if ON, Return False if OFF
- `WaterDO.clear()`              | Clear pin value (LOW in regular pin or HIGH in inverted pin)

**Other Members**

- `WaterDO.pinName`              | Pin name (e.g., WaterDO)
- `WaterDO.pinNum`               | Pin number on Teensy board
- `WaterDO.pinTyp`               | Hardware type (Digital or Analog)
- `WaterDO.pinMod`               | Pin mode (INPUT or OUTPUT)
- `WaterDO.pinTag`               | Pin tag (for future consideration)
- `WaterDO.pinInvertStatus`      | Pin invert status [True: Inverted, False: Not Inverted]
- `WaterDO.pinOnValue`           | Pin ON value [HIGH in regular pin or LOW in inverted pin]
- `WaterDO.pinOffValue`          | Pin OFF value [LOW in regular pin or LOW in inverted pin]
- `WaterDO.value`                | Value of pin (1: HIGH, 0: LOW)
- `WaterDO.diWrite()`            | Write a value to digital pin (HIGH or LOW)

##### 5.3. AI Member Functions and Variables (example on LeverAI)

**Important Members**

- `LeverAI.isOn(TriggerDir, TriggerValue)`                            | Return True if AI trigger ON, Return False if OFF
- `LeverAI.clear(TriggerDir, TriggerValue)`                           | Clear AI trigger value given direction and voltage value
- `LeverAI.enTrigger(TriggerDir, TriggerValue, SaveFlag)`             | Enable  RISING or FALLING AI trigger with voltage value (SaveFlag:True activates AI saving for this AI pin)
- `LeverAI.dsTrigger(TriggerDir, TriggerValue)`                       | Disable RISING or FALLING AI trigger
- `LeverAI.triggerTimes(Index, TriggerDir, TriggerValue)`             | Last three trigger ON times for analog triggers (Index=0,1,2)
- `LeverAI.GPIOTrigger(GPIOPin, GPIOValue, TriggerDir, TriggerValue)` | GPIO Trigger (Write to RPi GPIO once AI trigger is activated)
- `LeverAI.anBuffer.readBuffer()`;                                    | Read analog buffer
- `LeverAI.anBuffer.getNumNewItems()`;                                | Report number of new elements since previous reading

**Other Members**

- `LeverAI.pinName`                                                   | Pin name (e.g., LeverAI)
- `LeverAI.pinNum`                                                    | Pin number on Teensy board
- `LeverAI.pinTyp`                                                    | Hardware type (Digital or Analog)
- `LeverAI.pinMod`                                                    | Pin mode (INPUT or OUTPUT)
- `LeverAI.pinTag`                                                    | Pin tag (for future consideration)
- `LeverAI.GPIOPin`                                                   | GPIO pin number
- `LeverAI.isSaving()`                                                | Return True if the AI saving is activated for this AI pin
- `LeverAI.Value`                                                     | Voltage value of this AI pin
- `LeverAI.binValue`                                                  | Binary value of this AI pin (add noInterrupts before reading)
- `LeverAI.numAnalogTriggers`                                         | Number of AI triggers for this AI pin
- `LeverAI.enAllTriggers()`                                           | Enable  all AI FALLING and RISING triggers [and saving] for this AI pin
- `LeverAI.dsAllTriggers()`                                           | Disable all analog FALLING and RISING triggers [and saving] for this AI pin
- `LeverAI.attachInterruptHandler()`                                  | Enable  timer interrupt for all AI channels
- `LeverAI.detachInterruptHandler()`                                  | Disable timer interrupt for all AI channels
- `LeverAI.analogSavingActivated`                                     | True: A saving trigger is activated for this AI pin
- `LeverAI.analogSavingTriggered`                                     | True: A saving trigger is triggered for this AI pin
- `LeverAI.analogSavingDirection`                                     | Specifies saving trigger direction (FALLING, RISING)
- `LeverAI.analogSavingValue`                                         | Specifies saving trigger voltage value
- `LeverAI.analogSavingBinValue`                                      | Specifies saving trigger binary value
- `LeverAI.noise`                                                     | Analog noise voltage for this AI pin
- `LeverAI.binNoise`                                                  | Analog noise binary value for this AI pin
- `LeverAI.anBuffer`                                                  | Analog circular buffer [size: 2048]
- `LeverAI.anRead()`                                                  | Read analog value of this AI analog pin
- `LeverAI.anReadAvg()`                                               | Average this many readings <Tag 005>

**AI Usage Example**

The most important part in AI channel is to define AI triggers with direction (`FALLING` or `RISING`) and voltage value (between 0-3.3 V) and to use the AI values in the circular buffer. Few examples,

- Define an AI trigger with `RISING` direction and voltage value of `1.2`,

  ```c++
  LeverAI.enTrigger(RISING, 1.2, saveN);
  ```

- Disable the above AI trigger,
  ```c++
  LeverAI.dsTrigger(RISING, 1.2);
  ```

- Define an AI trigger with `RISING` direction and voltage value of `1.2`. Also activate saving on this AI trigger,

  ```c++
  LeverAI.enTrigger(RISING, 1.2, saveY);
  ```

- Check if an AI trigger is triggered (do not forget to clear it),

  ```c++
  if ( LeverAI.isOn(RISING, 1.2) ){
    LeverAI.clear(RISING, 1.2);
    // statements
  }
  ```

- Access the last three times that an AI trigger was triggered,

  ```c++
  LeverAI.triggerTimes(0, RISING, 1.2);  // Latest trigger time [t1]
  LeverAI.triggerTimes(1, RISING, 1.2);  // Trigger at t1 < t1
  LeverAI.triggerTimes(2, RISING, 1.2);  // Trigger at t3 < t2
  ```

- Attach an RPi GPIO to an existing AI trigger. A `HIGH` value will be written to RPi GPIO whenever the AI trigger is triggered. This is used for Pi Camera to record video files. In the following code, the first argument is the GPIO hardware variable, the second argument is the digital write value (`HIGH`) to be written to RPi GPIO once the AI trigger is triggered. The last two arguments are the AI trigger direction and value, respectively.

  ```c++
  LeverAI.GPIOTrigger(GPIOOutDO, HIGH, RISING, 1.2);
  ```

- The analog values are written in a circular buffer (default size: 2048). To access the buffer, we can read the whole buffer. If user is interested in number of new writes to analog buffer, the `getNumNewItems` function can be called as following. The `anBufferCopy` variable is pre-defined and can be used throughout the code.

  ```c++
  anBufferCopy = LeverAI.anBuffer.readBuffer();
  int n;
  n = LeverAI.anBuffer.getNumNewItems();
  ```


##### 5.4. AO Member Functions and Variables (example on SpeakerPwdAO)

**Important Members**

- `SpeakerPwdAO.on(P)`             | Set pin value to HIGH and write percentage of analog hardware resolution
- `SpeakerPwdAO.off(P)`            | Set pin value to LOW and write percentage of analog hardware resolution
- `SpeakerPwdAO.isOn()`            | Return True if ON, Return False if not
- `SpeakerPwdAO.clear()`           | Clear pin value (set it to LOW)

**Other Members**

- `SpeakerPwdAO.pinName`      | Pin name (e.g., SpeakerPwdAO)
- `SpeakerPwdAO.pinNum`       | Pin number on Teensy board
- `SpeakerPwdAO.pinTyp`       | Hardware type (Digital or Analog)
- `SpeakerPwdAO.pinMod`       | Pin mode (INPUT or OUTPUT)
- `SpeakerPwdAO.pinTag`       | Pin tag (for future consideration)
- `SpeakerPwdAO.value`             | Value of pin (HIGH:ON, LOW:OFF)
- `SpeakerPwdAO.anWrite(V)`        | Write the analog binary value (based on analog write resolution) to the pin [Default: 0-255]
- `SpeakerPwdAO.anWriteRes(R)`     | Change analog write resolution [Default = 8, from 0 to 255] <Tag 003>
- `SpeakerPwdAO.anWriteFrq(F)`     | Change analog write frequency



#### 6. Writing State Machines

In this section we review few different state machines (SM) and discuss the general format of state machines.
The smallest unit in the code is a state machine. The Arduino main loop repeats forever and runs the current state machine. Based on the
alarm and subject activity, the program changes the current state machine. It is very important to distinguish different concepts in the code:

- `currentStateMachine`: Is the current state machine in the program. The Arduino main loop runs the function associated with this SM.
- `currentTrainingProtocol`: Is the current training protocol (TP). The training alarm will pick the current stage of the current TP.
- `currentStage[currentTrainingProtocol]`: Is the current stage of the current TP.
- The non-session SM associated with the current stage is: `trainingProtocol[currentTrainingProtocol][currentStage[currentTrainingProtocol]][1]`

The following functions are utilized to transition stages and state machines,

- `EndCurrentStateMachine()`: Ends current state machine and sets it to next SM. Alarms and several functions can change next SM.

- `EndCurrentTrainingProtocol()`: Ends current training protocol and sets it to next TP. Alarms and several functions can change next TP.

- `AdvanceCurrentStage()`: Advance current stage of current TP. This function changes the current SM to next SM by default. Call `AdvanceCurrentStage(changeSMFlag=false)` with `changeSMFlag` set to `false` if you wish to just advance the stage without affecting the next SM. This situation can happen if you call this function at the end of SM.

- `GetUpcomingNonSessionStateMachine()`: Gets the upcoming non-session SM and sets it as next SM. This happens in `DailyWater` SM where the session may end before the `disable` alarm is called. This function gets the TP in the upcoming `disable` alarm and finds the associated non-session SM of the current stage of this TP.

- `GetCurrentNonSessionStateMachine()`: Sets the next SM to the current non-session SM of the current stage of the current TP. For example in TwoTap experiment, this function is called at the end of `TapNonSessionMachine` SM to get the next SM.

The following functions are called in most state machines:

- `InitializeStateMachine()`: This function clears all DI values, clears all AI triggers, resets SM state time in milliseconds by using `stateMachineStartTime` variable, resets SM entry time in seconds (time from start of experiment), and reports to serial the start of SM.

- `RunStartANDEndStateMachine(SM)`: The alarms may start with a starting or an ending SM. This function is called at the beginning and the end of SM to check if there is any starting or ending SM is available to run. For example, for regular training session in TwoTap experiment, `BlinkLightsToneWater` and `HouseLightsOff` state machines are called at the beginning and end of session, respectively.

- `GiveReward(1)`: Gives 1 pulse of reward (e.g., water in TwoTap).

- `HouseKeeping()`: This function is called at every trial in each SM. It is essential part of the program since it checks the alarms, sends report data to RPi over USB serial, checks for any written data in USB serial by RPi (e.g., time sync value), and sends health message to RPi every 60 minutes (can be changed by user).

- `delayHK(210)`: This is a custom-designed delay function where during the delay time, the program sends the report data to RPi over USB serial and checks for any written data in USB serial by RPi (e.g., time sync value)

- `ReportData(TYPE, VALUE, (millis()-stateMachineStartTime))`: This function reports an event to RPi. It adds the report to a queue, and the queue is emptied at different places in the program. For hardware related events, the `TYPE` is pin number, `VALUE` is the value associated with the hardware (e.g., 1:HIGH, 0:LOW). Other codes for different event types are explained in a separate Excel file. Users should use this function to report different data to RPi and use of `Serial.print()` or `Serial.println()` functions should be **avoided**. The epoch-time field of each `K,` line comes from `GetEpochNow()`/`PrintEpochValue()` in `GeneralFunctions.h` -- see **Tag 006** in the Tags section below for the millisecond-precision timestamp format and how to revert it.

Now let's review few state machines,

##### 6.1. BlinkLightsToneWaterMachine State Machine in TwoTap Experiment

The `BlinkLightsToneWaterMachine` SM is called as the starting SM in the regular training sessions in the TwoTap experiment. The body of SM is listed below,

```c++
void BlinkLightsToneWaterMachine(){

  InitializeStateMachine();

  for(int i=0; i<5; i++){
    HouseRedDO.on();        // Red house lights on
    HouseGreenDO.on();      // Green house lights on
    HouseBlueDO.on();       // Blue house lights on
    SpeakerPwdAO.on(50);    // Tone on
    delayHK(250);           // Delay for 250 milliseconds
    SpeakerPwdAO.off(0);    // Tone off
    delayHK(1000);          // Delay for 1000 milliseconds
    HouseRedDO.off();       // Red house lights off
    HouseGreenDO.off();     // Green house lights off
    HouseBlueDO.off();      // Blue house lights off
    delayHK(1000);
  }
  HouseRedDO.on();          // Red house lights on
  HouseGreenDO.on();        // Green house lights on
  HouseBlueDO.on();         // Blue house lights on
  CamLeftDO.on();           // Left side camera lights on
  CamRightDO.on();          // Right side camera lights on
  IRLightDO.off();          // IR lights off
  GiveReward(1);            // Give 1 pulse of reward (water here)

  EndCurrentStateMachine(); // End the current SM and get the next SM
}
```

As the comments in the code snippet explain the SM, for 5 times, we turn ON house lights, turn ON speaker for 250 ms, wait for 1 sec and turn OFF lights, and wait for 1 sec before next iteration in the FOR loop. At the end, the house lights and side camera lights are set to ON, IR light is set to OFF, and 1 pulse of reward (water here) is given.

##### 6.2. NosePokeMachine State Machine in TwoTap Experiment

```c++
void NosePokeMachine(){

  RunStartANDEndStateMachine(&startStateMachine);

  InitializeStateMachine();   // Initialize state machine (entryTime, stateMachineStartTime ...)

  NosePokeVar.rewardCounter = 0;

  // Loop forever until stateStop = 1
  while (1){
    HouseKeeping();
    if(stateStop){
      ReportData(63, NosePokeVar.rewardCounter, (millis()-stateMachineStartTime));
      EndCurrentStateMachine();
      RunStartANDEndStateMachine(&endStateMachine);
      EndCurrentTrainingProtocol();
      return; // Return to loop()
    }
    else{     // Run state machine
      if (LickDI.isOn()){
        LickDI.clear();
        SpeakerPwdAO.on(50);
        GiveReward(1);
        delayHK(210);     // 40 ms used to give 2 water pulses (250-40 = 210)
        SpeakerPwdAO.off(0);
        NosePokeVar.rewardCounter++;
        if (NosePokeVar.rewardCounter>30){
          ReportData(63, NosePokeVar.rewardCounter, (millis()-stateMachineStartTime));
          AdvanceCurrentStage();
          EndCurrentStateMachine();
          return;  // Return to loop()
        }
      }
    }
  } //  End of while(1)
}
```

As the above code snippet explains the flow of state machine, these are the steps in this SM,

1. Check for any starting state machine to run at the beginning.  
2. Initialize state machine by calling `InitializeStateMachine()` function.  
3. Set initial values of global and local variables.  
4. Repeat the following loop forever,    
   4.1. Call `HouseKeeping()` function (its role is explained above)  
   4.2. If `stateStop` is set to `true` by alarms, then,      
        4.2.1. Report ending of state machine along with number of rewards in this SM  
        4.2.2. End current state machine and set the `currentStateMachine` to `nextStateMachine`  
        4.2.3. Check for any ending state machine to run  
        4.2.4. End current training protocol  
        4.2.5. Return to Arduino main loop  
   4.3. If `LickDI` is pressed    
        4.3.1. Clear `LickDI` value  
        4.3.2. Turn on speaker `SpeakerPwdAO` with 50% load  
        4.3.3. Give 1 pulse of reward  
        4.3.4. Delay for 210 ms  
        4.3.5. Turn off speaker `SpeakerPwdAO` with 0% load  
        4.3.6. Increment the reward  
        4.3.7. If number of reward is greater than 30, then,  
               4.3.7.1. Report ending of state machine along with number of rewards in this SM  
               4.3.7.2. Advance the stage to next stage in the current training protocol  
               4.3.7.3. End current state machine and set the `currentStateMachine` to `nextStateMachine`  
               4.3.7.4. Return to Arduino main loop  


While it is not required to follow the structure for writing state machines, the following are A MUST,

- The `HouseKeeping()` function should be called in each trial.
- The value of `stateStop` variable should be checked in each trial to check for any activated alarm.

Other state machines follow similar procedure.


#### 7. Submit OpCon Experiments Remotely

##### 7.1. Install Python and required libraries

The `RemoteJobSubmission.py` file can be utilized to submit the OpCon job remotely. The `GetJobResult.py` code can be used to download experiment events, watchdog reports, and analog output files.

First user needs to install following programs and libraries,

- Install Python 3 from [Python website](https://www.python.org/downloads/) or use [Anaconda](https://www.anaconda.com/download).
- Install `paramiko` module for Python. Use `pip install paramiko` or `conda install paramiko`.

##### 7.2. Define experiment settings

Before submitting the job or downloading the result, user should modify `userInfo.in` and customize it for his/her experiment. The `userInfo.in` file contains the following settings,

```
# ---- Box & Experiment Information
RPi_IP               = 140.247.178.XXX
Box_Name             = TestBox
Subject_Name         = MegaR
Daily_Water          = 1500
Water_Minimum        = 75%
TimeSyncFreq         = 24HR
TimeSync_Time        = 06:00

# ---- Result File(s) Settings
Result_Path          = D:\Results\
Remote_File_Exts     = *.dat, *.log
Get_Analog_Results           = True
Delete_Old_Results       = False
Output_Name_Freq     = 24HR

# ---- Arduino Build Settings
Reset_Teensy_Build   = False
Delete_Kill_All      = False

# ---- Analog Settings
Analog               = True
Analog_Buffer        = 2000

# ---- Serial Settings
Serial_TimeOut       = 3900

# ---- User Information
Name                 = UserA
Email                = email@gmail.com
Enable_Email         = False

# ---- Teensy Program and Reset Settings
Reset_Pin            = 13
Program_Pin          = 19
GPIO_Pin_Type        = BCM
```

The definition of each setting is list below,

**Box & Experiment Information**

- `RPi_IP = 140.247.178.XXX` | The master Raspberry Pi (RPi) IP address.
- `Box_Name = TestBox` | Box name specific to experiment or rack/box number.
- `Subject_Name = MegaR` | Subject name to be used in the experiment.
- `Daily_Water = 1500` and `Water_Minimum = 75%` | Program sends an email to user if the subjects consumes less than `1500*0.75=1125` pulses of water daily.
- `TimeSyncFreq = 24HR` | The program syncs Teensy time with NTP server every 24 hour. (Currently the only supported frequency -- see `TimeSync_Time` below for the time of day this happens at.)
- `TimeSync_Time = 06:00` | Time of day (`HH:MM`) the daily Teensy time re-sync happens at, in addition to the one-time sync at program startup. Defaults to `Daily_Dat_File`'s time if not set. See **Tag 006** for what happens on a failed sync, and **Tag 007** for the separate pre-session sync (Teensy + Slave Pi) that runs shortly before every Training alarm.

**Result File(s) Settings**

- `Result_Path = D:\Results\` | The local path in user's PC to save experiment information when running `GetJobResult.py` code.
- `Remote_File_Exts = *.dat, *.log` | The extension of remote files to download (experiment events: \*.dat, watchdog: \*.log) when running `GetJobResult.py` code.
- `Get_Analog_Results = True` | If True, the `GetJobResult.py` code will download analog files as well.
- `Delete_Old_Results = False` | If True, the `GetJobResult.py` code deletes old result files except the most recent ones.
- `Output_Name_Freq = 24HR` | The filename for experiment events changes every 24 hour. To disable this option, set the value to False.

**Arduino Build Settings**

- `Reset_Teensy_Build = False` | The main code in RPi makes a build folder in the home directory to expedite the Arduino code compilation process for subsequent runs. If set to True, the program deletes the folder before compiling the Arduino code.
- `Delete_Kill_All = False` | If set to True, the `GetJobResult.py` code kills the program on RPi and deletes the code directory as well (`e.g., /home/pi/AutoTrainerModular`).

**Analog Settings**

- `Analog = True` | If there is an analog input device in the code, this option should be True.
- `Analog_Buffer = 2000` | The size of analog buffer saved in analog output files. The Teensy code has a fixed buffer size of 2048. However, since RPi is keeping analog values in a separate circular buffer, it can have a different size. The standard size for lab experiments is 2000.

**Serial Settings**

- `Serial_TimeOut = 3900` | If the main code on RPi does not receive any inputs from the Teensy in 3900 sec interval, it considers Teensy as `Idle` and notifies the user by email.

**User Information**

- `Name = UserA` | Name of user. It is used in emails and other places in the code.
- `Email = email@gmail.com` | The user email is used for communication. Don't worry, we do not use it for marketing purposes :smiley:.
- `Enable_Email = False` | If set to False, the program does not send email to user.

**Teensy Program and Reset Settings**

- `Reset_Pin = 13` | The reset pin on Teensy is connected to GPIO pin `13` on RPi.
- `Program_Pin = 19` | The program pin on Teensy is connected to GPIO pin `19` on RPi.
- `GPIO_Pin_Type     = BCM` | The GPIO pin numbering format on RPi (BCM or BOARD).


##### 7.3. Submit OpCon job remotely

Once the above settings are finalized, the user can submit experiment remotely by,

```sh
python RemoteJobSubmission.py
```

or just double-click on `RemoteJobSubmission.py` code.

##### 7.4. Get job results remotely

To get experiment results (events, watchdog reports, analog output files), the `GetJobResult.py` can be used,

```sh
python GetJobResult.py
```

or just double-click on `GetJobResult.py` code.

#### 8. Camera Setup

This section explains the Pi Camera recording system for anyone who hasn't touched it before, including what every setting in `camInfoM.in` does and what changing it means.

##### 8.1. How the camera files fit together

- **`PiCamMain.py`** is the program that actually runs on the camera's Raspberry Pi. It waits for trial-start/trial-stop signals from the Teensy board (over a GPIO pin) and records/saves video accordingly. It is started automatically by `RemoteJobSubmission.py` and normally does not need to be edited -- the file itself has been commented to explain what each part does, in case you ever do need to look inside it.
- **`camInfoM.in`** is the plain-text settings file that `PiCamMain.py` reads on startup (`./PiCamMain.py -f camInfoM.in`). This is where you change camera behaviour day-to-day: resolution, frame rate, rotation, recording mode, recording schedule, and where video files are stored/transferred to. The `M` in the filename stands for **Master** camera; if a second ("Slave") camera is ever added to a box, it would get its own similarly-formatted file (e.g. `camInfoS.in`). The file itself is kept deliberately uncluttered (just a one-line pointer back to this README) -- the full explanation of every setting is in [8.3](#83-caminfomin-settings-reference) below.
- **`FileTransfer.py`** runs alongside `PiCamMain.py` on the RPi and copies finished video files off the RPi according to the Transfer settings in `camInfoM.in`.
- **`convertAndTransfer.py`** can convert saved raw video (e.g. `.h264`) into a standard format (e.g. `.mp4`) and transfer files to network storage, based on the Conversion and Storage settings in `camInfoM.in`.

**Important formatting rule for `camInfoM.in` (and `userInfo.in`)**: the settings parser in `PiCamMain.py` is very simple -- it splits each line on the first `=` sign and does not understand comments placed after a value. Always put explanatory comments on their own line (starting with `#`), never after a value on the same line, and never use a second `=` sign on a settings line.

##### 8.2. Enabling a camera in userInfo.in

Whether a camera runs at all -- and which `camInfoM.in`-style file it uses -- is controlled from `userInfo.in`, in the `# ---- Camera Settings` section:

```
Run_Camera          = True
Camera_1            = [10.36.22.XX ; camInfoM.in]
```

- `Run_Camera` : `True` starts the camera/transfer scripts, `False` skips them, `Only` runs just the camera/transfer without starting the rest of the experiment.
- `Camera_1` : maps a camera's Raspberry Pi IP address to its settings file (`camInfoM.in` here). A second camera would be added as `Camera_2 = [ip ; filename]`, and so on.

##### 8.3. camInfoM.in settings reference

**Camera Settings** -- control the physical video capture:

| Setting | Meaning | What changing it means |
|---|---|---|
| `RPi_IP` | IP address of this Raspberry Pi. | Must match the actual RPi and the `Camera_1`/`Camera_N` entry in `userInfo.in`, or the code will refuse to start. |
| `Camera_Type` | `Master` or `Slave`. | Identifies this camera/RPi's role. Should stay `Master` in this file. |
| `Recording_Mode` | `B` (Buffer), `C` (Continuous), or `F` (Full continuous). | See [8.4](#84-recording-modes-buffer-vs-continuous-vs-full-continuous) below. |
| `Chunk_Period` | Split-file size in **milliseconds**, e.g. `30000` = 30s chunks. Only used in `C`/`F` mode (no effect in `B`). Defaults to `10000` (10s) if left out. | Supported in both `PiCamMain.py` and `PiCamMain_picamera2.py` (see [8.4](#84-recording-modes-buffer-vs-continuous-vs-full-continuous)). |
| `WebCam_Preview` | `True`/`False`. | `True` serves a live low-res preview stream in a browser (see [8.5](#85-live-web-preview)). Does not affect saved recordings. |
| `Camera_Resolution` | Video size in pixels, `(width, height)`. | Larger = sharper video but bigger files and more CPU load. |
| `Camera_FPS` | Frames recorded per second. | Higher = smoother video/timing but bigger files. On v2 camera modules, values above 40 fps force a cropped field of view and lock resolution to `(640, 360)` (see `setSensorMode()` in `PiCamMain.py`). |
| `Camera_Rotation` | Rotation in degrees: `0`, `90`, `180`, or `270`. | Use if the camera is mounted sideways/upside-down. |
| `Camera_Bitrate` | Compression bitrate in bits/sec. | Higher = better quality but larger files. `3000000` = 3 Mbps. |
| `Camera_Pin` | RPi GPIO pin (BCM numbering) wired to the Teensy board. | Signals trial start/stop to the camera. Do NOT change without also changing the physical wiring, or the camera will never detect trials. |
| `Camera_Format` | Video codec/container (`h264`, `mjpeg`, ...). | Affects playback/compatibility of saved videos. |
| `Stream_Port` | Network port for the live web preview. | Only relevant when `WebCam_Preview = True`. |

**Recording Schedule** -- controls when the camera is allowed to record:

| Setting | Meaning | What changing it means |
|---|---|---|
| `Record_Schedule` | `T` (Training) or `U` (User set). | `T` follows the training-session alarm times in `Teensy_Alarm_File`. `U` uses the manual `Record_Start`/`Record_Stop` times below instead. |
| `Record_Start` / `Record_Stop` | Lists of `(Hour, Minute)` pairs. | Only used when `Record_Schedule = U`. Define daily recording windows; the two lists must line up in order. |
| `Teensy_Alarm_File` | Teensy code file (e.g. `SetInitialAlarms.h`). | Only used when `Record_Schedule = T`. Defines the actual training alarm times the camera mirrors. |

**Transfer Schedule** -- controls when finished videos are moved off the RPi:

| Setting | Meaning | What changing it means |
|---|---|---|
| `Transfer_Schedule` | `T`, `U`, or `False`. | `T` transfers outside training hours automatically. `U` uses the manual `Transfer_Start`/`Transfer_Stop` window. `False` disables automatic transfer. |
| `Transfer_Start` / `Transfer_Stop` | `(Hour, Minute)` window. | Only used when `Transfer_Schedule = U`. |

**Conversion Setting** -- controls whether/how saved video is converted to a standard playable format:

| Setting | Meaning | What changing it means |
|---|---|---|
| `Convert_Video` | `True`/`False`. | `True` converts raw recorded video (e.g. `.h264`) into a standard playable file after recording. |
| `Output_Format` | `mp4`, `mkv`, ... | Container format used when `Convert_Video = True`. |
| `Output_Size` | `C` (Compressed) or `O` (Original). | `C` re-compresses to a smaller file (saves disk space, some quality loss). `O` keeps original quality/size. |

**Video Files Transfer Information** -- controls where video files live locally and remotely:

| Setting | Meaning | What changing it means |
|---|---|---|
| `Storage_Video_Dir` | Folder on the remote storage server. | The one setting in this group most users will need to change. |
| `RPi_Video_Dir` | Local folder on this RPi where videos are saved before transfer. | Advanced setting -- usually leave as-is. |
| `Protocol` | File transfer protocol (e.g. `rsync`). | Advanced setting -- usually leave as-is. |
| `Transfer_Ext` | Extra file types transferred alongside each video. | Advanced setting -- usually leave as-is. |
| `Log_File_Dir` | Local path for the transfer log. | Advanced setting -- usually leave as-is. |
| `Storage_Root` / `Storage_Host` | Optional advanced transfer settings. | Leave blank unless instructed otherwise. |

##### 8.4. Recording modes: Buffer vs Continuous vs Full continuous

`Recording_Mode` in `camInfoM.in` picks one of three recording strategies:

- **`B` (Buffer)**: the camera keeps a rolling in-memory buffer at all times, and only writes a video file to disk around each trial event detected on `Camera_Pin`. This is efficient (small files, only real trials saved) and is the normal mode for event-driven training sessions. Not schedule-gated -- reacts to `Camera_Pin` at any time, regardless of `Record_Schedule`. `Chunk_Period` has no effect in this mode.
- **`C` (Continuous)**: the camera records only during the scheduled recording window (`Record_Schedule`/`Record_Start`/`Record_Stop`, or the Training alarms in `Teensy_Alarm_File`), splitting into a new file every `Chunk_Period` (default 10s). Any chunk with no `Camera_Pin` activity nearby gets **deleted** a couple seconds after being saved -- so this keeps clips near real activity, not the entire scheduled window.
- **`F` (Full continuous)**: identical to `C` (same schedule, same `Chunk_Period` chunking) except quiet chunks are **not** deleted -- every chunk for the whole scheduled session is kept. Use this when you want the complete session recorded, not just clips around events. Uses much more disk space than `B` or `C`.

Both `C` and `F` are schedule-gated and share the same `Chunk_Period` setting; `B` is purely event-driven and doesn't use `Chunk_Period` at all.

##### 8.5. Live web preview

Setting `WebCam_Preview = True` in `camInfoM.in` serves a live, low-resolution video stream at `http://<RPi_IP>:<Stream_Port>/` (default port `9000`). This is only meant for aiming/checking the camera in a browser -- it is a separate low-res stream and has no effect on the actual video files that get saved and transferred for experiments.

## Tags

**Tag 000** Timing and Alarms  
Timing issues are addressed in four ways:
1. `Hardware Interrupts`: With event driven hardware interrupts (detecting LeverDI presses in the following code). Regardless of where the software execution is, it will be halted and the attached function will execute immediately. Functions should be designed to return without delay.
2. `Clock Based Interrupts`: Using a regularly scheduled interrupt loop (left empty here).
3. `Alarm Scheduler`: Using a "Alarm Scheduler" which must be "serviced" or checked by the running code loop. Alarms are not true interrupts, they check the time and are "serviced" when Alarm.delay() is called. For this reason, Alarm.delay() is put into the HouseKeeping function which should be called periodically in any function that does not return immediately (i.e. most state machines). The alarms repeat every day.
4. `Natural Code Sequence`:  By the natural sequence of code execution.
Note: Hardware interrupts are processed immediately. Interrupt loops run faithfully. Everything else depends on the code context.

**Tag 001** Alarm Types
1. `Training`: regular training session (required: training protocol)
2. `Special`: special session (daily water or weekly water)
3. `Utility`: service state machines: HouseLightsOn, HouseLightsOff, ...
4. `Disable`: disable current active alarm
5. `Void`: Void alarm type (set as default value)

**Tag 002** Maximum Number of Alarms  
Maximum number of alarms

**Tag 003** Analog Write Resolution  
`analogWriteResolution()` function sets the resolution of the `analogWrite()` function. It defaults to 8 bits (values between 0-255) for backward compatibility with AVR based boards. Refer this [Arduino page](https://www.arduino.cc/reference/en/language/functions/zero-due-mkr-family/analogwriteresolution/) for more information.

**Tag 004**  A-to-D-Converter Resolution  
Set A-to-D-Converter resolution to this many bits. It defaults to 10 bits (returns values between 0-1023)

**Tag 005**  
Refer this [Arduino page](https://www.arduino.cc/en/Tutorial/Smoothing) for manual averaging.

**Tag 006** Millisecond-precision `.dat` timestamps & periodic Teensy time re-sync  
Added to help diagnose mismatches between `.dat` event timestamps and camera `.events` timestamps:
- The epoch-time field of every `K,` line in `.dat` files used to be whole seconds only (`now()`, from `TimeLib`). `GetEpochNow()`/`PrintEpochValue()` in `GeneralFunctions.h` now print `<seconds>.<milliseconds>` instead, anchored to the most recent time sync. Controlled by `useMsEpoch` in `DeclareVariables.h` -- set it to `false` to instantly revert every `K,` line to the original whole-seconds-only format (e.g. if a downstream analysis script can't handle the decimal point).
- The Teensy's clock used to be synced to NTP/RPi time only once, at `MainCode.py` startup (`TimeSyncFreq` in `userInfo.in` claimed a 24-hour re-sync happened, but no code ever did it, so the Teensy's `millis()`-based clock just drifted, uncorrected, for the rest of a multi-day experiment). `MainCode.py`'s `parseData()` loop now re-syncs daily at the time set by `TimeSync_Time` in `userInfo.in` (defaults to `Daily_Dat_File`'s time). A failed re-sync (or a fallback to the RPi's own local clock instead of true NTP time) is logged every time but only emailed **once per day**, so a persistent network issue doesn't flood your inbox. Unlike the one-time startup sync, a failed periodic re-sync never aborts an already-running experiment (`syncTimeNTP(..., abortOnFailure=False)`).
- On the RPi camera side, `PiCamMain.py`'s GPIO edge handler (`interruptGPIO`/`_verifyGPIOStable` in `PiCamMain.py`) used to record the trial-event timestamp *after* the ~50 ms debounce delay rather than at the actual electrical edge, adding a systematic lag to every camera `.events` timestamp. It now captures the timestamp immediately at the edge and only uses the debounce delay to decide whether to trust it.

**Tag 007** Pre-session clock sync (Teensy + Slave Pi) & two sync-reliability fixes  
Once real pilot `.dat`/`.events` timestamp comparisons were available, two concrete bugs and one architecture gap turned up on top of Tag 006:
- **Missing serial delimiter (`syncTimeNTP()`)**: the RPi→Teensy sync wrote the epoch value with no terminating character (`ser.write(timeT)`, no `\n`). The Teensy's `Serial.parseInt()` (`serialEvent()` in `GeneralFunctions.h`) can only tell a number is complete by seeing a non-digit byte or timing out -- and `Serial.setTimeout()` is never called anywhere in the firmware, so every sync paid Arduino's default 1000 ms timeout before `setTime()` even ran, applying a value that was already ~1s stale by the time it took effect. This showed up as a rock-solid ~2s gap between `.dat` and Master's `.events` at the start of every session -- too large and too consistent to be ordinary clock drift. Fixed by appending `\n` in `MainCode.py`; no firmware change needed, since `parseInt()` already stops immediately on a non-digit character, it just never got one to stop on.
- **Silent retry-result loss (`getNtpRequest()`)**: the 4-try retry loop's `except` branch called itself recursively but without `return`, so a retry that succeeded after an earlier attempt failed had its result silently discarded -- in practice, "retry up to 4 times" behaved like "try once, then give up (or falsely report failure)". Fixed by adding the missing `return`.
- **Pre-session sync now reaches the Slave Pi, not just the Teensy**: the old `PRE_ALARM_SYNC_*` mechanism (Tag 006) only re-synced the Teensy. Renamed/expanded to `PRE_SESSION_SYNC_*` in `MainCode.py`, now three independently-toggleable steps that run in order shortly (`PRE_SESSION_SYNC_LEAD_MIN`, default 3 min) before every Training alarm:
  1. `NTP_SYNC_BEFORE_EACH_SESSION` -- Master queries a real NTP server and corrects its own local clock (`syncRPiTime()`, which now also accepts `abortOnFailure=False` so a periodic call can't kill an already-running experiment on a transient network hiccup).
  2. `SYNC_TEENSY_WITH_MASTER_CLOCK` -- relays Master's (now possibly NTP-corrected) local clock to the Teensy over serial, same mechanism as the daily re-sync.
  3. `SYNC_SLAVE_PI_WITH_MASTER_CLOCK` -- relays Master's local clock to the Slave Pi over SSH (`syncSlavePiClock()`, new; finds the Slave's IP via `getSlaveCameraIP()`, which scans `userInfo.in`'s `Camera_N` entries for whichever `camInfoX.in` has `Camera_Type = Slave`; requires `sshpass` installed on Master). Never raises and never aborts the experiment -- an offline/unreachable Slave is logged as a warning (printed live and emailed, at most once/day) and the rest of `MainCode.py` keeps running untouched. On a single-camera box (no `Camera_2` entry in `userInfo.in` at all), `syncSlavePiClock()` returns `None` rather than treating "no Slave configured" as a failure -- it prints/logs a one-line `Info...No Slave Pi mentioned in userInfo.in` note each time instead of an error, and never emails a spurious daily failure notice. Set `SYNC_SLAVE_PI_WITH_MASTER_CLOCK = False` instead if you'd rather skip this step (and its info line) entirely on a box with no Slave camera. Either way, removing/commenting out `Camera_2` in `userInfo.in` is the actual switch that stops `RemoteJobSubmission.py` from deploying anything to a Slave Pi at all -- `getCamDic()` there only iterates over whatever `Camera_N` entries exist.

  Steps 2 and 3 always relay Master's own clock rather than independently querying NTP -- if step 1 also ran, all three devices land on the exact same value instead of three separate NTP round-trips each with their own small timing variance, which matters more for lining up video/event data across devices than each one independently matching absolute NTP time. Set any of the three flags to `False` to skip just that step (e.g. `NTP_SYNC_BEFORE_EACH_SESSION = False` to keep relaying Master's clock without ever querying NTP).
- **Slave Pi's startup sync**: `PiCamMain_picamera2.py` syncs its own clock from Master (`syncTimeFromMaster()`, over SSH) once at startup, before constructing the camera object -- so `WallClockAnchor`'s monotonic-to-wallclock anchor starts from a corrected value instead of whatever the Slave's clock happened to be at boot. This alone isn't enough: real pilot data showed the Slave's own (otherwise perfectly good, NTP-disciplined) system clock spends the hours between process startup and the next session correcting itself back away from that one-time value, reopening a ~14s gap by the time a session actually starts. A `PreSessionTimeSyncer` class in `PiCamMain_picamera2.py` would re-run the same sync on the Slave's own schedule shortly before each session, but it's disabled (see its docstring) in favor of `SYNC_SLAVE_PI_WITH_MASTER_CLOCK` above driving this centrally from Master instead -- running both at once would just be two independent syncs pulling toward the same value on two different schedules.

**Tag 008** AnglePressMachine.h: block-change/target-change reconciled against Box121/Mo, then made strictly 1:1  
Box121/Mo was identified as the actual working-version reference (not this box) for the block-change logic in `changeBlockNumber()`/`updateTarget()`, which had drifted into two different shapes. Reconciling that surfaced a real behavioral gap against the intended design, fixed in the same pass:
- **Structure ported from Mo, values kept as this box's own**: `min_num_trials_in_block` and the inner `prob_block_change` (previously local variables re-declared on every call, with a `targetSeqNumber == 2` special case hard-coded active) are now the global constants `MIN_NUM_TRIALS_IN_BLOCK`/`prob_block_change`, matching Mo's structure. This box's own values (100 / 0.0075) were kept, not Mo's (50 / 0.01) -- only the *shape* of the code changed. The `targetSeqNumber == 2` special-case branches are preserved as comments (not deleted) in case that behavior is wanted again later.
- **Target change is now strictly 1:1 with block change**: previously, a block change (`changeBlockNumber()` firing, `block_num_in_session++`) could occur without the target actually changing, because `updateTarget()` could still decline (when `percent_good <= 35` and the session hadn't yet hit `maxSessionsOnTarget-1`). The decision of whether a change is warranted (`percent_good > 35`, or `numSessOnTarget >= maxSessionsOnTarget-1`) is now factored into a shared `targetChangeCriteriaMet()`, and `changeBlockNumber()` checks it (along with the existing `minSessionsOnTarget` "too early" gate) *before* attempting a block change at all. A block change can no longer fire unless it will also change the target, and (unchanged from before) the target can never change without a block change having fired, since the session-end call site always passes `block_num_in_session == 0`. `updateTarget()`'s own branching and log codes (`ReportData(11122, ...)` 1/2/3/4/5/6) are otherwise untouched.
- **Low-reward-rate override kept, now logged**: the `numSessOnTarget >= maxSessionsOnTarget-1` clause still forces a target change even when `percent_good <= 35` (i.e. the animal hasn't found the target yet) -- kept intentionally, so the animal isn't stuck forever on an unreachable target, capped at `maxSessionsOnTarget-1` sessions. New log code `ReportData(11122, 7, ...)` (plus a `Serial.println`) fires specifically on that override case, so how often it actually triggers can be checked from real session data before deciding whether/how to change the cap.
- **Session-end escape valve for low-motivation animals**: `changeBlockNumber()` requires `AnglePressVar.trialCounter >= MIN_NUM_TRIALS_IN_BLOCK` (50-100 trials) before it even attempts a block change, so an animal that never presses enough in a session never gets a chance at a block change at all -- previously leaving it stuck on the same target indefinitely, no matter how many sessions passed, since a session-end call (`block_num_in_session == 0`) never changed target. New `maxSessionsOnTargetExceeded()` (factored out of `targetChangeCriteriaMet()`, same `numSessOnTarget >= maxSessionsOnTarget-1` threshold, read at the same pre-increment point so there's no off-by-one between the two call sites) is now also checked at session-end: once a target has already run `maxSessionsOnTarget-1` full sessions, the session-end call falls through to the normal change branch instead of always declining. `percent_good` alone can NOT trigger a session-end change -- only `maxSessionsOnTargetExceeded()` can unlock that branch from a `block_num_in_session == 0` call, so a session ending with genuinely good performance but no completed block change still won't jump target. Complements a separate, not-yet-implemented fix for the same root cause (low motivation → too few trials): auto-priming free rewards early in a session if no press is detected within N minutes, independent of this state machine.

See `CHANGELOG.md` for the one-line summary of this change.

**Tag 009** Origin-calibration false-positive emails replaced with a daily digest; histogram-based resting-position estimate  
`BlinkLightsToneWaterMachine()` calibrates the origin before every session (`calibOrigin()`, up to 10 retries) and used to send an immediate `E,` email (triggering `sendEmail()` in `MainCode.py`) the moment all 10 retries failed to converge. In practice most of these were false positives: a rat resting its weight on the joystick for the ~1s sampling window (or the whole 30-40s retry sequence) produces a *stable* but *wrong* reading, which the old whole-window mean/median/SD couldn't distinguish from a genuinely miscalibrated sensor. This buried real drift among noise the user couldn't act on.
- **Histogram-clustered resting-position estimate**: `calibOrigin()`'s 1000 samples per attempt are no longer reduced to a single mean/median/SD across the whole window. New `clusterAxis()` buckets each axis's samples into a histogram (bin width `VoltToBin(0.005)`, half the existing `0.010V` SD tolerance) and returns the mean/SD of only the *most-populated* bin -- the dominant physical state during that ~1s window. If a press happens to occur for part of (not all of) the window, the resting samples cluster tightly in one bin and the press samples in another, so the minority cluster no longer drags the estimate or inflates the SD the way a plain population-wide statistic would. Doesn't help when the animal presses for the *entire* window (nothing to cluster against) -- that failure mode needs a Pi-side historical baseline from the previous session's analog log, not implemented here. Replaces the old O(n²) bubble-sort median (`calculateMedian()`, now unused and removed) with an O(n) histogram pass, so a higher sample count is now cheaper than it was, not more expensive, if ever raised later.
- **Retry delay shortened 3s -> 2s** (`originCalibRetryDelayMs`, new named constant, was a bare `delayHK(3000)` literal) between failed calibration attempts.
- **Per-session calibration outcome now reported both ways**: `ReportData(105, ...)` (already existed, fires on total failure) is joined by a new `ReportData(107, ...)` on success -- previously nothing was reported when calibration succeeded, so there was no way to know how many sessions *didn't* have a problem. The `Serial.println("E,...")` on failure is gone, replaced with an `I,` info line; MainCode.py's generic `E,`-triggers-an-email handler is shared by every other error condition in the firmware, so it couldn't be touched without suppressing unrelated alerts (camera watchdog, GPIO faults, etc.) -- removing just this one call site was the only safe option.
- **Daily digest email, sent unconditionally**: `MainCode.py`'s `K,` line handler now tallies `105`/`107` report codes into `dailyOriginCalibTotal`/`dailyOriginCalibFailed`. Once a day (`Digest_Time` in `userInfo.in`, defaults to `Daily_Dat_File`'s time, same fallback convention as `TimeSync_Time`), one email reports "X of Y sessions today had an origin difference beyond the acceptable threshold" and the counters reset -- regardless of whether X is 0, so the digest doubles as a check that the box's email pipeline is still alive, not just a origin-drift alert.

See `CHANGELOG.md` for the one-line summary of this change.

**Tag 010** Per-box params extracted from AnglePressMachine.h and SpecificFunctions.h into BoxParams.h  
Every box's `AnglePressMachine.h` and `SpecificFunctions.h` carried a handful of per-box/per-animal values (`targetSeq`, `boundWidth`, `MAX_NUM_BLOCK_CHANGES`, `MIN_NUM_TRIALS_IN_BLOCK`, `prob_block_change`, `dist_factor`, `toneDelay`, `toneDuration`, plus the reward/clamp probabilities below) mixed in with otherwise-identical shared logic -- see the params table produced during the fleet audit (2026-09-15). This meant every fix to the shared logic had to be hand-merged per box to avoid clobbering those values (as done for Tags 008/009), instead of a plain file copy. New `StateMachines/BoxParams.h` holds just those per-box values -- copied per box like `SetHardwareConfig.h`/`userInfo.in`/`camInfoM.in`, never overwritten by a code update -- and both files now `#include "BoxParams.h"` instead of declaring these inline.
- **Reward/clamp probabilities also moved**: `ToneButNoReward`, `NoToneButReward`, `probabilistic_reward`, `miniClampOff`, `miniClampProb`, `rewardProbMiniClamp`, `blockClampOff`, `numOfBlockClamps`, `rewardProbBlockClamp[3]`, plus `maxRewardCounter`, `RAND_PULSES`, `maxRewDelay`, `minRewDelay` -- currently identical across the whole fleet, but exactly the kind of per-animal tuning value this file exists for, so moved alongside the rest before any box actually needs to diverge on them. `rewDelay`/`lickTime` deliberately NOT moved -- both are live runtime state (reassigned via `random()`/`millis()` elsewhere), not parameters, despite sitting in the same declaration block.
- **PhotometryBox_2/Rasmalai's one active `delayHK(250);` in `ToneRewardLick()` (vs commented out everywhere else) is deliberately left alone, not parameterized** -- an earlier version of this tag converted it to a `holdToneAfterOnset` flag, but the user found that more confusing than the plain difference it replaced and asked to leave it buried in Rasmalai's `SpecificFunctions.h` as-is, to be cleaned up for future animals instead. `SpecificFunctions.h` is therefore identical on every box *except* Rasmalai's one line.
- **Net effect**: `AnglePressMachine.h` is now byte-identical across the entire fleet; `SpecificFunctions.h` is identical everywhere except Rasmalai's one intentionally-unparameterized line. Propagating a future logic fix to all boxes is close to a plain file copy (as already done for `BlinkLightsToneWaterMachine.h`/`MainCode.py` in Tag 009), and `diff`/`md5sum` across the fleet immediately shows which boxes are stale -- no need to first separate "real difference" from "just this box's calibration values" by hand.

See `CHANGELOG.md` for the one-line summary of this change.

**Tag 011** Press-tier machines (OneThird/Half/TwoThird/FullPress) upgraded to AnglePress's press/bottom-detection algorithm  
`OneThirdPress`/`HalfPress`/`TwoThirdPress`/`FullPressMachine.h` were identical to each other except naming and `dist_thresh`, and used an older running-average-speed detection algorithm distinct from (and predating) `AnglePressMachine.h`'s trajectory-buffer-based one. All four rewritten to use the exact same detection algorithm as `AnglePressMachine.h`, differing from it only by design in three ways: (1) a static -25/+25 degree good-angle window instead of AnglePress's per-session adaptive boundary, (2) a training-stage-specific, file-local distance threshold instead of AnglePress's shared per-animal `dist_factor`, (3) stage-progression (`AdvanceCurrentStage()`) left exactly as it was, not touched.
- **Shared detection code relocated to `SpecificFunctions.h`**: `findTrueStartIdx()`, `traverseTrajectory()`, `report_goodDistance()` (renamed from `report_goodDistance_AnglePress`), and the timing constants `QUIET_SAMPLES_FOR_BOTTOM`/`trial_check_loop_time`/`bottom_detection_loop_time` moved out of `AnglePressMachine.h` into `SpecificFunctions.h`. Necessary because `StateMachineHeaders.h` `#include`s the press-tier machines *before* `AnglePressMachine.h` -- code only defined there wasn't yet visible to them. `AnglePressMachine.h`'s own behavior is unchanged, just relocated with call sites updated.
- **`report_goodAngle()` is one shared function for every state machine**, not a separate static-window variant: it takes explicit `angleLower`/`angleUpper` bounds. `AnglePressMachine.h` passes its own `AnglePressVar.lower/upper`; the four press-tier machines pass a fixed `-25`/`25`. Replaces both the old `report_goodAngle_AnglePress()` (deleted) and an intermediate `report_goodAngle_static()` (renamed) from an earlier draft of this tag.
- **Distance thresholds are each file's own *effective* value** -- `HalfPressMachine.h` and `FullPressMachine.h` had a pre-existing mismatch where the struct declared one threshold (0.50, 0.80) but `update_..._thresh()` silently overwrote it with a different one (0.30, 0.46) before every session; the applied (second) value is what was actually running, so that's what's kept. `OneThirdPress` and `TwoThirdPress` had no such mismatch (both consistent at 0.33/0.67) but were deliberately changed to new values (0.20, 0.40) for a more even progression across the four stages: 0.20 / 0.30 / 0.40 / 0.46 (4.4mm / 6.6mm / 8.8mm / 10.12mm, of `lever_max_mm` = 22mm). Each is a `<name>DistFactor` constant local to its own file, not `BoxParams.h` -- a fixed property of that training stage, not a per-animal calibration value.
- **Reward logic and `ReportData` codes match `AnglePressMachine.h`'s exactly** (`give_normal_reward_<X>Press()` mirrors `give_normal_reward_AnglePress()`'s branching and codes 1001-1004/63±3) -- now gated on `good_distance && good_angle`, not distance alone. MiniClamp handling is unchanged from before; block-clamp support was **not** added (didn't exist in these files previously, not requested).

**Tag 012** RPi_Pass/WD_Email/WD_Pass moved out of userInfo.in into a gitignored wdCred.in, ahead of version-controlling the whole fleet  
`userInfo.in` embedded three real credentials directly (`RPi_Pass` -- the Pi's own SSH login, base64-obfuscated not encrypted; `WD_Pass` -- the watchdog Gmail app password, same encoding; `WD_Email`), identical fleet-wide, unlike `cred.in.gz` which was already excluded from tracking. Committing `userInfo.in` as-is into the new fleet-wide git repo (see below) would have baked these into history permanently.
- **New `wdCred.in`** holds just these three lines, gitignored. `userInfo.in` keeps everything else (`Cred_File`, `RPi_ID`, `WD_SMTP`/`WD_SMTP_Port`/`WD_SSL`, and all the genuinely useful per-box identity/config) tracked normally -- only the 3 actual secrets moved.
- **4 Python files merge it back in** at the exact point each already read `userInfo.in` -- `MainCode.py`, `RemoteJobSubmission.py`, `GetJobResult.py`, `PiCamMain_picamera2.py` (the only files that actually reference `RPi_Pass`/`WD_Pass`/`WD_Email`, out of 8 that read `userInfo.in` at all) now also call `userConfig.update(getUserConfig('wdCred.in', '='))` right after their existing `userConfig = getUserConfig('userInfo.in', '=')`. Every existing `userConfig['RPi_Pass']` etc. read elsewhere in those files is unchanged -- the dict just has one more merge step before anything reads from it.
- **TestBox's own former standalone git repo** (separate from this fleet-wide one, 10 commits, predates this tag) already had `userInfo.in` -- including these secrets -- in its history. That `.git` was removed entirely (not merged in) as part of setting up the fleet-wide repo, which fully clears that exposure since the object database isn't kept; see `GIT_HISTORY_ARCHIVE.md` (message-only export, no patch content, so nothing from those old commits' `userInfo.in` diffs is re-embedded there) for the commit log.

**Tag 013** Press-boundary trial markers (codes 64/74) for detecting dropped `.dat` lines  
`.dat` files were observed to be missing lines, with no way to tell how many press records had been lost or where. The `21, 1` / `21, 0` lines that bracket every press are emitted by `GPIOOutDO.on()`/`.off()` (pin 21, see `SetHardwareConfig.h`) via `ReportData(pinNum, ...)` in `HardwareLibrary/HardwareClass.cpp` -- they carry no trial identity, so a missing pair is indistinguishable from a press that never happened. Two new diagnostic lines now bracket each press alongside them, in all five press state machines (`AnglePressMachine.h`, `OneThirdPress`/`HalfPress`/`TwoThirdPress`/`FullPressMachine.h`):
- **`64, <counter>, <ms>` immediately after the `21, 1` line** (press start, right after `GPIOOutDO.on()`), and **`74, <counter>, <ms>` immediately after the `21, 0` line** (press end, right after `GPIOOutDO.off()`). Codes `64`/`74` were unused fleet-wide as event types and are outside Teensy pin range, so they can't collide with a hardware-emitted `ReportData(pinNum, ...)` line. A gap in the counter sequence is a dropped press record; a `21,1` with no `64` (or vice versa) is a dropped individual line -- both now countable rather than invisible.
- **The counter differs by machine, deliberately.** `AnglePressMachine.h` reports `AnglePressVar.trialCounter`, which `resetSession()` zeroes on every block change -- so gaps there are only meaningful *within* a block, segmented on the existing `121, block_num_in_session` lines, and a reset back to 1 is expected rather than a drop. The four press-tier machines report `<Tier>PressVar.pressCounter`, which is never reset, so those are monotonic across the whole session. A free-running session-wide counter was considered for AnglePress and not added -- aligning the marker with the counter the rest of that machine's logs already use (`991`, `981`) was judged more useful than a second, parallel numbering scheme.
- **The increment was moved above `GPIOOutDO.on()`** in all five files so the `64` line reports the press that just started rather than the previous one. Nothing reads the counter between its old and new position, so no behavior changes.
- **Free cross-check**: `ReportData1(991, trialCounter, ...)` (AnglePress, block end) and `ReportData(999/989, pressCounter, ...)` (press tiers, machine end) already report the same counters. The count of `64` lines in a block should equal the corresponding end-of-block value -- an integrity check that doesn't depend on the `64` sequence itself being intact.
- **Scope**: this shows *that* a line was lost, not *where* -- it can't distinguish a Teensy-side `reportQueue` overflow from a serial or Pi-side write loss. Separating those would need queue-depth logging, not done here. The feature itself adds 2 lines per press to that same queue, negligible against the ~15 a trial already emits.

See `CHANGELOG.md` for the one-line summary of this change.
