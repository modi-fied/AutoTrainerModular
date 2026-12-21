#ifndef _TwoThirdPressMachine_h
#define _TwoThirdPressMachine_h

#include <math.h>
#include <algorithm>
using namespace std;

/*
Press detection, bottom detection, and angle computation now use the exact
same trajectory-buffer algorithm as AnglePressMachine.h (findTrueStartIdx()/
traverseTrajectory() in SpecificFunctions.h), replacing this file's older
running-average-speed algorithm. See README.md Tag 011 / CHANGELOG.md
(2026-09-15). Differences from AnglePressMachine.h, by design:
1. Good-angle criterion is a STATIC -25 to +25 degree window (report_goodAngle()
   in SpecificFunctions.h, shared with every state machine that checks angle),
   not AnglePress's per-session adaptive AnglePressVar.upper/lower.
2. dist_thresh_mm uses this file's own twoThirdDistFactor, not AnglePress's
   shared (BoxParams.h) dist_factor -- this is a training-stage constant
   (how deep a press counts for THIS stage), not a per-animal calibration value.
3. Stage-progression (checkTwoThirdPressRewardCounter -> AdvanceCurrentStage())
   is unchanged from before -- still gated on goodDistanceCounter/pressCounter
   only, not on the new angle criterion.
Everything else -- reward/miniClamp logic, ReportData codes -- matches
AnglePressMachine.h's equivalents.
*/

// Training-stage-specific press-depth requirement (kept local to this file,
// not in BoxParams.h -- this is a fixed property of the TwoThirdPress stage,
// not something that varies per animal/box). 0.40 * lever_max_mm (22mm) =
// 8.8mm. See README.md Tag 011 / CHANGELOG.md (2026-09-15).
double twoThirdDistFactor = 0.40;

struct TwoThirdPressStruct {
	int pressCounter = 0;
	int goodDistanceCounter = 0;  							//How many good presses were rewarded
	int NoToneButRewardCounter = 0;
	int ToneButNoRewardCounter = 0;
	double minRewardRateToAdvance = 0.75;					//minimum percent of good presses to advance to next stage
	double dist_thresh_mm = twoThirdDistFactor*lever_max_mm;	//minimum press distance (mm) to get reward
 	int prevMiniClamp = -4;
 	int miniclampStart = -4;
 	int numofMiniClampTrials = 0;
 	int numofRewardedMiniClampTrials = 0;
	} TwoThirdPressVar = {};

void update_TwoThirdPress_thresh(){
	TwoThirdPressVar.dist_thresh_mm = twoThirdDistFactor*lever_max_mm;
	return;
}

int checkTwoThirdPressStateStop(){
	if (stateStop) {
		double rewardRate = static_cast<double>(TwoThirdPressVar.goodDistanceCounter) /
                   			static_cast<double>(TwoThirdPressVar.pressCounter + 0.1);

		Session_DO.off();

		ReportData(999, TwoThirdPressVar.pressCounter, millis()-stateMachineStartTime);		//99X is used to denote the end of a stateMachine
		ReportData(998, TwoThirdPressVar.goodDistanceCounter, millis()-stateMachineStartTime);	//How many good presses were rewarded
		ReportData(997, TwoThirdPressVar.NoToneButRewardCounter, millis()-stateMachineStartTime);	//How many good presses were not rewarded
		ReportData(996, TwoThirdPressVar.ToneButNoRewardCounter, millis()-stateMachineStartTime);	//How many bad presses were rewarded
		ReportData(995, (int)(rewardRate*100), millis()-stateMachineStartTime);
		ReportData(994, TwoThirdPressVar.numofMiniClampTrials, TwoThirdPressVar.numofRewardedMiniClampTrials);

		EndCurrentStateMachine();
		RunStartANDEndStateMachine(&endStateMachine);
		// EndCurrentTrainingProtocol();
		return 1;
	}
	else return 0;
}

int checkTwoThirdPressRewardCounter(){
	//check if the number of rewards exceeded the maxRewards:
	double rewardRate = static_cast<double>(TwoThirdPressVar.goodDistanceCounter) /
                   		static_cast<double>(TwoThirdPressVar.pressCounter + 0.1);
	if ((TwoThirdPressVar.goodDistanceCounter > maxRewardCounter) && (rewardRate > TwoThirdPressVar.minRewardRateToAdvance))  {

		Session_DO.off();

		ReportData(989, TwoThirdPressVar.pressCounter, millis()-stateMachineStartTime);				//99X is used to denote the end of a stateMachine
		ReportData(988, TwoThirdPressVar.goodDistanceCounter, millis()-stateMachineStartTime);		//How many good presses were rewarded
		ReportData(987, TwoThirdPressVar.NoToneButRewardCounter, millis()-stateMachineStartTime);		//How many good presses were not rewarded
		ReportData(986, TwoThirdPressVar.ToneButNoRewardCounter, millis()-stateMachineStartTime);		//How many bad presses were rewarded
		ReportData(985, (int)(rewardRate*100), millis()-stateMachineStartTime);
		ReportData(984, TwoThirdPressVar.numofMiniClampTrials, TwoThirdPressVar.numofRewardedMiniClampTrials);
		AdvanceCurrentStage();
		EndCurrentStateMachine();
		return 1;
	}
	else return 0;
}

int giveTrialType_TwoThirdPress(){
	double randomNum;
	int trialType;  // trialType = 1 blockClamp, 2 for miniClamp, and 3 for normal

	// 1* Check if the previous trial was a miniclamp trial
	if (TwoThirdPressVar.prevMiniClamp == TwoThirdPressVar.pressCounter - 1) {
		// 1.1* Check if 3 miniClamp trials have just completed. If yes, end the miniClamp.
		if (TwoThirdPressVar.pressCounter - TwoThirdPressVar.miniclampStart == 3) {
			TwoThirdPressVar.miniclampStart = -4;  // End the miniClamp
			TwoThirdPressVar.prevMiniClamp = -4;
			trialType = 3;  // It is a normal trial
		}

		// 1.2* else it means that miniClamp is still ON
		else {
			trialType = 2;
			if (miniClampOff == 1) trialType = 3;  // If mini clamps are set to off, the trial is a normal trial
		}
	}   // 1 if

	// 2* else the previous trial was not miniClamp and a new miniClamp may start in this trial
	else {
		randomNum = ((double)rand() / (double)(RAND_MAX));
		// 2.1* Start miniClamp with probability miniClampProb
		if (randomNum <= miniClampProb)  {
			TwoThirdPressVar.miniclampStart = TwoThirdPressVar.pressCounter;
			trialType = 2;
			if (miniClampOff == 1) trialType = 3;  // If mini clamps are set to off, the trial is a normal trial
		}

		// 2.2* Else current trial is normal and reward is calculated identical to any other normal trial
		else {
			trialType = 3;
		}
	}   // 2 else
	return trialType;
}

void give_mini_clamp_reward_TwoThirdPress(int trialType){
	double randomNum;
	bool tone;
	bool reward;
	int reward_pulses = waterPulses;

	if(trialType == 2){
		TwoThirdPressVar.numofMiniClampTrials++;
		TwoThirdPressVar.prevMiniClamp = TwoThirdPressVar.pressCounter; // update previous miniClamp to current trial

		// Give probabilistic reward as per the miniClamp rewardProb
		randomNum = ((double)rand() / (double)(RAND_MAX));
		if (randomNum <= rewardProbMiniClamp) {
			ReportData(63, 2, millis()-stateMachineStartTime);				//(63, 2) will denote rewarded miniClamp trial
			TwoThirdPressVar.numofRewardedMiniClampTrials++;
			tone = true;
			reward = true;
			ReportData(63, 1001, millis()-stateMachineStartTime);
			ToneRewardLick(tone, reward, reward_pulses);
			return;
		}
		else{
			ReportData(63, -2, millis()-stateMachineStartTime);				//(63, -2) will denote unrewarded miniClamp trial
			tone = false;
			reward = false;
			ReportData(63, 1004, millis()-stateMachineStartTime);
			waitForLick(tone, reward, reward_pulses);
			return;
		}
	}
	else {
		ReportData(-999999999, -99999999, -99999999); // NOT EXPECTED TO BE PRINTED. JUST AN ERROR MSSG.
		return;
	}
}

// Mirrors AnglePressMachine.h's give_normal_reward_AnglePress() -- same
// branching, same ReportData codes -- except reward now requires
// good_distance AND good_angle (angle window is static, see
// report_goodAngle() in SpecificFunctions.h), and there are no
// numNorm*/angles[] counters to update (no adaptive boundary system here).
void give_normal_reward_TwoThirdPress(bool good_distance, bool good_angle){
	double randomNum;
	double randomNum1;
	bool tone = true;
	bool reward = true;
	int reward_pulses = waterPulses;

	if ((good_distance == true) && (good_angle == true)){
		ReportData(63, 3, millis()-stateMachineStartTime);				//(63, 3) will denote correct normal trial
		// decide on probabilistic omission of reward
		randomNum = ((double)rand() / (double)(RAND_MAX));
		randomNum1 = ((double)rand() / (double)(RAND_MAX));

		if (randomNum <= probabilistic_reward) {
			tone = false;
			reward = false;
			ReportData(63, 1004, millis()-stateMachineStartTime);
			waitForLick(tone, reward, reward_pulses);  // Whenever tone is not present, waitForLick
		}
		// Whether tone should be present
		else if (randomNum1 <= NoToneButReward) {
			tone = false;
			reward = true;
			TwoThirdPressVar.NoToneButRewardCounter++;
			ReportData(63, 1002, millis()-stateMachineStartTime);
			waitForLick(tone, reward, reward_pulses);  // Whenever tone is not present, waitForLick
		}
		// normal trial with tone and reward (but reward may still have zero pulses)
		else {
			tone = true;
			reward = true;
			ReportData(63, 1001, millis()-stateMachineStartTime);
			reward_pulses = get_rand_num_pulses();  // get the number of pulses to be delivered
			if (reward_pulses == 0) TwoThirdPressVar.ToneButNoRewardCounter++;
			ToneRewardLick(tone, reward, reward_pulses);
		}
	}

	else{
		ReportData(63, -3, millis()-stateMachineStartTime);				//(63, -3) will denote incorrect normal trial
		// decide on probabilistic reward
		randomNum = ((double)rand() / (double)(RAND_MAX));
		randomNum1 = ((double)rand() / (double)(RAND_MAX));
		if (randomNum <= probabilistic_reward) {
			tone = true;
			reward = true;
			ReportData(63, 1001, millis()-stateMachineStartTime);
			waitForLick(tone, reward, reward_pulses);  // Whenever tone is not present, waitForLick
		}

		// Whether tone should be present
		else if (randomNum1 <= ToneButNoReward) {
			tone = true;
			reward = false;
			ReportData(63, 1003, millis()-stateMachineStartTime);
			TwoThirdPressVar.ToneButNoRewardCounter++;
			ToneRewardLick(tone, reward, reward_pulses);  // reward is false
		}
		else {
			tone = false;
			// whether reward should be given
			randomNum1 = ((double)rand() / (double)(RAND_MAX));
			if (randomNum1 <= NoToneButReward) {
				// reward on incorrect presses 5% of the times
				reward = true;
				TwoThirdPressVar.NoToneButRewardCounter++;
				ReportData(63, 1002, millis()-stateMachineStartTime);
				waitForLick(tone, reward, reward_pulses);
			}
			else{
				// no reward
				reward = false;
				ReportData(63, 1004, millis()-stateMachineStartTime);
				waitForLick(tone, reward, reward_pulses);
			}
		}
	}
}

void TwoThirdPressMachine() {
	// Initialize state machine:
	RunStartANDEndStateMachine(&startStateMachine);
	InitializeStateMachine();
	createAnalogFile();

	Session_DO.on();

	// Set TwoThirdPress Parameters:
	TwoThirdPressVar = {0, 0, 0, 0, TwoThirdPressVar.minRewardRateToAdvance, TwoThirdPressVar.dist_thresh_mm};
	update_TwoThirdPress_thresh();

	JoystickX.anReadAvg(32);		//32 denotes how many values are being averaged together to smoothen the data by Teensy
	JoystickY.anReadAvg(32);

	// Initialization of variables:
	int camOff = 2;	 				//is used to turn OFF the camera if it was turned ON during the press
	int delayStart;					//is used to run the trial_check_loop_time loop. These loops are run after each joystick release till stateStop
	bool press;						//is true when a press is detected
	int xStart;						//to store the start time of a loop
	double max_dist = 0;				//denotes the bottoming distance of joystick
	double max_dist_mm = 0;				//denotes the bottoming distance of joystick
	double speed = 0;
	double new_dist = 0;
	double prev_dist = 0;
	int quietCount = 0;
	double max_speed = 0;				//stores maximum speed achieved in the movement in mm/s
	double max_speed_mms = 0;
    int max_speed_idx = 0;
    bool is_max_speed_before_detect = false;

	int quickest_time;				//stores the time at which maximum speed was achieved
	double voltageY;					//is the binary voltage value used to get instantaneous voltageY or some function over them

	double angle = 0;
	double endPointAngle = 0;
	double startPointAngle = 0;
	double maxSpeedAngle = 0;

	// Report Initial Data:
	ReportData1(111, BinToVolt(origin_x)*1000, BinToVolt(JoystickX.binValue)*1000);    //10X and 11X are used to denote the start of a StateMachine
	ReportData1(112, BinToVolt(origin_y)*1000, BinToVolt(JoystickY.binValue)*1000);
	ReportData(113, (origin_y - ai_threshold)*lever_max_mm*100/lever_max_bits, TwoThirdPressVar.dist_thresh_mm*100);  //multiply numbers by 100 to increase precision
	ReportData(114, vthresh*lever_max_mm*1000/lever_max_bits, interruptCycles);   // print vthresh in mm/s. The 1000 multiplication is to convert it to mm/s from mm/ms
	ReportData(115, lever_max_bits, lever_max_mm);
	ReportData(116, miniClampProb, rewardProbMiniClamp);
	ReportData(117, maxRewardCounter, millis() - stateMachineStartTime);

	while(true) {
		HouseKeeping();
		if (checkTwoThirdPressStateStop()) return;
		if (checkTwoThirdPressRewardCounter()) return;
		waitForInterrupt();
		voltageY = JoystickY.binValue;  				// get instantenous data

		if (voltageY > origin_return_threshold) {					// Check if Joystick has been released by the Rats
			// Re-initialize variables in each press:
			delayStart = millis();
			press = false;
			quietCount = 0;
			max_dist = 0.0;
			max_dist_mm = 0.0;
			max_speed = 0.0;
			max_speed_mms = 0.0;
			max_speed_idx = 0;
			quickest_time = 0;
			is_max_speed_before_detect = false;

			int currX=0, currY=0;
			int prevX=0, prevY=0;

			// Used for trajectory prior to press detection (see AnglePressMachine.h)
			int detectIdx = 0;
			int bottomIdx = 0;
			int trueStartIdx = 0;
			int trialBufferX[TRAJ_BUFFER_SIZE];
			int trialBufferY[TRAJ_BUFFER_SIZE];
			int trialBufferT[TRAJ_BUFFER_SIZE];

			while (millis() - delayStart < trial_check_loop_time) {
				waitForInterrupt();
				voltageY = JoystickY.binValue;  						// get instantanous data

				if (voltageY < ai_threshold) { 							// check if below threshold
					// trajHead always points to NEXT insertion slot. Get the latest written value by -1
					detectIdx = (trajHead - 1 + TRAJ_BUFFER_SIZE) % TRAJ_BUFFER_SIZE;;
					TwoThirdPressVar.pressCounter++;
					GPIOOutDO.on();
					// diagnostic: pairs with the 21,1 line emitted by GPIOOutDO.on() so dropped .dat lines are detectable
					ReportData(64, TwoThirdPressVar.pressCounter, millis()-stateMachineStartTime);
					ReportData(63, 1000, millis()-stateMachineStartTime);
					press = true;
					xStart = millis();
					camOff = 0;

					// initialise the first values of x and y positions
					prevX = JoystickX.binValue;
					prevY = JoystickY.binValue;

					prev_dist = sqrt((prevX - origin_x)*(prevX - origin_x) + (prevY - origin_y)*(prevY - origin_y));

					startPointAngle = computeAngle(prevX - origin_x, prevY - origin_y);
					ReportData1(179, startPointAngle * 100, millis() - stateMachineStartTime);

					while ((millis() - xStart) <= bottom_detection_loop_time) {

					    waitForInterrupt();

					    currX = JoystickX.binValue;   // averaged position
					    currY = JoystickY.binValue;

					    new_dist = sqrt((currX - origin_x)*(currX - origin_x) + (currY - origin_y)*(currY - origin_y));

					    speed = new_dist - prev_dist;

					    // track max speed
					    if (speed > max_speed) {
					        max_speed = speed;
					        max_speed_mms = ((max_speed * 1000 * lever_max_mm) / lever_max_bits);
					        quickest_time = millis() - stateMachineStartTime;
					        maxSpeedAngle = computeAngle(prevX - origin_x, prevY - origin_y);
					    }

					    // bottom detection
					    if (speed <= vthresh) {
					    	quietCount++;
					    	// consecutive quiet samples
					    	if (quietCount >= QUIET_SAMPLES_FOR_BOTTOM) {
						    	// trajHead always points to NEXT insertion slot. Get the latest written value by -1
						    	bottomIdx = (trajHead - QUIET_SAMPLES_FOR_BOTTOM - 1 + TRAJ_BUFFER_SIZE) % TRAJ_BUFFER_SIZE;
						    	for (int i = 0; i < TRAJ_BUFFER_SIZE; i++) {
								    trialBufferX[i] = trajBufferX[i];
								    trialBufferY[i] = trajBufferY[i];
								    trialBufferT[i] = trajTimeBuffer[i];
								}

								trueStartIdx = findTrueStartIdx(detectIdx, trialBufferX, trialBufferY, max_speed, max_speed_idx, is_max_speed_before_detect);
								ReportData1(195, trialBufferT[trueStartIdx], trialBufferT[bottomIdx]);
								if (is_max_speed_before_detect == true) {
									max_speed_mms = ((max_speed * 1000 * lever_max_mm) / lever_max_bits);
									quickest_time = trialBufferT[max_speed_idx];
									maxSpeedAngle = computeAngle(trialBufferX[max_speed_idx] - origin_x, trialBufferY[max_speed_idx] - origin_y);
								}

						        max_dist = new_dist;
						        max_dist_mm = (max_dist * lever_max_mm) / lever_max_bits;

						        ReportData1(199, max_dist_mm * 100, max_dist);
						        ReportData1(191, currX, millis() - stateMachineStartTime);
						        ReportData1(192, currY, millis() - stateMachineStartTime);
						        ReportData1(193, max_speed_mms, quickest_time);
						        ReportData1(180, maxSpeedAngle * 100, millis() - stateMachineStartTime);
						        break;
					    	}
				    	}
				    	else quietCount = 0;

					    // shift state
					    prevX = currX;
					    prevY = currY;
					    prev_dist = new_dist;
					}

					// get the regression line angle and end point angle
					angle = traverseTrajectory(trueStartIdx, bottomIdx, trialBufferX, trialBufferY);
					endPointAngle = computeAngle(currX - origin_x, currY - origin_y);
					ReportData1(177, angle*100, millis()-stateMachineStartTime);
					ReportData1(178, endPointAngle*100, millis()-stateMachineStartTime);

					break;		 //break when a press = true
				}  // if (voltageY < ai_threshold) block
			}  // while (millis() - delayStart < trial_check_loop_time) loop

			if (press) { 				// reward is computed only if the Joystick bottomed
				bool good_distance = report_goodDistance(max_dist_mm, TwoThirdPressVar.dist_thresh_mm);
				bool good_angle = report_goodAngle(angle, -25, 25);

				if (good_distance == true){
					TwoThirdPressVar.goodDistanceCounter++;
				}

				int trialType = giveTrialType_TwoThirdPress();
				if (trialType == 2) {
					give_mini_clamp_reward_TwoThirdPress(trialType);
				}

				else if (trialType == 3) {
					give_normal_reward_TwoThirdPress(good_distance, good_angle);
				}
			}
		} 		//if (voltageY > origin_return_threshold) block
		if (camOff==0){
			GPIOOutDO.off();
			// diagnostic: pairs with the 21,0 line emitted by GPIOOutDO.off()
			ReportData(74, TwoThirdPressVar.pressCounter, millis()-stateMachineStartTime);
			camOff=1;
		}
	}	// while(true) loop
}

#endif
