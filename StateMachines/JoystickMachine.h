#ifndef _JoystickMachine_h
#define _JoystickMachine_h

struct JoystickStruct {
	int pressCounter = 0;
	int rewardCounter = 0;  // Number of rewards in this state machine
} JoystickVar = {};

void JoystickMachine() {

	RunStartANDEndStateMachine(&startStateMachine);
	InitializeStateMachine(); // Initialize state machine
	createAnalogFile();

	Session_DO.on();
	
	ReportData(111, ai_threshold, millis()-stateMachineStartTime);
	ReportData1(112, BinToVolt(JoystickY.binValue)*1000, BinToVolt(origin_y)*1000);

	int delayStart = 0;
	int lickStart=0;
	int camOff=2;
	int voltageY = JoystickY.binValue;
	JoystickY.anReadAvg(32);

	while(1) {
		HouseKeeping();


		if (stateStop) {
			Session_DO.off();

			ReportData(999, JoystickVar.pressCounter, (millis()-stateMachineStartTime));
			ReportData(998, JoystickVar.rewardCounter, (millis()-stateMachineStartTime));
			lightsOff();
			EndCurrentStateMachine();
			RunStartANDEndStateMachine(&endStateMachine);
			// EndCurrentTrainingProtocol();
			return;
		}

        //Advance to next stage if maxReward reached
		if (JoystickVar.rewardCounter > maxRewardCounter) {
			Session_DO.off();

			ReportData(989, JoystickVar.pressCounter, (millis()-stateMachineStartTime));
			ReportData(988, JoystickVar.rewardCounter, (millis()-stateMachineStartTime));					
			AdvanceCurrentStage();
			EndCurrentStateMachine();
			EndCurrentTrainingProtocol();
			return;
		}

		// Run State Machine
		else {
			waitForInterrupt();
			voltageY = JoystickY.binValue;
			// Check if Joystik has been released by the Rats
			if (voltageY > ai_threshold) {
				// Reset variables before trial begins 
				camOff = 0;
				delayStart = millis();

				while ((millis() - delayStart) <= 5000) { // begin 5s timer 
					// check whether voltage goes below threshold to detect press and subsequently give reward
					waitForInterrupt();
					voltageY = JoystickY.binValue;
					if (voltageY < ai_threshold) { 
			   			GPIOOutDO.on();
						ReportData(63, 1000,(millis()-stateMachineStartTime));
						ReportData(191, voltageY, (millis() - stateMachineStartTime));			
						JoystickVar.pressCounter++;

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
								lickTime = millis();
			                    ReportData(24, 11, lickTime - stateMachineStartTime);
			                    rewDelay = random(0,maxRewDelay); // Random delay of 0-300 ms in reward delivery
			                    delayHK(rewDelay);
								GiveReward(waterPulses); // check reward pulses
								ReportData(63,1001, (millis()-stateMachineStartTime));
								
								JoystickVar.rewardCounter++;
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
						} //(whileLick loop)
						break;
					}	//if (voltageY < ai_threshold)
				}	//while(5000ms) loop
			}		//if(voltageY > ai_threshold)

			if(camOff==0){
				ReportData(63, 2000, millis()-stateMachineStartTime);
				GPIOOutDO.off();
				camOff=1;
			}
		}	//else block
	}	//while(true) loop
}

#endif
