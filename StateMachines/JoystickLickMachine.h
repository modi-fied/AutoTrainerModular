#ifndef _JoystickLickMachine_h
#define _JoystickLickMachine_h

struct JoystickLickStruct {
	int rewardCounter = 0;  // Number of rewards in this state machine
    int pressCounter = 0;	
} JoystickLickVar = {};

void JoystickLickMachine() {
	RunStartANDEndStateMachine(&startStateMachine);
	InitializeStateMachine(); // Initialize state machine
	createAnalogFile();

	Session_DO.on();
	delay(1000);
	Session_DO.off();
	
	int camOff = 2;
	int delayStart = 0;
	int voltageY = JoystickY.binValue;
	JoystickY.anReadAvg(32);
	
	ReportData(111, ai_threshold, millis()-stateMachineStartTime);
	ReportData1(112, BinToVolt(JoystickY.binValue)*1000, BinToVolt(origin_y)*1000);

	while(1) {
		HouseKeeping();
		if (stateStop) {
			Session_DO.on();
			delay(1000);
			Session_DO.off();

			ReportData(999, JoystickLickVar.pressCounter, (millis()-stateMachineStartTime));
			ReportData(998, JoystickLickVar.rewardCounter, (millis()-stateMachineStartTime));
			lightsOff();
			EndCurrentStateMachine();
			RunStartANDEndStateMachine(&endStateMachine);
			// EndCurrentTrainingProtocol();
			return;
		}

        //Advance to next stage if maxReward reached
		if (JoystickLickVar.rewardCounter > maxRewardCounter) {
			Session_DO.on();
			delay(1000);
			Session_DO.off();


			ReportData(989, JoystickLickVar.pressCounter, (millis() - stateMachineStartTime));
			ReportData(988, JoystickLickVar.rewardCounter, (millis() - stateMachineStartTime));
			AdvanceCurrentStage();
			EndCurrentStateMachine();									
			return;
		}

		// Run State Machine
		else {
			waitForInterrupt();
			voltageY = JoystickY.binValue;
			// Check if Joystik has been released by the Rats
			if (voltageY > ai_threshold) {
				delayStart = millis(); 

				while (millis()-delayStart <= 5000) { // begin 5s timer 
					// check whether voltage goes below threshold to detect press and subsequently give reward
					waitForInterrupt();
					voltageY = JoystickY.binValue;
					if (voltageY < ai_threshold) { 
			   			GPIOOutDO.on();
			   			camOff=0;
						ReportData(63, 1000,(millis()-stateMachineStartTime));
						ReportData(191, voltageY, (millis() - stateMachineStartTime));			
						JoystickLickVar.pressCounter++;
						
						if (ToneRewardLick(1, 1)){
							JoystickLickVar.rewardCounter++;
						}
						ReportData(63,1001, (millis()-stateMachineStartTime));
					}
				}
			}	//if (voltageY > ai_threshold) block
			
			if(camOff==0){
				ReportData(63, 2000, millis()-stateMachineStartTime);
				GPIOOutDO.off();
				camOff=1;
			}

		}	//else block
	}	//while(true) loop
}

#endif
