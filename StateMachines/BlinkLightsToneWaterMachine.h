#ifndef _BlinkLightsToneWaterMachine_h
#define _BlinkLightsToneWaterMachine_h

// Delay between origin-calibration retries. See README.md Tag 009 /
// CHANGELOG.md (2026-09-15).
int originCalibRetryDelayMs = 2000;

// -----------------------------------------   BlinkLightsToneWaterMachine
void BlinkLightsToneWaterMachine(){
  InitializeStateMachine();

  /*
    Measure and calibrate the origin
  */
  ReportData(104, origin_x, origin_y);
  int numCalibRuns = 0;
  int prev_origin_y = origin_y;
  int prev_origin_x = origin_x;

  while(numCalibRuns <= 10){
    if (numCalibRuns == 10){
        // Origin calibration failed all 10 retries. Report only (code 105) --
        // no longer an immediate "E," email (that fired on every rat-sitting-
        // on-the-joystick false positive); MainCode.py tallies this against
        // successes (code 107 below) into the once-daily digest instead. See
        // README.md Tag 009 / CHANGELOG.md (2026-09-15).
        ReportData(105, origin_x, origin_y);
        Serial.println("I,...Origin could not be updated before the start of SM (tallied for the daily digest email)");
        break;
    }

    // obtain newOrigin (origin_y and stdev_y) and update origin by calibOrigin func
    CalibrationResults newOrigin = calibOrigin();

    // update origin values and parameters if the new origin_y is not too far away from previous origin and SD is low,
    // otherwise may imply rat disturbing the joystick during calibOrigin
    // comment the lines if you don't want to update the values
    if ((fabs(newOrigin.medianX -  prev_origin_x) < VoltToBin(0.030)) \
        && (fabs(newOrigin.medianY -  prev_origin_y) < VoltToBin(0.030)) \
        && (newOrigin.standardDeviationX < VoltToBin(0.010)) \
        && (newOrigin.standardDeviationY < VoltToBin(0.010))) {
        // Change the global variables origin_x and origin_y
        // comment the lines if you don't want to update the values
        // origin_x = newOrigin.medianX;
        // origin_y = newOrigin.medianY;
        // lever_max_bits = origin_y - min_y;     // Maximum possible distance of lever in bits
        // ai_threshold = origin_y - 0.15 * lever_max_bits;   //ai_threshold is 20% of max possible distance
        // Calibration succeeded -- tallied against failures (code 105 above)
        // for the daily digest. See README.md Tag 009 / CHANGELOG.md (2026-09-15).
        ReportData(107, origin_x, origin_y);
        break;
    }
    else {
      // if the conditions are not met
      numCalibRuns++;
      // ReportData(106, newOrigin.medianX, newOrigin.medianY);
    }
    delayHK(originCalibRetryDelayMs);
  }

  GiveReward(waterPulses);

  for(int i=0; i<5; i++){
    HouseRedDO.on();     // House lights on
    HouseGreenDO.on();
    HouseBlueDO.on();
    SpeakerPwdAO.on(50); 
    RedLED_DO.on();    // Tone on
    delayHK(250);
    SpeakerPwdAO.off(0); 
    RedLED_DO.off();    // Tone off
    delayHK(1000);
    HouseRedDO.off();    // House lights off
    HouseGreenDO.off();
    HouseBlueDO.off();
    delayHK(1000);
  }

  HouseRedDO.on();       // House lights on
  HouseGreenDO.on();
  HouseBlueDO.on();
  CamLeftDO.on();        // Side camera lights on
  CamRightDO.on();
  IRLightDO.on();


  EndCurrentStateMachine();
}

#endif
