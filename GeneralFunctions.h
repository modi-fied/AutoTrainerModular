/*
  This file defines general functions other than state machines.
*/

#ifndef _GeneralFunctions_h
#define _GeneralFunctions_h

// -----------------------------------------   CreateHDW_DI
void CreateHDW_DI(DI_HDW &pin, String pinNAM, uint8_t pinN, OnInterruptFunc Func, int interruptMode){
  // Set basic pin properties
  pin.pinName = pinNAM; // name of the pin
  pin.pinNum = pinN;
  pin.pinTyp = DIGITAL;
  pin.pinMod = INPUT;

  // Set the pin mode
  pinMode(pin.pinNum, pin.pinMod); // attach this pin number to be an input pin

  // Attach pin hardware interrupt
  pin.pinInterruptHandler = Func;
  pin.interruptMode = interruptMode;
  attachInterrupt(pinN, Func, interruptMode);

  // Adding the pointer of digital input hardware class to the digitalInHDW array
  digitalInHDW[numDigitalInputHDW++] = &pin;

}


// -----------------------------------------   CreateHDW_DO
void CreateHDW_DO(DO_HDW &pin, String pinNAM, uint8_t pinN, uint8_t pinInvStatus){
  // Set basic pin properties
  pin.pinName = pinNAM;
  pin.pinNum = pinN;
  pin.pinTyp = DIGITAL;
  pin.pinMod = OUTPUT;

  // Set the pin mode
  pinMode(pin.pinNum, pin.pinMod);

  // Adding the pointer of digital output hardware class to the digitalOutHDW array
  digitalOutHDW[numDigitalOutputHDW++] = &pin;

  // Set the pin invert status [High -> Low , Low -> High]
  if (pinInvStatus == invertY)
  {
    pin.pinInvertStatus = true;
    pin.pinOnValue = LOW;
    pin.pinOffValue = HIGH;
  }
  else if (pinInvStatus == invertN)
  {
    pin.pinInvertStatus = false;
    pin.pinOnValue = HIGH;
    pin.pinOffValue = LOW;
  }

  // Turn off the digital output at initialization
  pin.off();

}

// -----------------------------------------   CreateHDW_AI
void CreateHDW_AI(AI_HDW &pin, String pinNAM, uint8_t pinN, double noise, int thresh, int direction){
  // Set basic pin properties

  pin.pinName = pinNAM;
  pin.pinNum = pinN;
  pin.pinTyp = ANALOG;
  pin.pinMod = INPUT;
  pin.thresh = thresh;
  pin.direction = direction;

  // Set analog read resolution (same for all analog channels)
  analogReadResolution(analogHDWReadResolution);

  // Set the pin mode
  pinMode(pin.pinNum, pin.pinMod);

  pin.noise = noise;
  pin.binNoise = VoltToBin(noise); // convert voltage noise to binary value

  // Adding the pointer of analog hardware class to the analogInHDW array
  analogInHDW[numAnalogInputHDW++] = &pin;

  if (!analogIntervalTimerActivated) // what is this for?
  {
    // toDoTimer[0].begin(analogInterruptHandler, analogSamplingTimePeriod);  // e.g., 1000 microseconds = 1 ms = 1000 Hz = 1 kHz
    NVIC_SET_PRIORITY(IRQ_GPT1, 50);
    analogInterruptTimer.begin(analogInterruptHandler, analogSamplingTimePeriod);
    analogIntervalTimerActivated = true;
  }

}


// -----------------------------------------   CreateHardware
void CreateHDW_AO(AO_HDW &pin, String pinNAM, uint8_t pinN){
  // Set basic pin properties
  pin.pinName = pinNAM;
  pin.pinNum = pinN;
  pin.pinTyp = ANALOG;
  pin.pinMod = OUTPUT;

  // Set the pin mode
  pinMode(pin.pinNum, pin.pinMod);

  // Adding the pointer of analog output hardware class to the analogOutHDW array
  analogOutHDW[numAnalogOutputHDW++] = &pin;

}


// -----------------------------------------   AlarmCalBack
void AlarmCallBack(){

   // Get the id of current triggered alarm to pull up details of triggered alarm
   AlarmID_t currentAlarmId = Alarm.getTriggeredAlarmId(); // Global variable

   // Get the type of the triggered alarm
   alarmType aType = alarms[currentAlarmId].type;

   // Switch-Case based on alarm type
   switch (aType) {
      case Training:
         ReportData(71, 1, (millis()-stateMachineStartTime));

         stateStop = 1;

         previousTrainingProtocol = currentTrainingProtocol;
         previousStateMachine = currentStateMachine;

         nextTrainingProtocol = alarms[currentAlarmId].protocol;
         nextStateMachine = trainingProtocol[nextTrainingProtocol][currentStage[nextTrainingProtocol]][0];

         startStateMachine = alarms[currentAlarmId].startSM;
         endStateMachine = alarms[currentAlarmId].endSM;
         break;

      case Special:
         stateStop = 1;

         previousTrainingProtocol = currentTrainingProtocol;
         previousStateMachine = currentStateMachine;

         nextStateMachine = alarms[currentAlarmId].specialSM;
         nextTrainingProtocol = currentTrainingProtocol; // Just for code purpose

         startStateMachine = alarms[currentAlarmId].startSM;
         endStateMachine = alarms[currentAlarmId].endSM;
         break;

      case Utility:

         previousStateMachine = currentStateMachine;
         currentStateMachine = alarms[currentAlarmId].startSM;

         // Run utility state machine
         stateMachineFunc[currentStateMachine]();

         stateStop = 1; // Since it will reset to zero in the above call

         // Change current state machine back to previous state machine
         currentStateMachine = previousStateMachine;
         previousStateMachine = alarms[currentAlarmId].startSM;

         // Overwrite the next state machine and training protocol
         nextStateMachine = currentStateMachine;
         nextTrainingProtocol = currentTrainingProtocol; // Just for code purpose

         break;

      case Disable:

         // Do nothing if the current state machine is a non-session
         if (currentStateMachine == trainingProtocol[currentTrainingProtocol][currentStage[currentTrainingProtocol]][1]){
             break;
         };

         stateStop = 1;
         // Change the current training protocol if trainingNo >= 0
         // trainingNo = -1 is just a flag1 variable to leave the current training protocol untouched

         if (alarms[currentAlarmId].protocol != -1){
            previousTrainingProtocol = currentTrainingProtocol;
            nextTrainingProtocol = alarms[currentAlarmId].protocol;
         }
         else{
            previousTrainingProtocol = currentTrainingProtocol;
            nextTrainingProtocol = currentTrainingProtocol;
         }

         previousStateMachine = currentStateMachine;

         // Set the next state machine to the non-session state machine of current stage of next training protocol
         nextStateMachine = trainingProtocol[nextTrainingProtocol][currentStage[nextTrainingProtocol]][1];
         break;

      default:
         break;
   }
}

// -----------------------------------------   RunStartANDEndStateMachine
void RunStartANDEndStateMachine(stateMachine *StMachine){
   /*
   Check if any start or end state machine exists. This happens at the beginning
   or end of training session. It resets the StMachine to DoNothing at the end.
   */
   ReportData(1, 1, millis()-stateMachineStartTime);
   
   if (*StMachine != DoNothing){
      // Change current state machine to StMachine momentarily
      previousStateMachine = currentStateMachine;
      currentStateMachine = *StMachine;

      // Run starting state machine
      stateMachineFunc[currentStateMachine]();

      // Change current state machine back to previous state machine
      currentStateMachine = previousStateMachine;
      previousStateMachine = *StMachine;

      // Reset the starting or ending state machine to DoNothing to avoid re-entry in case of stage promotion
      *StMachine = DoNothing;
      
	ReportData(1, 2, millis()-stateMachineStartTime);
   }
   
   ReportData(1, 3, millis()-stateMachineStartTime);
   Serial.print("I,...new stateMachine started: ");
   Serial.println(currentStateMachine);
}

// -----------------------------------------   AdvanceCurrentStage
void AdvanceCurrentStage(bool changeSMFlag=true){
   /*
   Advance the current stage of the current training protocol if:
     1. it is not the last one.
     2. its next stage is not "DoNothing"
   */
   if (currentStage[currentTrainingProtocol]+1 < maxNumStage){
      if (trainingProtocol[currentTrainingProtocol][currentStage[currentTrainingProtocol]+1][0] != DoNothing) {
         currentStage[currentTrainingProtocol]++;
      }
   }

   if (changeSMFlag){
     previousStateMachine = currentStateMachine;
     previousTrainingProtocol = currentTrainingProtocol;
     nextTrainingProtocol = currentTrainingProtocol; // Remains the same
     nextStateMachine = trainingProtocol[nextTrainingProtocol][currentStage[nextTrainingProtocol]][0];
   }
};

// -----------------------------------------   EndCurrentStateMachine
void EndCurrentStateMachine(){
   /*
   End the current stage of the current training protocol.
   */
   ReportData(62, 1, (millis()-stateMachineStartTime));
   currentStateMachine = nextStateMachine;
}

// -----------------------------------------   EndCurrentTrainingProtocol
void EndCurrentTrainingProtocol(){
   /*
   End the current training protocol.
   */
   ReportData(72, 1, (millis()-stateMachineStartTime));
   currentTrainingProtocol = nextTrainingProtocol;
}

// -----------------------------------------   GetUpcomingNonSessionStateMachine
void GetUpcomingNonSessionStateMachine(){
  /*
  Return the upcoming non-session state machine of current stage of upcoming training protocol
  */
  previousStateMachine = currentStateMachine;
  previousTrainingProtocol = currentTrainingProtocol;

  if (alarms[currentAlarmId+1].protocol != -1){
    nextTrainingProtocol = alarms[currentAlarmId+1].protocol;
  }
  else{
    nextTrainingProtocol = currentTrainingProtocol;
  }

  nextStateMachine = trainingProtocol[nextTrainingProtocol][currentStage[nextTrainingProtocol]][1];
}

// -----------------------------------------   GetCurrentNonSessionStateMachine
void GetCurrentNonSessionStateMachine(){
  /*
  Return the current non-session state machine of current stage of current training protocol
  */

  previousStateMachine = currentStateMachine;
  nextTrainingProtocol = currentTrainingProtocol; // Keep training protocol same
  nextStateMachine = trainingProtocol[nextTrainingProtocol][currentStage[nextTrainingProtocol]][1];
}

// -----------------------------------------   HouseKeeping
void HouseKeeping(unsigned long delayT = 0){
/*
   Alarms and Timers are only checked and their functions called when you use
   this delay function. We pass 0 for minimal delay.
   Alarm.delay(milliseconds);
*/

  // Check serialEvent() function
  serialEvent();

  // Hourly update to RPi [in case Teensy crashes]
  if ( (now() - timeStampTeensy) >= 3600 )
  {
    ReportData(97, 97, (millis()-stateMachineStartTime));
    timeStampTeensy = now();
  }

  if (delayT == 0)
  {
    delayT = maxTimeSerialOutHK;
  }

  unsigned long t44 = millis();
  while ((millis()-t44) < delayT) {

  }

  if ((millis()-t44) > delayT)
  {
    Serial.println("E,Sending queue data took more than set time.");
  }

  Alarm.delay(0); // 0 milliseconds
}

// -----------------------------------------   delayHK
void delayHK(unsigned long delayT){
/*
   Modified delay function to push serial queue data out of Teensy board
*/

  unsigned long t44 = millis();
  while ( (millis()-t44) < delayT ){
    serialEvent();
  }
}


// -----------------------------------------   InitializeStateMachine
void InitializeStateMachine(){
  stateStop=0;                     // Allow state machine to cycle
  ClearDigitalInputValues();       // Clear all digital inputs (e.g., lever, lick)
  ClearAnalogTriggers();           // Clear all analog input triggers (e.g., analog lever)
  stateMachineStartTime=millis();  // Time in milliseconds from start of state machine
  entryTime=now();                 // Time in seconds      from start of experiment
  ReportData(61, 1, (millis()-stateMachineStartTime));
}


// -----------------------------------------   GiveReward ## Pass pin class to make it more modular
void GiveReward(int numPulses){
  ReportData(51, numPulses, (millis()-stateMachineStartTime));
  // Deliver water, runs for 40ms for each reward pulse, interrupts still active, not slowed
  for (int i=0;i<numPulses;i++){
    WaterDO.on();      // Water ON
    delayHK(rewardTime);
    WaterDO.off();     // Water Off
    delayHK(60);
    dailyIntake++;
    weeklyIntake++;
  }
  ReportData(52, 0, (millis()-stateMachineStartTime));
}


// -----------------------------------------   CheckArraySize
void CheckArraySize(String parName, int arrSize, int S){
  if (S > arrSize)
  {
    String errMsg;
    errMsg = "E,Array " + parName + " index out of bound " + String(S) + ">"
          + String(arrSize) + " in SM " + stateMachineName[currentStateMachine]
          + ", Now(s): " + String(now());
    Serial.println(errMsg);
  }
}


// -----------------------------------------   SyncInitialTime
void SyncInitialTime(){
  Serial.println("I,Waiting for time sync message from master R-Pi (e.g. T1506298500)");
  while (timeStatus() == timeNotSet) {
    serialEvent();
  }

  // Check the time sync status
  if ( timeStatus() == timeNotSet ) {
    Serial.println("E,Time is not synced.");
  }
  else{
    Serial.println("I,Teensy time is synced with NTP. Continue ...");
  }
}

// -----------------------------------------   DigitalClockDisplay
void DigitalClockDisplay(){
  Serial.print("I,Date: ");
  Serial.print(year());
  Serial.print('-');
  Serial.print(month());
  Serial.print('-');
  Serial.print(day());
  Serial.print(" , Time: ");
  Serial.print(hour());
  PrintClockDigits(minute());
  PrintClockDigits(second());
  Serial.println();
}

// -----------------------------------------   PrintClockDigits
void PrintClockDigits(int digits){
  Serial.print(':');
  if (digits < 10)
  {
    Serial.print('0');
  }
  Serial.print(digits);
}

// -----------------------------------------   SetDailyAlarms
void SetDailyAlarms(int H, int M, int S, alarmType typ, int ptcl, stateMachine stSM, stateMachine enSM, stateMachine spSM){
  // Find total number of alarms
  numAlarms = Alarm.count();

  // Check if numAlarms < maxNumAlarms
  if (numAlarms > maxNumAlarms) {
    Serial.println("E,Total number of alarms exceeds.");
    Serial.println("E,Change maxNumAlarms in DeclareVariables.h and dtNBR_ALARMS in TimeAlarms.h");
  }
  else{
    alarms[numAlarms].type = typ;
    alarms[numAlarms].protocol = ptcl;
    alarms[numAlarms].startSM = stSM;
    alarms[numAlarms].endSM = enSM;
    alarms[numAlarms].specialSM = spSM;
    alarms[numAlarms].id = Alarm.alarmRepeat( H,  M,  S, AlarmCallBack);
  }

  if ( (typ == Utility) && ((stSM == HouseLightsOn) || (stSM == HouseLightsOff)) )
  {

    if (ligS.H3 < 0)
    {
      ligS.H3 = H;
      ligS.M3 = M;
      ligS.S3 = S;
      ligS.E3 = stSM;
    }
    else
    {
      if (totSec(H, M, S) > totSec(ligS.H3, ligS.M3, ligS.S3))
      {
        ligS.H2 = H;
        ligS.M2 = M;
        ligS.S2 = S;
        ligS.E2 = stSM;
        ligS.H1 = ligS.H3;
        ligS.M1 = ligS.M3;
        ligS.S1 = ligS.S3;
        ligS.E1 = ligS.E3;
      }
      else
      {
        ligS.H1 = H;
        ligS.M1 = M;
        ligS.S1 = S;
        ligS.E1 = stSM;
        ligS.H2 = ligS.H3;
        ligS.M2 = ligS.M3;
        ligS.S2 = ligS.S3;
        ligS.E2 = ligS.E3;
      }
    }
  }
}

// -----------------------------------------   FinalSetup
void FinalSetup(){

  // Send analog input pin numbers to RPi for file names
  if (numAnalogInputHDW > 0)
  {
    Serial.print('P');
    for (int i = 0; i<numAnalogInputHDW; i++){

      Serial.print(',');
      Serial.print(analogInHDW[i]->pinNum);

    }
    Serial.println();
  }

  // Check HouseLights
  if (sigH(totSec(ligS.H1,ligS.M1,ligS.S1), totSec(ligS.H2,ligS.M2,ligS.S2), totSec(hour(),minute(),second())))
  {
    Serial.println("I,The initial house light status: " + String(stateMachineName[ligS.E1]));
    stateMachineFunc[ligS.E1]();
  }
  else
  {
    Serial.println("I,The initial house light status: " + String(stateMachineName[ligS.E2]));
    stateMachineFunc[ligS.E2]();
  }

}

// -----------------------------------------   SetWeeklyAlarms
void SetWeeklyAlarms(timeDayOfWeek_t DOW, int H, int M, int S, alarmType typ, int ptcl, stateMachine stSM, stateMachine enSM, stateMachine spSM){
  // Find total number of alarms
  numAlarms = Alarm.count();

  // Check if numAlarms < maxNumAlarms
  if (numAlarms > maxNumAlarms) {
    Serial.println("E,Total number of alarms exceeds.");
    Serial.println("E,Change maxNumAlarms in DeclareVariables.h and dtNBR_ALARMS in TimeAlarms.h");
  }
  else{
    alarms[numAlarms].type = typ;
    alarms[numAlarms].protocol = ptcl;
    alarms[numAlarms].startSM = stSM;
    alarms[numAlarms].endSM = enSM;
    alarms[numAlarms].specialSM = spSM;
    alarms[numAlarms].id = Alarm.alarmRepeat(DOW, H, M, S, AlarmCallBack);
  }
}

// -----------------------------------------   WaitForSerialConnections
void WaitForSerialConnections()
{
  while ( ! Serial ){
    // Wait for serial port to connect
  }
}

// -----------------------------------------   ReportCrash
// After a fault (bad memory access, divide by zero, ...) the Teensy 4 core
// saves the fault details in RAM that survives the automatic restart (~8 s
// later). CrashReport is true only when such a record exists -- never after a
// normal power-up or code upload. Printing it clears it.
// Pd (Box_A04) restarted itself twice on 2026-12-09, 8-12 s after a press
// started; this records where the code was when it happens again. The
// "Code was executing from address 0x..." line maps to a source line with
// addr2line on the build's .elf.
// Each line is prefixed "I,CrashReport: " so MainCode.py files it in the
// .elog instead of the .dirty file; the final "E," line sends ONE email.
class CrashReportLinePrinter : public Print {
public:
  size_t write(uint8_t c) {
    if (c == '\r') return 1;
    if (atLineStart) {
      Serial.print("I,CrashReport: ");
      atLineStart = false;
    }
    Serial.write(c);
    if (c == '\n') atLineStart = true;
    return 1;
  }
private:
  bool atLineStart = true;
};

void ReportCrash()
{
  if (CrashReport) {
    CrashReportLinePrinter crashPrinter;
    crashPrinter.print(CrashReport);
    Serial.println("E,Teensy restarted after a crash -- CrashReport lines are in the .elog");
  }
}


// -----------------------------------------   serialEvent
void serialEvent(){
  // A config read owns the serial input; see serialConfigReadActive.
  if (serialConfigReadActive) return;

  if (Serial.available()){

    char firstChar = Serial.read();

    // Syncing NTP time
    if (firstChar == 'T'){
      Serial.println("I,Setting time ...");
      long pctime;
      pctime = Serial.parseInt();
      if (pctime < minValidSyncTime) {
        // Not a real time sync (see minValidSyncTime). Keep the clock.
        Serial.print("E,Ignored invalid time-sync value ");
        Serial.print(pctime);
        Serial.println(" (clock not changed)");
        return;
      }
      setTime(pctime);
      DigitalClockDisplay();

      // Reset Teensy health report time
      timeStampTeensy = now();

      // Re-anchor the millisecond-precision epoch clock (see GetEpochNow())
      // to this sync, so ms-level timing is accurate again immediately
      // after every re-sync (see RPi-side periodic re-sync, TimeSync_Time).
      epochSecondsAtLastSync = (unsigned long)pctime;
      millisAtLastSync = millis();
    }
  }
}


// -----------------------------------------   beginSerialConfigRead
void beginSerialConfigRead(){
  // Call before sending "RequestDataFromPi,". Stops serialEvent() reading
  // serial input until endSerialConfigRead().
  serialConfigReadActive = true;
}


// -----------------------------------------   endSerialConfigRead
void endSerialConfigRead(){
  /*
  Call on every exit from a config read, after the last line was read.
  Discards config lines that are still arriving (e.g. after the read stopped
  at a bad line) so serialEvent() does not read them later as commands.
  Before this, the leftover T in "numSessOnTarget=1" was read as a time sync
  and set the clock to 1970-01-01 00:00:01.
  Discards until no byte arrives for quietMs (RPi sends a line every ~10 ms),
  never for longer than maxMs. Then lets serialEvent() read input again.
  */
  const unsigned long quietMs = 100;
  const unsigned long maxMs = 2000;
  unsigned long startMs = millis();
  unsigned long lastByteMs = millis();
  unsigned int discarded = 0;

  while ((millis() - lastByteMs) < quietMs && (millis() - startMs) < maxMs) {
    if (Serial.available()) {
      Serial.read();
      discarded++;
      lastByteMs = millis();
    }
  }

  if (discarded > 0) {
    Serial.print("I,...discarded ");
    Serial.print(discarded);
    Serial.println(" leftover config bytes");
  }

  serialConfigReadActive = false;
}


// -----------------------------------------   GetEpochNow
void GetEpochNow(unsigned long &secPart, unsigned int &msPart) {
  /*
  Computes the current epoch time as whole seconds (secPart) plus a
  millisecond remainder (msPart, 0-999), anchored to the most recent time
  sync (epochSecondsAtLastSync/millisAtLastSync, set in serialEvent()'s 'T'
  handler above). The subtraction below is unsigned-arithmetic-safe across a
  single millis() rollover (~49.7 days), same trick used elsewhere for
  millis()-based timing in this codebase.
  */
  unsigned long elapsedMs = millis() - millisAtLastSync;
  secPart = epochSecondsAtLastSync + (elapsedMs / 1000);
  msPart  = elapsedMs % 1000;
}

// -----------------------------------------   PrintEpochValue
void PrintEpochValue(Print &out, unsigned long secPart, unsigned int msPart) {
  /*
  Prints an epoch time value from GetEpochNow(). When useMsEpoch (see
  DeclareVariables.h) is true, prints "<seconds>.<milliseconds>" for
  millisecond precision. When false, prints just "<seconds>", byte-for-byte
  identical to the original now()-only format -- flip useMsEpoch to false to
  instantly revert if the new format ever causes problems downstream.
  */
  out.print(secPart);
  if (useMsEpoch) {
    out.print('.');
    if (msPart < 100) out.print('0');
    if (msPart < 10) out.print('0');
    out.print(msPart);
  }
}

// -----------------------------------------   ReportData
void ReportData(int type, int value, int sessionTime) {
  unsigned long epochSec;
  unsigned int epochMs;
  GetEpochNow(epochSec, epochMs);

  if (interruptPrints) {
    reportStr.currentSM = currentStateMachine;
    reportStr.eventType = type;
    reportStr.value = value;
    reportStr.smTime = sessionTime;
    reportStr.nowTime = epochSec;
    reportStr.nowTimeMs = epochMs;
    reportStr.currentTP = currentTrainingProtocol;
    reportStr.dIntake = dailyIntake;
    reportStr.wIntake = weeklyIntake;

    // enqueueing = true;
    reportQueue.enqueue(reportStr);
    // enqueueing = false;
  } else {
    Serial.print("K,");
    Serial.print(currentStateMachine);
    Serial.print(',');
    Serial.print(type);
    Serial.print(',');
    Serial.print(value);
    Serial.print(',');
    Serial.print(sessionTime);
    Serial.print(',');
    PrintEpochValue(Serial, epochSec, epochMs);
    Serial.print(',');
    Serial.print(currentTrainingProtocol);
    Serial.print(',');
    Serial.print(dailyIntake);
    Serial.print(',');
    Serial.print(weeklyIntake);
    Serial.println();
  }
}


// -----------------------------------------   ReportData again for some reason
void ReportData1(int type, double value, double sessionTime) {
  unsigned long epochSec;
  unsigned int epochMs;
  GetEpochNow(epochSec, epochMs);

  if (interruptPrints) {
    reportStr.currentSM = currentStateMachine;
    reportStr.eventType = type;
    reportStr.value = value;
    reportStr.smTime = sessionTime;
    reportStr.nowTime = epochSec;
    reportStr.nowTimeMs = epochMs;
    reportStr.currentTP = currentTrainingProtocol;
    reportStr.dIntake = dailyIntake;
    reportStr.wIntake = weeklyIntake;

    // enqueueing = true;
    reportQueue.enqueue(reportStr);
    // enqueueing = false;
  } else {
    Serial.print("K,");
    Serial.print(currentStateMachine);
    Serial.print(',');
    Serial.print(type);
    Serial.print(',');
    Serial.print(value);
    Serial.print(',');
    Serial.print(sessionTime);
    Serial.print(',');
    PrintEpochValue(Serial, epochSec, epochMs);
    Serial.print(',');
    Serial.print(currentTrainingProtocol);
    Serial.print(',');
    Serial.print(dailyIntake);
    Serial.print(',');
    Serial.print(weeklyIntake);
    Serial.println();
  }
}


void createAnalogFile(){
  filename = "";
  filename += String(currentStateMachine) + "-" + String(year()) + "-";
  if (month() < 10) filename += "0";
  filename += String(month()) + "-";
  if(day() < 10) filename += "0";
  filename += String(day()) + "-";
  if (hour() < 10) filename += "0";
  filename += String(hour()) + "-";
  if (minute() < 10) filename += "0";
  filename += String(minute()) + "-";
  if (second() < 10) filename += "0";
  filename += String(second());
  filename += ".an";

  if (saveSd) {
    analogSdFile.close();
    analogSdFile = SD.open(filename.c_str(), FILE_WRITE);
  } else {
    if (interruptPrints) pauseInterrupts = true;
    Serial.print("filename: ");
    Serial.println(filename);
    if (interruptPrints) pauseInterrupts = false;
  }
}


void floatPrint(float val, bool newLine) {
  int intVal = int(val);

  if (intVal == val) {
    newLine ? Serial.println(intVal) : Serial.print(intVal);
  } else {
    newLine ? Serial.println(val) : Serial.print(val);
  }
}


void analogSetup() {
	if (saveSd) {
		if (SD.begin(BUILTIN_SDCARD)){
			Serial.println("I,Inited SD card");
		} else {
			Serial.println("E,Failed to init SD card");
		}
  }

  createAnalogFile();
  Serial.print("I,Initing analog file: ");
  Serial.println(filename);
}


void writeParam(int id, float value) {
  if (interruptPrints) pauseInterrupts = true;
  Serial.print("X,");
  Serial.print(id);
  Serial.print(',');
  Serial.println(value);
  if (interruptPrints) pauseInterrupts = false;
}


void stopInterrupts() {
  // data cannot be transmitted while params are being loaded
  if (interruptPrints) pauseInterrupts = true;
}


float getParam(int id) {
  // TODO: hashtable or custom key-value pairs to remember acquired keys to prevent multiple restarts of
  //       timer interrupts on subsequent calls. or quick & dirty solution is to have another 'flag'
  //       function to be called before and after loading params

  while (Serial.available() > 0) {
    Serial.println(Serial.read());
  }

  Serial.println();
  Serial.print("Y,");
  Serial.println(id);
  String valueStr = Serial.readStringUntil('\n');
  float value = valueStr.toFloat();
  delay(5);
  return value;
}


void resumeInterrupts() {
  // restart analog and data transfer interrupts
  if (interruptPrints) pauseInterrupts = false;
}

#endif
