#ifndef _JoystickNSMachine_h
#define _JoystickNSMachine_h

struct JoystickNSStruct {
	int pressCounter = 0;
	int rewardCounter = 0;  // Number of rewards in this state machine
} JoystickNSVar = {};

void JoystickNSMachine() {
	RunStartANDEndStateMachine(&startStateMachine);
	InitializeStateMachine(); // Initialize state machine
	// lightsOff();
	int delayStart = 0;
	int lickStart = 0;
	int camOff = 1;
	int voltageY = JoystickY.binValue;
	JoystickY.anReadAvg(32);

	ReportData(111, ai_threshold, millis()-stateMachineStartTime);
	ReportData1(112, BinToVolt(JoystickY.binValue)*1000, BinToVolt(origin_y)*1000);
	
	while(1) {
		HouseKeeping();
		if (stateStop) {
			ReportData(999, JoystickNSVar.pressCounter, (millis()-stateMachineStartTime));
			ReportData(998, JoystickNSVar.rewardCounter, (millis()-stateMachineStartTime));
			EndCurrentStateMachine();
			RunStartANDEndStateMachine(&endStateMachine);
			EndCurrentTrainingProtocol();
			return;
		}

		// stop JoystickNS StateMachine and advance to next stage in training protocol if maxReward have been accumulated
		if (JoystickNSVar.rewardCounter > maxRewardCounter) {
			ReportData(989, JoystickNSVar.pressCounter, (millis()-stateMachineStartTime));
			ReportData(988, JoystickNSVar.rewardCounter, (millis()-stateMachineStartTime));					
			if (currentStage[currentTrainingProtocol]<100){
				currentStage[currentTrainingProtocol]++;
			}			
			ReportData(987, currentStage[currentTrainingProtocol], (millis()-stateMachineStartTime));
			GetCurrentNonSessionStateMachine();
			EndCurrentStateMachine();
			return;
		}

		// Run State Machine
		else {
			waitForInterrupt();
			voltageY = JoystickY.binValue; 
			// Check if Joystik has been released by the Rats
			if (voltageY > ai_threshold) {             
				// Reset variables before trial begins 
				delayStart = millis();

				while ((millis() - delayStart) <= 5000) { // begin 5s timer 	
					// check whether voltage goes below threshold to detect press and subsequently give reward
					waitForInterrupt();
					voltageY = JoystickY.binValue;
					if (voltageY < ai_threshold) {
						camOff = 0; 		 
			   			GPIOOutDO.on();
						ReportData(63, 1000,(millis()-stateMachineStartTime));
						ReportData(191, voltageY, (millis() - stateMachineStartTime));			
						JoystickNSVar.pressCounter++;

						// trigger tone for 250ms, 5 kHz
						SpeakerPwdAO.on(50); 
						RedLED_DO.on();			
						delayHK(250);
						SpeakerPwdAO.off(0); 
						RedLED_DO.off();

						// deliver reward on lick
						lickStart = millis();
						while ((millis() - lickStart) <= 5000) { // 5000ms timer to Lick the tube. 
							if (LickDI.isOn()) {
								LickDI.clear();
								GiveReward(waterPulses); // check reward pulses
								JoystickNSVar.rewardCounter++;
								ReportData(24, 11, millis() - stateMachineStartTime);
                   		 		ReportData(63,1001, (millis()-stateMachineStartTime));
								// delayHK(2000);
								break;
							}

							// Give reward regardless of whether it licks at 5s after press
							if((millis() - lickStart) >= 5000)	{
								LickDI.clear();
								GiveReward(waterPulses);
								ReportData(24, 12, millis() - stateMachineStartTime);
								ReportData(63,1001, (millis()-stateMachineStartTime));
								break;	
							}
						}	//(whileLick loop)
						break;
					}	//if (voltageY < ai_threshold)
				}	//while(5000ms) loop
			}	//if(voltageY > ai_threshold)
		
			if(camOff==0){
				GPIOOutDO.off();
				camOff=1;
			}
		}	//else block
	}	//while(true) loop
}

#endif
