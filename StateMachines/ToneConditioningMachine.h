#ifndef _ToneConditioningMachine_h
#define _ToneConditioningMachine_h

// State machine variable
struct ToneConditioningStruct {
  int toneCounter = 0;             // Number of tones in this state machine
  int rewardCounter = 0;           // Number of rewards in this state machine
} ToneConditioningVar = {};

// -----------------------------------------   ToneConditioningMachine
void ToneConditioningMachine(){
    RunStartANDEndStateMachine(&startStateMachine);
    InitializeStateMachine();   // Initialize state machine (entryTime, stateMachineStartTime ...)

	Session_DO.on();
    
    int delayStart = 0;               // Used in timers inside state machines [ms]
    // int camOff = 2;
    GPIOOutDO.off();
    int unsigned randomTimeout = 0;   // Unsigned random number for random timer
    int voltageY = JoystickY.binValue;
    JoystickY.anReadAvg(32);

    ReportData(111, ai_threshold, millis()-stateMachineStartTime);
    ReportData1(112, BinToVolt(JoystickY.binValue)*1000, BinToVolt(origin_y)*1000);

    // Loop forever until stateStop = 1
    while (1){
    	HouseKeeping();
    	if(stateStop){
    		Session_DO.off();	
            ReportData(999, ToneConditioningVar.toneCounter, (millis()-stateMachineStartTime));
            ReportData(998, ToneConditioningVar.rewardCounter, (millis()-stateMachineStartTime));
            lightsOff();
            EndCurrentStateMachine();
            RunStartANDEndStateMachine(&endStateMachine);
            // EndCurrentTrainingProtocol();
            return;  
        }

        //Advance to next stage if maxReward reached
        if (ToneConditioningVar.rewardCounter> maxRewardCounter){ 
            Session_DO.off();
            ReportData(989, ToneConditioningVar.toneCounter, (millis()-stateMachineStartTime));
            ReportData(988, ToneConditioningVar.rewardCounter, (millis()-stateMachineStartTime));
            AdvanceCurrentStage();
            EndCurrentStateMachine();      
            return;  
        }

        // Run state machine
        else{      
            randomTimeout=random(10000,30000); // Random intertrial delay of 10-30 seconds added to current time
            delayStart=millis();
            while ((millis()-delayStart) <= randomTimeout){ // Cycle unless time expires
            	waitForInterrupt();
            	voltageY = JoystickY.binValue;
            	if (voltageY < ai_threshold) {
            	  ReportData(63, 1000,(millis()-stateMachineStartTime));
            	  ReportData(191, voltageY, millis()-stateMachineStartTime);
            	  break; // Exits the while "millis-delayStart" loop
        	    }
            }
            SpeakerPwdAO.on(50); 
            RedLED_DO.on();
            ToneConditioningVar.toneCounter++;
            LickDI.clear();
            delayStart=millis();
            while ((millis()-delayStart) <= 5000){ // Set a new timer 5 seconds
                if (LickDI.isOn()){
                    SpeakerPwdAO.off(0);
                    RedLED_DO.off(); 
                    LickDI.clear();
                    lickTime = millis();
                    ReportData(24, 11, lickTime - stateMachineStartTime);
                    rewDelay = random(0,maxRewDelay); // Random delay of 0-300 ms in reward delivery
                    delayHK(rewDelay);
                    GiveReward(waterPulses);
                    ReportData(63,1001, (millis()-stateMachineStartTime));
                    ToneConditioningVar.rewardCounter++;
                    break;
                }
                //Give reward if 5000 ms have passed without lick
                if((millis()-delayStart) >= 5000){
                    SpeakerPwdAO.off(0); 
                    RedLED_DO.off();
                    ReportData(24, 12, millis() - stateMachineStartTime);
                    GiveReward(waterPulses);
                    ReportData(63,1001, (millis()-stateMachineStartTime));
                    break; // Goto while(1)
                }	 
            }   //While millis-delayStart
        }   //else block	
    }   //While(1)
}

#endif
