/*
The hardware library member function definition for Teensy code.
*/

#include "HardwareClass.h"

// -----------------------------------------   DI_HDW class member functions
// DI_HDW class constructor
DI_HDW::DI_HDW()
{
  // Initialize hardware properties
  pinTyp = DIGITAL;
  pinMod = INPUT;
  value = LOW;
}

// DI_HDW class isOn() member function
bool DI_HDW::isOn()
{
  // Return TRUE if the pin is ON
  return (value == HIGH);
}

// DI_HDW class clear() member function
void DI_HDW::clear()
{
  noInterrupts(); // Avoid any interrupts
  value = LOW;    // Reset pin value
  interrupts();   // Re-enable interrupts
}

// DI_HDW class diRead() member function
uint8_t DI_HDW::diRead()
{
  // Read pin digital value
  return digitalRead(pinNum);
}

// DI_HDW class detachInterruptHandler() member function
void DI_HDW::detachInterruptHandler()
{
  detachInterrupt(pinNum);
}

// DI_HDW class attachInterruptHandler() member function
void DI_HDW::attachInterruptHandler(OnInterruptFunc Func)
{
  attachInterrupt(pinNum, Func, interruptMode);
}

// -----------------------------------------   DO_HDW class member functions
// DO_HDW class constructor
DO_HDW::DO_HDW()
{
  // Initialize hardware properties
  pinTyp = DIGITAL;
  pinMod = OUTPUT;
  value = LOW;
}

// DO_HDW class On() member function
void DO_HDW::on()
{
  // Set pin value to high
  diWrite(pinOnValue);
  value = digitalRead(pinNum);

  // Report pin value considering the invert status
  if (pinInvertStatus){
    ReportData(pinNum, invertPin(value), (millis()-stateMachineStartTime));
  }
  else if (! pinInvertStatus){
    ReportData(pinNum, value, (millis()-stateMachineStartTime));
  }

  // Check if imposed value and read value are the same
  if (value != pinOnValue)
  {
    Serial.print("E,Different write and read DO values in on() , pin and now() are: ");
    Serial.print(pinName);
    Serial.print(',');
    Serial.println(now());
  }
}

// DO_HDW class Off() member function
void DO_HDW::off()
{
  // Set pin value to low
  diWrite(pinOffValue);
  value = digitalRead(pinNum);

  // Report pin value considering the invert status
  if (pinInvertStatus){
    ReportData(pinNum, invertPin(value), (millis()-stateMachineStartTime));
  }
  else if (! pinInvertStatus){
    ReportData(pinNum, value, (millis()-stateMachineStartTime));
  }

  // Check if imposed value and read value are the same
  if (value != pinOffValue)
  {
    Serial.print("E,Different write and read DO values in off() , pin and now() are: ");
    Serial.print(pinName);
    Serial.print(',');
    Serial.println(now());
  }
}

// DO_HDW class isOn() member function
bool DO_HDW::isOn()
{
  // Return TRUE if the pin is ON
  return (digitalRead(pinNum) == pinOnValue);
}

// DO_HDW class diWrite() member function
void DO_HDW::diWrite(uint8_t val)
{
  // Read pin digital value
  digitalWrite(pinNum, val);
}

// -----------------------------------------   AI_HDW class member functions
// AI_HDW class constructor
AI_HDW::AI_HDW()
{
  // Initialize hardware properties
  pinTyp = ANALOG;
  pinMod = INPUT;

  // thresh = -1;
  // direction = -1;

  // Set noise (voltage and binary values) to 0 (will be overwritten by user)
  noise = 0.0;
  binNoise = 0;

  // Activate saving trigger
  analogSavingActivated = false;
  analogSavingTriggered = false;

  // Reset number of analog rising and falling triggers
  numAnalogTriggers = 0;

  // Reset analog saving flags (these flags are used for loop control logics)
  anSavingFlagON = 0;
  anSavingFlagOFF = 0;

  // added on 19/12/2025 by AM
  rawValue = 0;
  avgValue = 0;
  useAveraging = false;

  avgIndex = 0;
  avgSum = 0;
  for (int i = 0; i < interruptCycles; i++) {
    avgBuffer[i] = 0;
  }

}

// Add getValue() implementation
int AI_HDW::getValue()
{
    if (useAveraging) {
        return avgValue;
    } else {
        return rawValue;
    }
}

// AI_HDW class GPIOTrigger() member function
void AI_HDW::GPIOTrigger(uint8_t GPIOP, uint8_t GPIOValue, uint8_t dir, double val)
{
  GPIOPin = GPIOP;

  // First disable GPIO trigger(s) if they have a same GPIOValue
  for (int i = 0 ; i<numAnalogTriggers; i++){
    if ( analogTrigger[i].GPIOValue == GPIOValue )
    analogTrigger[i].GPIOStatus = false;
  }

  // Search for the trigger with the same value and direction
  for (int i = 0 ; i<numAnalogTriggers; i++){
    if ( (analogTrigger[i].value == val) && (analogTrigger[i].direction == dir) )
    {
      analogTrigger[i].GPIOStatus = true;
      analogTrigger[i].GPIOValue = GPIOValue;
      return;
    }
  }
}

// AI_HDW class isOn() member function
bool AI_HDW::isOn(uint8_t dir, double val)
{
  // Seatch for direction and value, and return TRUE if it is triggered
  bool bool_temp = false;
  for (int i = 0 ; i<numAnalogTriggers; i++){
    if (analogTrigger[i].direction == dir){
      if (analogTrigger[i].value == val)
      {
        bool_temp = analogTrigger[i].triggered;
        break;  // goto return bool_temp
      }
    }
  }
  return bool_temp;
}

// AI_HDW class isSaving() member function
bool AI_HDW::isSaving()
{
  // Return TRUE if the saving flag is activated for the pin
  return analogSavingActivated;
}

// AI_HDW class clear() member function
void AI_HDW::clear(uint8_t dir, double val)
{
  // Search in analog triggers to find the right value and direction
  for (int i = 0 ; i<numAnalogTriggers; i++){
    if (analogTrigger[i].direction == dir){
      if (analogTrigger[i].value == val)
      {
        noInterrupts(); // Avoid any interrupts
        analogTrigger[i].triggered = false;
        interrupts();   // Re-enable interrupts
        break;
      }
    }
  }
}

// AI_HDW class enTrigger() member function
void AI_HDW::enTrigger(uint8_t dir, double val, uint8_t saveFlag)
{
  // First check if the trigger value and direction is already added
  for (int i = 0 ; i<numAnalogTriggers; i++){
    if ( (analogTrigger[i].value == val) && (analogTrigger[i].direction == dir) )
    {
      if (! analogTrigger[i].activated)
      {
        analogTrigger[i].activated = true;
        totalNumEnabledTriggers = min(++totalNumEnabledTriggers, maxNumAnalogRisingFallingTriggers);
      }
      // Activate saving trigger ONLY if asked
      if (saveFlag == saveY)
      {
        analogSavingActivated = true;
        analogSavingDirection = dir;
        analogSavingValue = val;
        analogSavingBinValue = VoltToBin(val);
      }
      return;  // it is already added, return
    }
  }

  // Limit number of analog triggers per channel
  if (numAnalogTriggers >= maxNumAnalogTriggers)
  {
    return;  // do not add more than maxNumAnalogTriggers
  }

  // If the trigger does not exist, add it
  analogTrigger[numAnalogTriggers].direction = dir;
  analogTrigger[numAnalogTriggers].value = val;
  analogTrigger[numAnalogTriggers].binValue = VoltToBin(val);
  analogTrigger[numAnalogTriggers].triggered = false;
  analogTrigger[numAnalogTriggers].activated = true;
  analogTrigger[numAnalogTriggers].anFlag = 0;
  analogTrigger[numAnalogTriggers].GPIOStatus = false;
  numAnalogTriggers++;

  // Update total number of enabled triggers
  totalNumEnabledTriggers = min(++totalNumEnabledTriggers, maxNumAnalogRisingFallingTriggers);

  // Activate saving trigger ONLY if asked
  if (saveFlag == saveY)
  {
    analogSavingActivated = true;
    analogSavingDirection = dir;
    analogSavingValue = val;
    analogSavingBinValue = VoltToBin(val);
  }
}

// AI_HDW class dsTrigger() member function
void AI_HDW::dsTrigger(uint8_t dir, double val)
{
  // Search for the trigger with the same value and direction
  for (int i = 0 ; i<numAnalogTriggers; i++){
    if ( (analogTrigger[i].value == val) && (analogTrigger[i].direction == dir) )
    {
      // Only deactivate if it is already activated
      if (analogTrigger[i].activated)
      {
        analogTrigger[i].activated = false;

        // Update total number of enabled triggers
        totalNumEnabledTriggers = max(0,--totalNumEnabledTriggers);
      }

      // Disable saving if it is attached to this trigger
      if ( analogSavingActivated && (analogTrigger[i].value == analogSavingValue) && (analogTrigger[i].direction == analogSavingDirection) )
      {
        analogSavingActivated = false;
      }
      return; // Do not search all triggers, it is already found
    }
  }
}

// AI_HDW class triggerTimes() member function
unsigned long AI_HDW::triggerTimes(uint8_t indx, uint8_t dir, double val)
{
  unsigned long res = 0;
  if (indx > 2 )
  {
    Serial.print("E,Analog trigger event times is called out of bound.");
  }
  else
  {
    // Find analog trigger first
    for (int i = 0 ; i<numAnalogTriggers; i++){
      if ( (analogTrigger[i].value == val) && (analogTrigger[i].direction == dir) )
      {
        res = analogTrigger[i].eventTimes[indx];
      }
    }
  }

  return res;
}

// AI_HDW class enAllTriggers() member function
void AI_HDW::enAllTriggers()
{
  // Enable all triggers for this hardware
  for (int i = 0; i<numAnalogTriggers; i++){
    if (! analogTrigger[i].activated){
      analogTrigger[i].activated = true;

      // Update total number of enabled triggers
      totalNumEnabledTriggers = min(++totalNumEnabledTriggers, maxNumAnalogRisingFallingTriggers);
    }
  }
}

// AI_HDW class dsAllTriggers() member function
void AI_HDW::dsAllTriggers()
{
  // Disable all triggers for this hardware
  for (int i = 0; i<numAnalogTriggers; i++){
    if (analogTrigger[i].activated){
      analogTrigger[i].activated = false;

      // Update total number of enabled triggers
      totalNumEnabledTriggers = max(0, --totalNumEnabledTriggers);
    }
  }
  // Disable saving as well
  analogSavingActivated = false;
}

// AI_HDW class attachInterruptHandler() member function
void AI_HDW::attachInterruptHandler()
{
  if ( ! analogIntervalTimerActivated)
  {
    analogIntervalTimerActivated = true;
    // toDoTimer[0].begin(analogInterruptHandler, analogSamplingTimePeriod);
    NVIC_SET_PRIORITY(IRQ_GPT1, 50);
    analogInterruptTimer.begin(analogInterruptHandler, analogSamplingTimePeriod);
  }
}

// AI_HDW class detachInterruptHandler() member function
void AI_HDW::detachInterruptHandler()
{
  analogIntervalTimerActivated = false;
  // toDoTimer[0].end();
  analogInterruptTimer.end();
}

// AI_HDW class anRead() member function
int AI_HDW::anRead()
{
  // Read analog value of the pin
  return (analogRead(pinNum));
}

// AI_HDW class anReadAvg() member function
void AI_HDW::anReadAvg(unsigned int num)
{
  // Sets analog read average
  analogReadAveraging(num);
}

// -----------------------------------------   RepeatRegularly() for AI_HDW
void analogInterruptHandler() {

  // ------------------------------------------------------------------
  // Guard against ISR re-entry while previous interrupt is still active
  // IMPORTANT:
  //  - Never print from this guard
  //  - Never return after transmitting=true without clearing it
  // ------------------------------------------------------------------
  if (transmitting) {
    digitalWriteFast(13, HIGH);   // debug indicator only
    return;                       // safe: transmitting not yet set
  }

  transmitting = true;            // lock ISR execution

  int val;
  int timestamp = millis() - stateMachineStartTime; 

  // ------------------------------------------------------------------
  // Optional pause of interrupts (e.g., during reconfiguration)
  // Must jump to ISR_EXIT to ensure transmitting is cleared
  // ------------------------------------------------------------------
  if (pauseInterrupts) goto ISR_EXIT;

  // Toggle interrupt flag so foreground code can detect new data
  interruptFlag = !interruptFlag;

  // ------------------------------------------------------------------
  // SD-card periodic flush logic
  // ------------------------------------------------------------------
  if (sdTicks == FLUSH_SD_AFTER_TICKS) {
    analogSdFile.flush();
    sdTicks = 0;
  }

  if (saveSd) sdTicks++;

  // ------------------------------------------------------------------
  // Start of analog data line ("A,<timestamp>,...")
  // ------------------------------------------------------------------
  if (saveAnalogData) {
    (!saveSd) ? Serial.print("A,") : analogSdFile.print("A,");
    (!saveSd) ? Serial.print(timestamp) : analogSdFile.print(timestamp);
    (!saveSd) ? Serial.print(",") : analogSdFile.print(",");
  }

  // ------------------------------------------------------------------
  // Loop over all analog hardware inputs
  // ------------------------------------------------------------------
  for (int i = 0; i < numAnalogInputHDW; i++) {

    // ----------------------------------------------------------------
    //////////// added on 19/12/2025 by AM
    // Use to average the readings over interruptCycles
    // binValue will return averaged or raw value depending on setting
    // ----------------------------------------------------------------
    AI_HDW *ai = analogInHDW[i];

    // Single ADC read per interrupt (temporal averaging happens below)
    ai->rawValue = ai->anRead();

    // --- temporal averaging across interrupt cycles ---
    // This averages low-frequency joystick/mechanical noise,
    // not just ADC quantization noise
    ai->avgSum -= ai->avgBuffer[ai->avgIndex];
    ai->avgBuffer[ai->avgIndex] = ai->rawValue;
    ai->avgSum += ai->rawValue;

    ai->avgIndex++;
    if (ai->avgIndex >= ai->interruptCycles) {
      ai->avgIndex = 0;
    }

    ai->avgValue = ai->avgSum / ai->interruptCycles;

    // Preserve old behavior by default:
    //  - raw value for most inputs
    //  - averaged value for joystick channels
    val = ai->getValue();
    ai->binValue = val;
    ////////////

    // --------------------------------------------------
    // added on 19/05/2026 by AM
    // Shared joystick trajectory history buffer
    // IMPORTANT:
    // Save synchronized X/Y samples once per ISR
    // Assumes: analogInHDW[0] = JoystickX and analogInHDW[1] = JoystickY
    // --------------------------------------------------
    if (i == numAnalogInputHDW - 1)
    {
      trajBufferX[trajHead] = analogInHDW[0]->binValue;
      trajBufferY[trajHead] = analogInHDW[1]->binValue;

      trajTimeBuffer[trajHead] = timestamp;

      trajHead++;

      if (trajHead >= TRAJ_BUFFER_SIZE)
      {
          trajHead = 0;
      }
    }

    // ----------------------------------------------------------------
    // Write analog value to Serial or SD
    // ----------------------------------------------------------------
    if (saveAnalogData) {
      (!saveSd) ? Serial.print(val) : analogSdFile.print(val);
      (!saveSd) ? Serial.print(",") : analogSdFile.print(",");
    }

    // ----------------------------------------------------------------
    // Falling threshold crossed
    // ----------------------------------------------------------------
    if (analogInHDW[i]->direction == 1 && val < analogInHDW[i]->thresh) {
      if (threshCrossed == 0) {
        y_thresh_idx = trajHead;
        if (saveAnalogData) {
          if (interruptPrints)
            ReportData(99, whoTriggeredSaving, timestamp);
          (!saveSd) ? Serial.println("\nV,") : analogSdFile.println("\nV,");
        }
        threshCrossed = 1;
      }

      postBufferFlag = 1;
      postBufferTicks = 0;
    }

    // ----------------------------------------------------------------
    // Rising threshold crossed
    // ----------------------------------------------------------------
    if (analogInHDW[i]->direction == 0 && val > analogInHDW[i]->thresh) {
      if (threshCrossed == 0) {
        y_thresh_idx = trajHead;
        if (saveAnalogData) {
          if (interruptPrints)
            ReportData(99, whoTriggeredSaving, timestamp);
          (!saveSd) ? Serial.println("\nV,") : analogSdFile.println("\nV,");
        }
        threshCrossed = 1;
      }

      postBufferFlag = 1;
      postBufferTicks = 0;
    }
  }

  // ------------------------------------------------------------------
  // End of analog data line
  // ------------------------------------------------------------------
  if (saveAnalogData) {
    (!saveSd) ? Serial.println() : analogSdFile.println();
  }

  // ------------------------------------------------------------------
  // Post-buffer handling after threshold crossing
  // ------------------------------------------------------------------
  if (postBufferFlag) {
    postBufferTicks++;

    if (postBufferTicks == afterBuffer) {
      if (saveAnalogData) {
        if (saveSd) analogSdFile.flush();
        if (interruptPrints) ReportData(98, whoTriggeredSaving, timestamp);
        (!saveSd) ? Serial.println("W,") : analogSdFile.println("W,");
      }
      postBufferFlag = 0;
      postBufferTicks = 0;
      threshCrossed = 0;
    }
  }

  // ------------------------------------------------------------------
  // Send report queue (protected by transmitting flag)
  // ------------------------------------------------------------------
  if (interruptPrints) {
    while (!reportQueue.isEmpty()) {
      reportPrintStr = reportQueue.dequeue();

      Serial.print("K,");
      Serial.print(reportStr.currentSM);
      Serial.print(',');
      Serial.print(reportPrintStr.eventType);
      Serial.print(',');
      Serial.print(reportPrintStr.value);
      Serial.print(',');
      Serial.print(reportPrintStr.smTime);
      Serial.print(',');
      PrintEpochValue(Serial, reportPrintStr.nowTime, reportPrintStr.nowTimeMs);
      Serial.print(',');
      Serial.print(reportPrintStr.currentTP);
      Serial.print(',');
      Serial.print(reportPrintStr.dIntake);
      Serial.print(',');
      Serial.print(reportPrintStr.wIntake);
      Serial.println();
    }
  }

  // ------------------------------------------------------------------
  // Single, guaranteed cleanup point for ISR
  // ------------------------------------------------------------------
  ISR_EXIT:
    transmitting = false;
}


// -----------------------------------------   AO_HDW class member functions
// AO_HDW class constructor
AO_HDW::AO_HDW()
{
  // Initialize hardware properties
  pinTyp = ANALOG;
  pinMod = OUTPUT;
}

// AO_HDW class On(int) member function
void AO_HDW::on(int p)
{
  // Set pin value to HIGH and write percentage of analog hardware resolution
  value = HIGH;
  ReportData(pinNum, value, (millis()-stateMachineStartTime));
  anWrite(round((double)p/100*pow(2,analogHDWWriteResolution)));
}

// AO_HDW class Off(int) member function
void AO_HDW::off(int p)
{
  // Set pin value to LOW and write the analog value based on the percentage
  value = LOW;
  ReportData(pinNum, value, (millis()-stateMachineStartTime));
  anWrite(round((double)p/100*pow(2,analogHDWWriteResolution)));
}

// AO_HDW class isOn() member function
bool AO_HDW::isOn()
{
  // Return TRUE if the pin value is HIGH
  return (value == HIGH);
}

// AO_HDW class clear() member function
void AO_HDW::clear()
{
  noInterrupts(); // Avoid any interrupts
  value = LOW;
  interrupts();   // Re-enable interrupts
}

// AO_HDW class anWrite(int) member function
void AO_HDW::anWrite(int val)
{
  // Write the analog binary value (based on analog write resolution) to the pin
  analogWrite(pinNum, val);
}

// AO_HDW class anWriteRes(uint32_t) member function
uint32_t AO_HDW::anWriteRes(uint32_t bits)
{
  // Change analog write resolution
  return analogWriteRes(bits); // returns prior_resolution
}

// AO_HDW class anWriteFrq(float) member function
void AO_HDW::anWriteFrq(float frequency)
{
  // Change analog write frequency [e.g., SpeakerPwdAO]
  analogWriteFrequency(pinNum, frequency);
}

// -------------------------------------- ClearDigitalInputValues
void ClearDigitalInputValues(){
  for (int i = 0; i<numDigitalInputHDW; i++){
    digitalInHDW[i]->clear();
  }
};

// -------------------------------------- ClearAnalogTriggers
void ClearAnalogTriggers(){
  for (int i = 0; i<numAnalogInputHDW; i++){
    for (int j = 0; j< (analogInHDW[i]->numAnalogTriggers); j++){
      analogInHDW[i]->clear(analogInHDW[i]->analogTrigger[j].direction, analogInHDW[i]->analogTrigger[j].value);
    }
  }
};