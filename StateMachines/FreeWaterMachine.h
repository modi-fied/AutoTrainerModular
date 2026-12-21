#ifndef _FreeWaterMachine_h
#define _FreeWaterMachine_h

/*
FreeWaterMachine -- ad-lib water for overnight use (e.g. the night before
surgery). Self-contained: uses only the framework (GeneralFunctions.h,
DeclareVariables.h, SetHardwareConfig.h), nothing from SpecificFunctions.h
or the other state machines.

  - On entry: tone + fwCuePulses free drops to draw the animal to the port.
  - Every fwCueIntervalMs: the same tone + free drops again.
  - Every lick onset: fwLickPulses of water, no tone. Lick rewards stop once
    fwMaxLickPulses is reached in a day (guards against a chattering lick
    sensor); the count resets daily at fwCapResetHour:fwCapResetMinute.
  - House lights follow the daily light cycle set by the Utility
    HouseLightsOn/HouseLightsOff alarms in SetInitialAlarms.h (via ligS).

Every pulse goes through GiveReward(), so it counts toward dailyIntake and
weeklyIntake.

Alarms: Training alarms are absorbed (no session start, no
BlinkLightsToneWater at night) and Utility alarms only switch the lights.
Any alarm that asks for a *different* machine (e.g. the Special
DailyWater/WeeklyWater alarms) is honoured, so the daily/weekly water
accounting and "D," report still happen; the framework comes back here
afterwards via the protocol's non-session machine.

Use in SetStateMachineTP.h as both session and non-session machine:
    {FreeWater,            FreeWater}

ReportData codes:
  301, entry count         machine entered
  302, fwCuePulses         tone + free-drop cue
  303, fwLickPulses        lick reward
  304, fwLickPulsesGiven   lick-reward cap reached, lick rewards stopped
  305, nextStateMachine    alarm absorbed, machine kept running
  306, 1/0                 house lights set on/off
  307, fwLickPulsesGiven   daily cap reset; value is the previous day's count
*/

// ---- Parameters ----
int fwCuePulses = 5;                          // free drops given with each tone cue
unsigned long fwCueIntervalMs = 30UL*60*1000; // tone + free drops every 30 min
unsigned long fwToneMs = 250;                 // cue tone duration (ms)
int fwLickPulses = 1;                         // pulses per lick onset
unsigned long fwMinLickIntervalMs = 200;      // min time between two lick rewards (ms)
int fwMaxLickPulses = 25000;                  // daily cap on lick-reward pulses (125 mL at 5 uL/pulse)
int fwCapResetHour = 7;                       // lick-pulse count resets daily at this time
int fwCapResetMinute = 0;

// ---- State (kept across re-entries) ----
int fwLickPulsesGiven = 0;
int fwEntryCount = 0;
bool fwCapReported = false;                   // cap-reached "E," email sent for the current day
long fwCapDay = -1;                           // day index of the current cap window

// Reset the lick-pulse count once per day at fwCapResetHour:fwCapResetMinute.
// The cap window is keyed by day index, so a reset missed while another
// machine (e.g. DailyWater) was running happens as soon as we are back.
void fwCheckCapReset() {
  time_t t = now();
  long day = (long)elapsedDays(t);
  if (hour(t)*60 + minute(t) < fwCapResetHour*60 + fwCapResetMinute) day--;
  if (day == fwCapDay) return;
  if (fwCapDay >= 0) ReportData(307, fwLickPulsesGiven, millis()-stateMachineStartTime);
  fwCapDay = day;
  fwLickPulsesGiven = 0;
  fwCapReported = false;
}

void fwSetHouseLights(bool on) {
  if (on) {
    HouseRedDO.on();
    HouseGreenDO.on();
    HouseBlueDO.on();
    IRLightDO.off();
  }
  else {
    HouseRedDO.off();
    HouseGreenDO.off();
    HouseBlueDO.off();
    IRLightDO.on();
  }
  CamLeftDO.off();
  CamRightDO.off();
}

// Light state the daily cycle wants right now: 1 = on, 0 = off, -1 = no
// on/off pair of Utility alarms defined. ligS holds the earlier alarm in
// H1/E1 and the later in H2/E2. Inclusive at T1/T2 (unlike sigH() in
// FinalSetup()) so this agrees with the Utility alarm in the very second it
// fires instead of flipping the lights back for one second.
int fwScheduledLights() {
  if (ligS.H1 < 0 || ligS.H2 < 0) return -1;
  long T1 = totSec(ligS.H1, ligS.M1, ligS.S1);
  long T2 = totSec(ligS.H2, ligS.M2, ligS.S2);
  long T  = totSec(hour(), minute(), second());
  stateMachine ev = (T >= T1 && T < T2) ? ligS.E1 : ligS.E2;
  return (ev == HouseLightsOn) ? 1 : 0;
}

void fwToneAndDrops() {
  ReportData(302, fwCuePulses, millis()-stateMachineStartTime);
  SpeakerPwdAO.on(50);
  RedLED_DO.on();
  delayHK(fwToneMs);
  SpeakerPwdAO.off(0);
  RedLED_DO.off();
  GiveReward(fwCuePulses);
}

// -----------------------------------------   FreeWaterMachine
void FreeWaterMachine() {
  InitializeStateMachine();
  fwEntryCount++;
  ReportData(301, fwEntryCount, millis()-stateMachineStartTime);

  int lightsApplied = -1;
  int lightsWanted = fwScheduledLights();
  if (lightsWanted >= 0) {
    fwSetHouseLights(lightsWanted == 1);
    lightsApplied = lightsWanted;
    ReportData(306, lightsApplied, millis()-stateMachineStartTime);
  }

  fwToneAndDrops();
  unsigned long lastCue = millis();
  unsigned long lastLickReward = 0;
  LickDI.clear();

  while (1) {
    HouseKeeping();

    if (stateStop) {
      if (nextStateMachine != currentStateMachine) {
        // An alarm wants another machine (e.g. DailyWater/WeeklyWater): hand over.
        EndCurrentStateMachine();
        EndCurrentTrainingProtocol();
        return;
      }
      // Training/Utility alarm targeting this machine: keep running, drop
      // any session start/end machines so nothing blinks lights later.
      ReportData(305, nextStateMachine, millis()-stateMachineStartTime);
      stateStop = 0;
      nextTrainingProtocol = currentTrainingProtocol;
      startStateMachine = DoNothing;
      endStateMachine = DoNothing;
    }

    // Keep the house lights on the daily cycle
    lightsWanted = fwScheduledLights();
    if (lightsWanted >= 0 && lightsWanted != lightsApplied) {
      fwSetHouseLights(lightsWanted == 1);
      lightsApplied = lightsWanted;
      ReportData(306, lightsApplied, millis()-stateMachineStartTime);
    }

    // Periodic tone + free drops
    if ((millis() - lastCue) >= fwCueIntervalMs) {
      fwToneAndDrops();
      lastCue = millis();
      LickDI.clear();
    }

    // Water on each lick onset, no tone
    fwCheckCapReset();
    if (LickDI.isOn()) {
      LickDI.clear();
      if (fwLickPulsesGiven >= fwMaxLickPulses) {
        if (!fwCapReported) {
          ReportData(304, fwLickPulsesGiven, millis()-stateMachineStartTime);
          Serial.println("E,FreeWater daily lick-reward cap reached; lick rewards stopped until the daily reset (cue drops continue).");
          fwCapReported = true;
        }
      }
      else if ((millis() - lastLickReward) >= fwMinLickIntervalMs) {
        ReportData(303, fwLickPulses, millis()-stateMachineStartTime);
        GiveReward(fwLickPulses);
        fwLickPulsesGiven += fwLickPulses;
        lastLickReward = millis();
      }
    }
  }
}

#endif
