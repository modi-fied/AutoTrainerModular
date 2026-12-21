/*
  Set initial alarms.
*/

#ifndef _SetInitialAlarms_h
#define _SetInitialAlarms_h

void SetInitialAlarms(){
  // House Lights on and off timings
  SetDailyAlarms(7,  0,  0, Utility, -1, HouseLightsOn,  DoNothing, DoNothing);
  SetDailyAlarms(17, 0,  0, Utility, -1, HouseLightsOff, DoNothing, DoNothing);

  // Training Sessions timings
  SetDailyAlarms(9, 0, 0, Training, 0, BlinkLightsToneWater, HouseLightsOn, DoNothing);
  SetDailyAlarms(9, 30, 0, Disable, -1, DoNothing, DoNothing, DoNothing);

  SetDailyAlarms(13, 0, 0, Training, 0, BlinkLightsToneWater, HouseLightsOn, DoNothing);
  SetDailyAlarms(13, 30, 0, Disable, -1, DoNothing, DoNothing, DoNothing);

  SetDailyAlarms(17, 1, 0, Training, 0, BlinkLightsToneWater, HouseLightsOff, DoNothing);
  SetDailyAlarms(17, 31, 0, Disable, -1, DoNothing, DoNothing, DoNothing);

  SetDailyAlarms(21, 0, 0, Training, 0, BlinkLightsToneWater, HouseLightsOff, DoNothing);
  SetDailyAlarms(21, 30, 0, Disable, -1, DoNothing, DoNothing, DoNothing);

  SetDailyAlarms(1, 0, 0, Training, 0, BlinkLightsToneWater, HouseLightsOff, DoNothing);
  SetDailyAlarms(1, 30, 0, Disable, -1, DoNothing, DoNothing, DoNothing);

  SetDailyAlarms(5, 0, 0, Training, 0, BlinkLightsToneWater, HouseLightsOff, DoNothing);
  SetDailyAlarms(5, 30, 0, Disable, -1, DoNothing, DoNothing, DoNothing);

  // Daily Free Water session
  SetDailyAlarms(21, 31, 0, Special, -1, HouseLightsOnToneWater, HouseLightsOff, DailyWater);
  SetDailyAlarms(22, 0, 0, Disable, -1, DoNothing, DoNothing, DoNothing);

  // Weekly Free water session
  SetWeeklyAlarms(dowSaturday, 22, 1, 0, Special, -1, HouseLightsOnToneWater, HouseLightsOff, WeeklyWater);
  SetWeeklyAlarms(dowSaturday, 22, 59, 0, Disable, -1, DoNothing, DoNothing, DoNothing);

}

#endif