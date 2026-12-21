#ifndef _WeeklyWaterMachine_h
#define _WeeklyWaterMachine_h


// State machine variable
struct WeeklyWaterStruct {
  int toneCounter = 0;             // Number of tones in this state machine
  int rewardCounter = 0;           // Number of rewards in this state machine
} WeeklyWaterStruct = {};

// -----------------------------------------   WeeklyWaterMachine
void WeeklyWaterMachine(){
    RunStartANDEndStateMachine(&startStateMachine);
    InitializeStateMachine();

    Session_DO.on();
    analogSetup();
    saveAnalogData = true;

    int randomDelay = 0; 
    int delayStart = 0;
    double randomNum1;
    int numPulses = waterPulses;
    WeeklyWaterStruct = {0, 0};

    while(1) { 
        HouseKeeping(); 
        if (stateStop) {
            Session_DO.off();
            saveAnalogData = false;
            Serial.print("D,"); Serial.println(weeklyIntake);
            // ReportData(123456, weeklyIntake, WeeklyWaterStruct.rewardCounter);
            ReportData(999, weeklyIntake, (millis()-stateMachineStartTime));
            ReportData(998, weeklyQuota, (millis()-stateMachineStartTime));
            ReportData(997, WeeklyWaterStruct.rewardCounter, (millis()-stateMachineStartTime));
            ReportData(996, WeeklyWaterStruct.toneCounter, (millis()-stateMachineStartTime));	
            weeklyIntake = 0; // Reset daily water
            EndCurrentStateMachine();
            RunStartANDEndStateMachine(&endStateMachine);
            EndCurrentTrainingProtocol();
            lightsOn();
            return;
        }

        else { 
            if (weeklyIntake >= weeklyQuota) {
                Session_DO.off();
                saveAnalogData = false;
                Serial.print("D,"); Serial.println(weeklyIntake);
                // ReportData(123456, weeklyIntake, WeeklyWaterStruct.rewardCounter);
                ReportData(989, weeklyIntake, (millis()-stateMachineStartTime));
                ReportData(988, weeklyQuota, (millis()-stateMachineStartTime));
                weeklyIntake = 0; // Reset daily water
                GetUpcomingNonSessionStateMachine();
                EndCurrentStateMachine();
                RunStartANDEndStateMachine(&endStateMachine);
                EndCurrentTrainingProtocol();
                // lightsOn();
                return; 
            }
            else { 
                randomDelay = random(1000, 10000); // Random intertrial delay of 1-10 seconds added to current time
                delayHK(randomDelay);
                
                randomNum1 = ((double)rand() / (double)(RAND_MAX));
                if (randomNum1 <= 0.10)  { 
                    delayHK(250);
                    ReportData(233, 0, millis()-stateMachineStartTime);
                }
                else {
                    SpeakerPwdAO.on(50); 
                    RedLED_DO.on();  // Tone on
                    delayHK(250);
                    SpeakerPwdAO.off(0); 
                    RedLED_DO.off();  // Tone off
                    ReportData(233, 1, millis()-stateMachineStartTime);
                }
                
                WeeklyWaterStruct.toneCounter++;
                LickDI.clear();
                
                delayStart = millis();

                numPulses = get_rand_num_pulses();

                while ((millis() - delayStart) <= 5000){
                  if(LickDI.isOn()){
                    LickDI.clear();
                    rewDelay = random(0,maxRewDelay); // Random delay of 0-300 ms in reward delivery
                    delayHK(rewDelay);
                    GiveReward(numPulses);  //On an average, each cycle takes 5-7 seconds, i.e., ~10 cycles per min. => 5*10 = 50 pulses per min.
                                    //Thus, we can give 3000 pulses in 60 min, which is 40% of weeklyQuota
                    WeeklyWaterStruct.rewardCounter++;
                    break; // Goto while(1)
                  }
                }
            }   //2nd else block
        }   //1st else block
    }   //while(1) loop
}

#endif
