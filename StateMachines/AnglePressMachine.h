#ifndef _AnglePressMachine_

#define _AnglePressMachine_

#include <math.h>
#include <algorithm>
#include <string>

#include <cstdlib> // for rand and srand
// #include <ctime>   // for srand

using namespace std;

// Per-box/per-animal parameters (targetSeq, boundWidth, MAX_NUM_BLOCK_CHANGES,
// MIN_NUM_TRIALS_IN_BLOCK, prob_block_change, dist_factor) now live in
// BoxParams.h -- copied per box, never overwritten -- so this file can be
// copied byte-for-byte between boxes. See README.md Tag 010 / CHANGELOG.md
// (2026-09-15).
#include "BoxParams.h"

///// Set AnglePress Parameters that remain unchanged throughout training:

// Boundary update related variables
double percentileTarget = 35;           		// Percentile to shift
double minRewarded = percentileTarget - 5;      // Minimum percentage rewarded, otherwise make easier
double maxRewarded = percentileTarget + 5;      // Maximum percentage rewarded, otherwise make harder

// Following are defined in specificFunctions.h
// double rewardProbMiniClamp = 0.5;            // Reward probability for mini-clamps. Defined in specificFunctions.h
// double miniClampProb = 0.05;            		// Probability that the given trial is a miniclamp trial. Defined in specificFunctions.h
// int miniClampOff = 0;						// No miniClamps if set to 1. Defined in specificFunctions.h
// int blockClampOff = 1;                       // No blockClamps if set to 1. Defined in specificFunctions.h
// int numOfBlockClamps = 3;
// double rewardProbBlockClamp[3] = {0.10, 0.35, 0.75};    // Reward probability in block clamps
// double ToneButNoReward = 0.05;				// The probability reward computed as 1, tone appearing but no Reward. Defined in specificFunctions.h
// double NoToneButReward = 0.05;				// The probability that a reward will appear without tone. Defined in specificFunctions.h

double boundThreshJump = 2.30;			// Minimum distance between target and boundary for target jump (in degrees)
int minNumberOfTrials = 50;             // Minimum number of normal trials for boundary update
int minNumberOfTrialsForSession = 5;	// Minimum number of normal trials for sessNumOnTarget change
int minSessionsOnTarget = 1;           // Minimum number of sessions on the same target
int maxSessionsOnTarget = 2;           // Maximum number of sessions on the same target
int block_num_in_session = 0;
double min_rew_rate_for_block_change = 35;  // minimum percent_good (reward rate) for a target change to be warranted
// Press parameters
double dist_thresh_mm = dist_factor*lever_max_mm;		// Minimum press distance in mm
// QUIET_SAMPLES_FOR_BOTTOM/trial_check_loop_time/bottom_detection_loop_time
// moved to SpecificFunctions.h (shared with the press-tier machines, which
// are #include'd before this file). See README.md Tag 011 / CHANGELOG.md
// (2026-09-15).

///// Initialize variables that change over sessions:
// General task variables
// int prevSessionNumber = -1;				// Previous session number
int targetSeqNumber = 0; 				// Target sequence index
double SessionBlockClampRewardProb = 0;
int numOfNormTrialsBeforeBlockClamp = 1000;
int numOfBlockClampTrials = 0;

void setDefaultParameters(){
	targetSeqNumber = 0;
	AnglePressVar.target = targetSeq[targetSeqNumber];
	AnglePressVar.upper = AnglePressVar.target + boundWidth;
	AnglePressVar.lower = AnglePressVar.target - boundWidth;
	AnglePressVar.numSessOnTarget = 0;

	// AnglePressVar.blockClampSeqNumber = 4;
	// AnglePressVar.blockClampIndex = 1;
	// int newBlockClampSessOrder[] = {1, 2, 3, 4, 5, 6, 7, 8}; // Define a new array with the desired values
	// // Assign the values to the AnglePressVar.blockClampSessOrder array
	// for (int i = 0; i < 8; i++) {
    // 	AnglePressVar.blockClampSessOrder[i] = newBlockClampSessOrder[i];
	// }

	ReportData(-786, 0, millis() - stateMachineStartTime);
	return;
}

// Compute angular distance for all the normal, completed, non-probabilistic trials from the previous session to the target.
// Pick percentileTarget percentile distance as the location of the new reward boundaries
void updateBoundaries() {
	int n = AnglePressVar.numNormGoodDistTrials;

	// Target zone not updated due to insufficient normal trials in the previous session
	if (n <= minNumberOfTrials) {
		ReportData(22222,1,millis()-stateMachineStartTime);
		Serial.println("E,Not enough NormGoodDistTrials in session");
		return;
	}

	// Do not change the target zone in case of expected performance
	double percent_good = (AnglePressVar.numNorm_goodDist_goodAngTrials*100/n);
	if ((percent_good > minRewarded) && (percent_good < maxRewarded)){
		ReportData(22222,2,millis()-stateMachineStartTime);
		return;
	}

	// Otherwise, update the boundaries according to percentileTargets
	double distances[n];
	for (int i = 0; i < n; i++) {
		distances[i] = fabs(AnglePressVar.target - AnglePressVar.angles[i]);
	}
	sort(distances, distances+n);
	int percentileTargetIndex = (int)round(n*percentileTarget/100);				//get the 35th percentile of distances
	AnglePressVar.lower = AnglePressVar.target - distances[percentileTargetIndex]; // updates lower bound
	AnglePressVar.upper = AnglePressVar.target + distances[percentileTargetIndex]; // updates upper bound
	ReportData(22222,3,millis()-stateMachineStartTime);
	return;
}

void updateBoundaries_afterTargetChange() {
	// Strategy:
	// 1. Update boundaries to 35% percent reward rate with the new target.
	// 2. But if last session has less than minNumberOfTrials, set it to +-20.
	// 2.1. This may happen only when AnglePressVar.numSessOnTarget >= maxSessionsOnTarget condition is met

	int n = AnglePressVar.numNormGoodDistTrials;

	// Target zone not updated due to insufficient normal trials in the previous session
	if (n <= minNumberOfTrials) {
		ReportData(22222,1,millis()-stateMachineStartTime);
		AnglePressVar.lower = AnglePressVar.target - 20; 		// updates lower bound
		AnglePressVar.upper = AnglePressVar.target + 20; 		// updates upper bound
		return;
	}

	// Update the boundaries according to percentileTargets from the new target
	double distances[n];
	for (int i = 0; i < n; i++) {
		distances[i] = fabs(AnglePressVar.target - AnglePressVar.angles[i]);
	}
	sort(distances, distances+n);
	int percentileTargetIndex = (int)round(n*percentileTarget/100);				//get the 35th percentile of distances
	AnglePressVar.lower = AnglePressVar.target - distances[percentileTargetIndex]; // updates lower bound
	AnglePressVar.upper = AnglePressVar.target + distances[percentileTargetIndex]; // updates upper bound
	ReportData(22222,3,millis()-stateMachineStartTime);
	return;
}

//update the mean target location
void updateTarget_OG() {
	int countTargetChange = 0;				// Value 1 on Target change else 0

	//2* Change target only if the number of sessions on a same target are more than max number (21) or the angle boundary is shorter than boundThresh (+-2.3)
	if (AnglePressVar.numSessOnTarget < minSessionsOnTarget-1) {
		ReportData(11122,5,millis()-stateMachineStartTime);
		countTargetChange = 0;
	}
	else if ((AnglePressVar.numSessOnTarget >= maxSessionsOnTarget) || (AnglePressVar.upper - AnglePressVar.target <= boundThreshJump) ){
		if((AnglePressVar.numSessOnTarget >= maxSessionsOnTarget))
			ReportData(11111,4,millis()-stateMachineStartTime);
		else
			ReportData(11111,1,millis()-stateMachineStartTime);

		targetSeqNumber++;
		// if the targetSeqNumber goes > 9, change it back to 0
		if (targetSeqNumber > (static_cast<int>(sizeof(targetSeq)/sizeof(targetSeq[0])) - 1)) {
			targetSeqNumber = 0;
		}
		AnglePressVar.target = targetSeq[targetSeqNumber];
		updateBoundaries_afterTargetChange();
		countTargetChange = 1;   //store if the target has been changed now
	}

	//3* If the target has not changed and sufficient trials have passed, increase Session on the same target by 1
	if ((AnglePressVar.numNormGoodDistTrials > minNumberOfTrialsForSession) && (countTargetChange == 0)){
		AnglePressVar.numSessOnTarget++;
		ReportData(11111,2,millis()-stateMachineStartTime);
	}

	// 4* If the target has changed, reset session on same target to 0
	if (countTargetChange == 1){
		ReportData(11111,3,millis()-stateMachineStartTime);
		AnglePressVar.numSessOnTarget = 0;
		countTargetChange = 0;	// again reset TargetChange Count to 0 since new target has just been assigned.
	}
	return;
}

// Shared by targetChangeCriteriaMet() and updateTarget()'s session-end
// escape valve. See README.md Tag 008 / CHANGELOG.md (2026-09-14).
bool maxSessionsOnTargetExceeded() {
	return AnglePressVar.numSessOnTarget >= maxSessionsOnTarget-1;
}

// Shared "is a target change warranted right now" decision -- used by both
// changeBlockNumber() and updateTarget() to keep block change and target
// change 1:1. See README.md Tag 008 / CHANGELOG.md (2026-09-14).
bool targetChangeCriteriaMet() {
	double percent_good = (AnglePressVar.numNorm_goodDist_goodAngTrials*100/AnglePressVar.numNormGoodDistTrials+0.1);
	return (percent_good > min_rew_rate_for_block_change) || maxSessionsOnTargetExceeded();
}

//update the mean target location
void updateTarget() {
	int countTargetChange = 0;				// Value 1 on Target change else 0

	// Change the target in case of decent performance or too long at the same target
	double percent_good = (AnglePressVar.numNorm_goodDist_goodAngTrials*100/AnglePressVar.numNormGoodDistTrials+0.1);
	if (AnglePressVar.numSessOnTarget < minSessionsOnTarget-1) {
		ReportData(11122,5,millis()-stateMachineStartTime);
		countTargetChange = 0;
	}
	// Session-end escape valve: falls through to the change branch below once
	// maxSessionsOnTargetExceeded() is true. See README.md Tag 008 /
	// CHANGELOG.md (2026-09-14).
	else if (block_num_in_session == 0 && !maxSessionsOnTargetExceeded()){
		ReportData(11122,6,millis()-stateMachineStartTime);
		countTargetChange = 0;
	}
	else if (targetChangeCriteriaMet()){
		if((AnglePressVar.numSessOnTarget >= maxSessionsOnTarget-1))
			ReportData(11122,4,millis()-stateMachineStartTime);
		else
			ReportData(11122,1,millis()-stateMachineStartTime);

		// Log-only flag: maxSessionsOnTarget override firing despite low
		// reward rate. See README.md Tag 008 / CHANGELOG.md (2026-09-14).
		if ((AnglePressVar.numSessOnTarget >= maxSessionsOnTarget-1) && (percent_good <= min_rew_rate_for_block_change)) {
			ReportData(11122,7,millis()-stateMachineStartTime);
			Serial.println("I,...Target forced to change by maxSessionsOnTarget despite low reward rate (percent_good <= min_rew_rate_for_block_change)");
		}

		// targetSeqNumber++;
		// // if the targetSeqNumber goes > 9, change it back to 0
		// if (targetSeqNumber > (static_cast<int>(sizeof(targetSeq)/sizeof(targetSeq[0])) - 1)) {
		// 	targetSeqNumber = 0;
		// }
		int old_targetSeqNumber = targetSeqNumber;
		while (old_targetSeqNumber == targetSeqNumber) {
			targetSeqNumber = std::rand() % (static_cast<int>(sizeof(targetSeq)/sizeof(targetSeq[0])));
		}
		AnglePressVar.target = targetSeq[targetSeqNumber];
		AnglePressVar.lower = AnglePressVar.target - boundWidth; // updates lower bound
		AnglePressVar.upper = AnglePressVar.target + boundWidth; // updates upper bound

		countTargetChange = 1;   //store if the target has been changed now
	}

	//3* If the target has not changed and sufficient trials have passed, increase Session on the same target by 1
	if ((AnglePressVar.numNormGoodDistTrials > minNumberOfTrialsForSession) && (countTargetChange == 0)){
		AnglePressVar.numSessOnTarget++;
		ReportData(11122,2,millis()-stateMachineStartTime);
	}

	// 4* If the target has changed, reset session on same target to 0
	if (countTargetChange == 1){
		ReportData(11122,3,millis()-stateMachineStartTime);
		AnglePressVar.numSessOnTarget = 0;
		countTargetChange = 0;	// again reset TargetChange Count to 0 since new target has just been assigned.
	}
	return;
}


int give_trialType_AnglePress(){
	double randomNum;
	int trialType = 3;  // trialType = 1 blockClamp, 2 for miniClamp, and 3 for normal

	// 1* check whether the session contains block clamp. If it contains block clamp, check if it satisfies the trial number criteria.
	// There are no miniClamps during blockClamps
	if ((AnglePressVar.blockClampSeqNumber <= numOfBlockClamps) \
		&& (AnglePressVar.trialCounter > numOfNormTrialsBeforeBlockClamp) \
		&& (AnglePressVar.trialCounter <= (numOfBlockClampTrials + numOfNormTrialsBeforeBlockClamp))) {
		// The trial is a blockClamp
		if (blockClampOff == 0) trialType = 1;
		if (blockClampOff == 1) trialType = 3;  // If block clamps are set to off, the trial is a normal trial

	}

	// 2* else the trial is otside a block clamp. Next we will check for miniClamps
	else {
		// 2.1* Check if the previous trial was a miniclamp trial
		if (AnglePressVar.prevMiniClamp == AnglePressVar.trialCounter - 1) {
			// 2.1.1* Check if 3 miniClamp trials have just completed. If yes, end the miniClamp.
			if (AnglePressVar.trialCounter - AnglePressVar.miniclampStart == 3) {
				AnglePressVar.miniclampStart = -4;  // End the miniClamp
				AnglePressVar.prevMiniClamp = -4;
				trialType = 3;  // It is a normal trial
			}

			// 2.1.2* else it means that miniClamp is still ON
			else {
				if (miniClampOff == 0) trialType = 2;
				if (miniClampOff == 1) trialType = 3;  // If mini clamps are set to off, the trial is a normal trial
			}
		}

		// 2.2* else the previous trial was not miniClamp and a new miniClamp may start in this trial
		else {
			randomNum = ((double)rand() / (double)(RAND_MAX));
			// 2.2.1* Start miniClamp with probability miniClampProb
			if (randomNum <= miniClampProb)  {
				AnglePressVar.miniclampStart = AnglePressVar.trialCounter;
				if (miniClampOff == 0) trialType = 2;
				if (miniClampOff == 1) trialType = 3;  // If mini clamps are set to off, the trial is a normal trial
			}

			// 2.2.2* Else current trial is normal and reward is calculated identical to any other normal trial
			else {
				trialType = 3;
			}
		}   // 2.2 else
	} //2 else
	return trialType;
}

// report_goodDistance_AnglePress and report_goodAngle_AnglePress moved to
// SpecificFunctions.h as report_goodDistance()/report_goodAngle() (shared
// with the press-tier machines -- report_goodAngle() takes explicit
// lower/upper bounds, so this call site passes AnglePressVar.lower/upper).
// See README.md Tag 011 / CHANGELOG.md (2026-09-15).

void give_normal_reward_AnglePress(bool good_distance, bool good_angle, double angle){
	// Update the session counters:
	AnglePressVar.numNormTrials++;

	if (good_distance == true) {
		AnglePressVar.angles[AnglePressVar.numNormGoodDistTrials] = angle;
		AnglePressVar.numNormGoodDistTrials++;
	}

	if (good_angle == true) {
			AnglePressVar.numNormGoodAngTrials++;
	}

	// Give reward:
	double randomNum;
	double randomNum1;
	bool tone = true;
	bool reward = true;
	int reward_pulses = waterPulses;

	if ((good_distance == true) && (good_angle == true)){
		AnglePressVar.numNorm_goodDist_goodAngTrials++;  				// Update the counter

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
			AnglePressVar.NoToneButRewardCounter++;
			ReportData(63, 1002, millis()-stateMachineStartTime);
			waitForLick(tone, reward, reward_pulses);  // Whenever tone is not present, waitForLick
		}
		// normal trial with tone and reward (but reward may still have zero pulses)
		else {
			tone = true;
			reward = true;
			ReportData(63, 1001, millis()-stateMachineStartTime);
			reward_pulses = get_rand_num_pulses();  // get the number of pulses to be delivered
			if (reward_pulses == 0) AnglePressVar.ToneButNoRewardCounter++;
			else AnglePressVar.ToneAndRewardCounter++;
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
			AnglePressVar.ToneButNoRewardCounter++;
			ToneRewardLick(tone, reward, reward_pulses);  // reward is false
		}
		else {
			tone = false;
			// whether reward should be given
			randomNum1 = ((double)rand() / (double)(RAND_MAX));
			if (randomNum1 <= NoToneButReward) {
				// reward on incorrect presses 5% of the times
				reward = true;
				AnglePressVar.NoToneButRewardCounter++;
				ReportData(63, 1002, millis()-stateMachineStartTime);
				waitForLick(tone, reward, reward_pulses);
			}
			else{
				// no reward
				reward = false;
				AnglePressVar.NoToneNoRewardCounter++;
				ReportData(63, 1004, millis()-stateMachineStartTime);
				waitForLick(tone, reward, reward_pulses);
			}
		}
	}
}

void give_clamp_reward_AnglePress(int trialType, bool good_distance){
	double randomNum;
	bool tone;
	bool reward;
	int reward_pulses = waterPulses;

	// miniclamp trialType is 2
	if(trialType == 2){
		AnglePressVar.numofMiniClampTrials++;
		AnglePressVar.prevMiniClamp = AnglePressVar.trialCounter; // update previous miniClamp to current trial

		// Give probabilistic reward as per the miniClamp rewardProb
		randomNum = ((double)rand() / (double)(RAND_MAX));
		if ((randomNum <= rewardProbMiniClamp) && (good_distance==true)) {
			AnglePressVar.numofRewardedMiniClampTrials++;
			ReportData(63, 2, millis()-stateMachineStartTime);				//(63, 2) will denote rewarded miniClamp trial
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

	// blockClamp trialType is 1
	else if(trialType == 1){
		AnglePressVar.numOfBlockClampTrials++;
		randomNum = ((double)rand() / (double)(RAND_MAX));

		// Give reward based on the probability for that blockClampSeqNumber
		if((randomNum <= rewardProbBlockClamp[AnglePressVar.blockClampSeqNumber - 1]) && (good_distance==true)) {
			ReportData(63, 1, millis()-stateMachineStartTime);							//(63, 1) will denote rewarded block clamp trials
			AnglePressVar.numRewardedBlockClampTrials++;
			tone = true;
			reward = true;
			ReportData(63, 1001, millis()-stateMachineStartTime);
			ToneRewardLick(tone, reward, reward_pulses);
			return;
		}
		// Else a probabilistic reward is not delivered in this block clamp trial
		else{
			ReportData(63, -1, millis()-stateMachineStartTime);							//(63, -1) will denote unrewarded block clamp trials
			tone = false;
			reward = false;
			ReportData(63, 1004, millis()-stateMachineStartTime);
			waitForLick(tone, reward, reward_pulses);
			return;
		}
	}}

// Generates the number of normal trials before the block-clamp begins and the number of trials within the block clamp session.
void blockClamp() {
	if ((AnglePressVar.blockClampSeqNumber <= numOfBlockClamps) && (blockClampOff == false)) {
		numOfNormTrialsBeforeBlockClamp = (rand() % 51) + 50;
		numOfBlockClampTrials = (rand() % 51) + 50; // Number of block-clamp trials vary from 50 to 100
	}
	else{
		// if there are no blockClamps; initialize to the follwoing values:
		numOfNormTrialsBeforeBlockClamp = 1000;
		numOfBlockClampTrials = 0;
	}
	return;
}

//randomly assign 3 blockClamp out of 8 sessions
void resetBlockClamp() {
	if ((AnglePressVar.blockClampIndex == 8)) {
		//  || (AnglePressVar.sessionNumber == 1) Removed this as I am reading the sequence from params file.

		// Shuffle the block clamp order by using Fisher-Yates (or Knuth) shuffle algorithm
	    // Seed the random number generator
		// std::srand(static_cast<unsigned int>(std::time(nullptr)));

    	for (int i = 7; i > 0; i--) {
        	int j = std::rand() % (i + 1); // Generate a random index between 0 and i
        	std::swap(AnglePressVar.blockClampSessOrder[i], AnglePressVar.blockClampSessOrder[j]); // Swap the elements at indices i and j
    	}
		AnglePressVar.blockClampIndex = 1;
	}

	else {
		AnglePressVar.blockClampIndex++;
	}
	AnglePressVar.blockClampSeqNumber = AnglePressVar.blockClampSessOrder[AnglePressVar.blockClampIndex - 1];
	ReportData(1379, AnglePressVar.blockClampSeqNumber, AnglePressVar.blockClampIndex);
	return;
}

// Resets the session variables
void resetSession() {
	memset(AnglePressVar.angles, 0, sizeof(AnglePressVar.angles));
	AnglePressVar.numRewardedBlockClampTrials = 0;      // Number of probablisitic rewarded trials within the current session
	AnglePressVar.numNormGoodDistTrials = 0;	   		// Number of normal trials with good distance and reward
	AnglePressVar.numNormGoodAngTrials = 0;
	AnglePressVar.numNorm_goodDist_goodAngTrials = 0;
	AnglePressVar.numOfBlockClampTrials = 0;        	// Number of block-clamp trials if this is a block-clamp session
	AnglePressVar.numofMiniClampTrials = 0; 			// Number of mini-clamp trials
	AnglePressVar.numofRewardedMiniClampTrials = 0;
	AnglePressVar.trialCounter = 0;                     // counts the number of trials that have elapsed so far
	AnglePressVar.prevMiniClamp = -4;                	// Previous start of miniclamp trial
	AnglePressVar.miniclampStart = -4;               	// Indicates the trial that the miniclamp started on, -1 otherwise
	AnglePressVar.numNormTrials = 0;					// Number of normal trials
  	AnglePressVar.ToneAndRewardCounter = 0;				//Number of normal trials with tone followed by reward (further contingent on lick)
  	AnglePressVar.ToneButNoRewardCounter = 0;			//Number of normal trials with tone NOT followed by reward
  	AnglePressVar.NoToneButRewardCounter = 0;			//Number of normal trials reward was given (further contingent on  lick) without a preceding tone
 	AnglePressVar.NoToneNoRewardCounter = 0;			//Number of normal trials with no tone and no reward

 	numOfBlockClampTrials = 0;
 	numOfNormTrialsBeforeBlockClamp = 1000;
 	SessionBlockClampRewardProb = 0;
}

void writeAnglePressConfig() {
	Serial.println("ClearAnglePressConfig,");
	Serial.print("X,target="); Serial.print(AnglePressVar.target); Serial.println();
	delayHK(10);
	Serial.print("X,targetSeqNumber="); Serial.print(targetSeqNumber); Serial.println();
	delayHK(10);
	Serial.print("X,upper="); Serial.print(AnglePressVar.upper); Serial.println();
	delayHK(10);
	Serial.print("X,lower="); Serial.print(AnglePressVar.lower); Serial.println();
	delayHK(10);
	Serial.print("X,numSessOnTarget="); Serial.print(AnglePressVar.numSessOnTarget); Serial.println();
	delayHK(10);
	// Serial.print("X,blockClampSeqNumber="); Serial.print(AnglePressVar.blockClampSeqNumber); Serial.println();
	// delayHK(10);
	// Serial.print("X,blockClampIndex="); Serial.print(AnglePressVar.blockClampIndex); Serial.println();
	// delayHK(10);
	// Serial.print("X,blockClampSessOrder=");
	// for (int i = 0; i < 8; i++) {
	//     Serial.print(AnglePressVar.blockClampSessOrder[i]);
	//     if (i < 7) {
	//         Serial.print(", "); // Add a comma and space unless it's the last element
	//     }
	// }
	// Serial.println();
	// delayHK(10);
	Serial.print("X,dailyIntake="); Serial.print(dailyIntake); Serial.println();
	delayHK(10);
	Serial.print("X,weeklyIntake="); Serial.print(weeklyIntake); Serial.println();
	delayHK(10);
	Serial.print("X,end="); Serial.print(now()); Serial.println();
	Serial.println("I,...written angle.config");
	return;
}

int readAnglePressConfig(const String& receivedLine) {
    int equalsIndex = receivedLine.indexOf('=');
    if (equalsIndex != -1) {
        // Split the line at '=' to separate the variable name and values
        String variableValue = receivedLine.substring(equalsIndex + 1);
        variableValue.trim();

        // Extract the variable name
		String variableName = receivedLine.substring(0, equalsIndex).substring(receivedLine.indexOf(',') + 1);
        variableName.trim();
        // Now, you have the variableName and variableNameAndValue

        if (variableName.equals("target")) {
            AnglePressVar.target = variableValue.toFloat(); return 0;
        } else if (variableName.equals("targetSeqNumber")) {
            targetSeqNumber = variableValue.toInt(); return 0;
            AnglePressVar.target = targetSeq[targetSeqNumber];
        } else if (variableName.equals("upper")) {
            AnglePressVar.upper = variableValue.toFloat(); return 0;
        } else if (variableName.equals("lower")) {
            AnglePressVar.lower = variableValue.toFloat(); return 0;
		} else if (variableName.equals("numSessOnTarget")) {
			AnglePressVar.numSessOnTarget = variableValue.toInt(); return 0;
        // } else if (variableName.equals("blockClampSeqNumber")) {
    	// 	AnglePressVar.blockClampSeqNumber = variableValue.toInt(); return 0;
		// } else if (variableName.equals("blockClampIndex")) {
		// 	AnglePressVar.blockClampIndex = variableValue.toInt(); return 0;
		// } else if (variableName.equals("blockClampSessOrder")) {
        //     String valueList[8];
        //     // valueList = receivedLine.substring(equalsIndex + 1).split(',');
	    //     for (int i = 0; i < 8; i++) {
		//         int commaIndex = variableValue.indexOf(',');
		//         if (commaIndex != -1) {
		//             valueList[i] = variableValue.substring(0, commaIndex);
		//             variableValue = variableValue.substring(commaIndex + 1);
		//         } else {
		//             // This is the last element
		//             valueList[i] = variableValue;
	    //     	}
        // 		// Convert the substring to an integer
        // 		AnglePressVar.blockClampSessOrder[i] = valueList[i].toInt(); return 0;
    	// 	}
        } else if (variableName.equals("dailyIntake")) {
			dailyIntake = variableValue.toInt(); return 0;
        } else if (variableName.equals("weeklyIntake")) {
			weeklyIntake = variableValue.toInt(); return 0;
		} else if (variableName.equals("end")) {
			return 1;
        } else {
        	Serial.print("I,...Unexpected entry in anglePress.config: '"); Serial.print(receivedLine); Serial.println("'");
			return 2;
        }

    }
    Serial.print("I,...'=' not found in the line in anglePress.config: '"); Serial.print(receivedLine); Serial.println("'");
	return 2;
}

void requestAnglePressConfig(){
    int readFlag = 0;
    unsigned long timeoutDuration = 5000; // Set a timeout of 5 seconds (adjust as needed)
    unsigned long start_time = millis();
    beginSerialConfigRead();  // serialEvent() must not take bytes from the config lines
    Serial.println("RequestDataFromPi,");
    Serial.println("I,...start reading data from anglePress.config");
    while (readFlag == 0) {
        while (!Serial.available()) {
            // Check if there's no input
            if (millis() - start_time > timeoutDuration) {
                // If no input for 5 seconds, break the loop and set default parameters
                break;
            }
        }
        if ((millis() -  start_time)> timeoutDuration){
        	break;
        }

        String receivedLine = Serial.readStringUntil('\n');

        // Pass the received line to the readAnglePressConfig function
        // Serial.print("I,..."); Serial.println(receivedLine);

        readFlag = readAnglePressConfig(receivedLine);

        // if (readFlag == 0) {
        //     Serial.print("I,...");
        //     Serial.print(readFlag);
        //     Serial.println();
        // }
        if (readFlag == 1) {
            Serial.println("I,...anglePress.config readComplete");
            break;
        }
        if (readFlag == 2) {
            Serial.println("I,...anglePress.config not read due to unexpected entry");
            break;
        }
    }
    endSerialConfigRead();  // discard leftover config lines, then serialEvent() runs again

    if (readFlag != 1) {
        setDefaultParameters();
        Serial.print("E,...Error in reading the anglePress.config. Set default parameters. readFlag = ");
        Serial.println(readFlag);
    }

    return;
}

// Checks State Machine stateStop signal. If stateStop is true, then print end results and end the statemachine
int checkAnglePressStateStop(){
	if (stateStop) {
		Session_DO.off();
		saveAnalogData = false;
		// writeParameters();
		ReportData(999, AnglePressVar.sessionNumber, AnglePressVar.numSessOnTarget);
		ReportData1(998, AnglePressVar.target*100, (millis()-stateMachineStartTime));
		ReportData1(9971, AnglePressVar.lower*100, (millis()-stateMachineStartTime));
		ReportData1(9972, AnglePressVar.upper*100, (millis()-stateMachineStartTime));
		delayHK(10);
		ReportData(996, AnglePressVar.numNormTrials, AnglePressVar.numNorm_goodDist_goodAngTrials);
		ReportData(995, AnglePressVar.numNormGoodDistTrials, AnglePressVar.numNormGoodAngTrials);
		ReportData(994, AnglePressVar.numofMiniClampTrials, AnglePressVar.numofRewardedMiniClampTrials);
		delayHK(10);
		ReportData(993, AnglePressVar.numOfBlockClampTrials, AnglePressVar.numRewardedBlockClampTrials);
		ReportData(9931, numOfNormTrialsBeforeBlockClamp, numOfBlockClampTrials);
		if (AnglePressVar.blockClampSeqNumber <= numOfBlockClamps){
			SessionBlockClampRewardProb = rewardProbBlockClamp[AnglePressVar.blockClampSeqNumber - 1];
		}
		ReportData1(992, int(SessionBlockClampRewardProb*100), int(rewardProbMiniClamp*100));
		delayHK(10);
		ReportData1(991, AnglePressVar.trialCounter, (millis()-stateMachineStartTime));
		ReportData1(990, AnglePressVar.NoToneButRewardCounter, AnglePressVar.ToneButNoRewardCounter);
		ReportData1(989, block_num_in_session, (millis()-stateMachineStartTime));
		delayHK(10);
		ReportData1(62, 1, (millis()-stateMachineStartTime));
		block_num_in_session = 0;		// Find the next session's parameters:
		// updateBoundaries();
		updateTarget();

		// resetSession();  // resetSession after updating target and boundaries but before blockClamp
		// resetBlockClamp();
		// blockClamp();

		// Write next session's parameters:
		writeAnglePressConfig();

		// prevSessionNumber = AnglePressVar.sessionNumber;
		// AnglePressVar.sessionNumber++;       //The session number is increased in AnglePressMachine()
		EndCurrentStateMachine();
		RunStartANDEndStateMachine(&endStateMachine);
		// EndCurrentTrainingProtocol();		// Why end currentTP and move to nextTP? (230830, AM)
		return 1;
	}
	else {
		return 0;
	}
}

// If session number is changed based on on number of trials within the 40 min
int changeBlockNumber() {
	if (block_num_in_session >= MAX_NUM_BLOCK_CHANGES) return 0;

	// if (targetSeqNumber == 2) MIN_NUM_TRIALS_IN_BLOCK = 50;

	// if ~150+100 normal trials have been done then change session number
	if (AnglePressVar.trialCounter >= MIN_NUM_TRIALS_IN_BLOCK) {
		// Gate: only attempt a block change if it will also change the target.
		// See README.md Tag 008 / CHANGELOG.md (2026-09-14).
		if (AnglePressVar.numSessOnTarget < minSessionsOnTarget-1) return 0;
		if (!targetChangeCriteriaMet()) return 0;

		double randomNum = ((double)rand() / (double)(RAND_MAX));
		// if (targetSeqNumber == 2) prob_block_change = 0.02;  // constant probability at each trial. Results in a Geometric distribution with mean = 1/p

		ReportData1(1947, randomNum*100, (millis()-stateMachineStartTime));
		if (randomNum > prob_block_change) return 0;

		Session_DO.off();
		// writeParameters();
		ReportData(999, AnglePressVar.sessionNumber, AnglePressVar.numSessOnTarget);
		ReportData1(998, AnglePressVar.target*100, (millis()-stateMachineStartTime));
		ReportData1(9971, AnglePressVar.lower*100, (millis()-stateMachineStartTime));
		ReportData1(9972, AnglePressVar.upper*100, (millis()-stateMachineStartTime));
		delayHK(10);
		ReportData(996, AnglePressVar.numNormTrials, AnglePressVar.numNorm_goodDist_goodAngTrials);
		ReportData(995, AnglePressVar.numNormGoodDistTrials, AnglePressVar.numNormGoodAngTrials);
		ReportData(994, AnglePressVar.numofMiniClampTrials, AnglePressVar.numofRewardedMiniClampTrials);
		delayHK(10);
		ReportData(993, AnglePressVar.numOfBlockClampTrials, AnglePressVar.numRewardedBlockClampTrials);
		ReportData(9931, numOfNormTrialsBeforeBlockClamp, numOfBlockClampTrials);
		if (AnglePressVar.blockClampSeqNumber <= numOfBlockClamps){
			SessionBlockClampRewardProb = rewardProbBlockClamp[AnglePressVar.blockClampSeqNumber - 1];
		}
		ReportData1(992, int(SessionBlockClampRewardProb*100), int(rewardProbMiniClamp*100));
		delayHK(10);
		ReportData1(991, AnglePressVar.trialCounter, (millis()-stateMachineStartTime));
		ReportData1(990, AnglePressVar.NoToneButRewardCounter, AnglePressVar.ToneButNoRewardCounter);
		ReportData1(989, block_num_in_session, (millis()-stateMachineStartTime));
		delayHK(10);
		ReportData1(62, 1, (millis()-stateMachineStartTime));

		block_num_in_session++;
		// Find the next session's parameters:
		// updateBoundaries();
		updateTarget();

		// resetSession();  // resetSession after updating target and boundaries but before blockClamp
		// resetBlockClamp();
		// blockClamp();

		// Write next session's parameters:
		// writeAnglePressConfig();

		return 1;
	}
	else {
		return 0;
	}
}

// findTrueStartIdx() and traverseTrajectory() moved to SpecificFunctions.h
// (shared with the press-tier machines). See README.md Tag 011 /
// CHANGELOG.md (2026-09-15).

int circularSignedDiff(int idx2, int idx1) {
    int diff = idx2 - idx1;
    if (diff > TRAJ_BUFFER_SIZE / 2) diff -= TRAJ_BUFFER_SIZE;
    if (diff < -TRAJ_BUFFER_SIZE / 2) diff += TRAJ_BUFFER_SIZE;
    return diff;
}

void AnglePressMachine() {
	srand(millis());
	AnglePressVar.sessionNumber++;
	if(AnglePressVar.sessionNumber == 1){
		requestAnglePressConfig();
	}
	// Initialize state machine:
	resetSession();  // resetSession after updating target and boundaries but before blockClamp
	resetBlockClamp();
	blockClamp();

	RunStartANDEndStateMachine(&startStateMachine);
	InitializeStateMachine();
	// createAnalogFile();
	analogSetup();
	Serial.println("I, starting new block");
	saveAnalogData = true;

	Session_DO.on();

	// Initialization of variables:
	dist_thresh_mm = dist_factor*lever_max_mm;		// Minimum press distance in mm
	int camOff = 2;	 				//is used to turn OFF the camera if it was turned ON during the press
	int delayStart;					//is used to run the 5s loop. These loops are run after each joystick release till stateStop
	bool press;						//is true when a press is detected
	int xStart;						//to store the start time of a loop
	double max_dist = 0;				//denotes the bottoming distance of joystick
	double max_dist_mm = 0;				//denotes the bottoming distance of joystick
	double speed = 0;					//
	double new_dist = 0;
	double prev_dist = 0;
	int quietCount = 0;
	double max_speed = 0;				//stores maximum speed achieved in the movement in mm/s
	double max_speed_mms = 0;
    int max_speed_idx = 0;
    bool is_max_speed_before_detect = false;

	int quickest_time;				//stores the time at which maximum speed was achieved
	double voltageY;					//is the binary voltage value used to get instantaneous voltageY or some function over them
	// bool prevInterruptFlag;		//is used to store the previous value of InterruptFlag which is toggled every time an interrupt is run to collect //analog data. See //analogInterruptHandler() in HardwareClass.cpp
	// int ticks = 0;					//is used to run the while loop averaging Voltages which is used in speed calculation

	// double voltX[interruptCycles+1];  	// Initialize vector with fixed length to store interruptCycles+1 values of voltages
	// double voltY[interruptCycles+1];
	// double sumVoltX[interruptCycles+1];
	// double sumVoltY[interruptCycles+1];
	// int reward = 0;
	// bool tone = false;

	// If session number is changed based on on number of trials within the 40 min:
	bool shouldRestart = false;

	//For angle calculations:
	// double num = 0; 				// for angle computations
	// double denom = 0.01; 				// for angle computationsis used to run the while loop averaging Voltages which is used in speed calculation
	double angle = 0;
	double endPointAngle = 0;
	double startPointAngle = 0;
	double maxSpeedAngle = 0;
	// double x_mm = 0;
	// double y_mm = 0;
	//For analog reads:
    JoystickX.anReadAvg(32);		//32 denotes how many values are being averaged together to smoothen the data by Teensy
	JoystickY.anReadAvg(32);
	//11x is used to denote the start of a stateMachine
	ReportData(110, AnglePressVar.sessionNumber, AnglePressVar.numSessOnTarget);
	ReportData1(111, BinToVolt(origin_x)*1000, BinToVolt(JoystickX.binValue)*1000);    //10X and 11X are used to denote the start of a StateMachine
	ReportData1(112, BinToVolt(origin_y)*1000, BinToVolt(JoystickY.binValue)*1000);
	delayHK(10);
	ReportData(113, (origin_y - ai_threshold)*lever_max_mm*100/lever_max_bits, dist_thresh_mm*100);  //multiply numbers by 100 to increase precision
	ReportData(114, vthresh*lever_max_mm*1000/lever_max_bits, interruptCycles);   // print vthresh in mm/s. The 1000 multiplication is to convert it to mm/s from mm/ms
	ReportData(115, lever_max_bits, lever_max_mm);
	delayHK(10);
	ReportData1(116, AnglePressVar.target*100, (millis()-stateMachineStartTime));
	ReportData1(1171, AnglePressVar.lower*100, (millis()-stateMachineStartTime));
	ReportData1(1172, AnglePressVar.upper*100, (millis()-stateMachineStartTime));

	if (AnglePressVar.blockClampSeqNumber <= numOfBlockClamps){
		SessionBlockClampRewardProb = rewardProbBlockClamp[AnglePressVar.blockClampSeqNumber - 1];
	}
	ReportData1(118, SessionBlockClampRewardProb*100, rewardProbMiniClamp*100);
	ReportData1(119, ToneButNoReward*100, NoToneButReward*100);
	ReportData1(120, miniClampOff, blockClampOff);
	ReportData1(121, block_num_in_session, (millis()-stateMachineStartTime));
	//Run auxillary functions:
	// prevSessionNumber = AnglePressVar.sessionNumber;

	// if (prevSessionNumber != AnglePressVar.sessionNumber) {
	// }

	while (1) {
		HouseKeeping();
		if (checkAnglePressStateStop()) break;

		waitForInterrupt();
		voltageY = JoystickY.binValue;  				// get instantenous data
		if (voltageY > origin_return_threshold) {					// Check if Joystick has been released by the Rats
			// Re-initialize variables in each press:
			// delayHK(20); // wait 10 ms to stabilize the joystick in place. No presses are detected here.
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

			// num = 0;
			// denom = 0;

			int currX=0, currY=0;
			int prevX=0, prevY=0;

		    // added on 19/05/2026 by AM
		    // Used for trajectory prior to press detection
			int detectIdx = 0;
			int bottomIdx = 0;
			int trueStartIdx = 0;
			// bool trajectoryCaptured = false;
			int trialBufferX[TRAJ_BUFFER_SIZE];
			int trialBufferY[TRAJ_BUFFER_SIZE];
			int trialBufferT[TRAJ_BUFFER_SIZE];

			while (millis() - delayStart < trial_check_loop_time) {
				waitForInterrupt();
				voltageY = JoystickY.binValue;  						// get instantanous data
				if (voltageY < ai_threshold) { 							// check if below threshold

					// trajHead always points to NEXT insertion slot. Get the latest written value by -1
					detectIdx = (trajHead - 1 + TRAJ_BUFFER_SIZE) % TRAJ_BUFFER_SIZE;;
					// trajectoryCaptured = false;
					GPIOOutDO.on();
					// diagnostic: pairs with the 21,1 line emitted by GPIOOutDO.on() so dropped .dat lines are detectable
					ReportData(63, 1000, millis()-stateMachineStartTime);
					ReportData(64, AnglePressVar.trialCounter, millis()-stateMachineStartTime);
					AnglePressVar.trialCounter++;
					press = true;
					xStart = millis();
					camOff = 0;

					// initialise the first values of x and y positions
					prevX = JoystickX.binValue;
					prevY = JoystickY.binValue;
					// x_mm = (int)((prevX-origin_x)*(lever_max_mm*100/lever_max_bits));
					// y_mm = (int)((prevY-origin_y)*(lever_max_mm*100/lever_max_bits));
					// ReportData(194, x_mm, y_mm);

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

					    // report position
					    // x_mm = (int)((currX - origin_x) * (lever_max_mm * 100 / lever_max_bits));
					    // y_mm = (int)((currY - origin_y) * (lever_max_mm * 100 / lever_max_bits));
					    // ReportData(194, x_mm, y_mm);

					    // bottom detection
					    if (speed <= vthresh) {
					    	quietCount++;
					    	// consecutive quite samples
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

								// trajectoryCaptured = true;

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

					    // regression accumulators (unchanged logic)
					    // num   += (currX - origin_x) * (currY - origin_y);
					    // denom += pow((origin_y - currY), 2);

					    // shift state
					    prevX = currX;
					    prevY = currY;
					    prev_dist = new_dist;
					}

					// get the regression line angle and end point angle
					angle = traverseTrajectory(trueStartIdx, bottomIdx, trialBufferX, trialBufferY);
					// angle = computeAngle(num, denom);
					endPointAngle = computeAngle(currX - origin_x, currY - origin_y);
					ReportData1(177, angle*100, millis()-stateMachineStartTime);
					ReportData1(178, endPointAngle*100, millis()-stateMachineStartTime);

					// print trajectory in dat file
					// int printIdx = trueStartIdx;
					// while(printIdx != bottomIdx) {
					// 	ReportData1(194, trialBufferX[printIdx], trialBufferY[printIdx]);
					// 	printIdx++;
					// 	if (printIdx >= TRAJ_BUFFER_SIZE) printIdx = 0;
					// }

					break;		 //break when a press = true
				}  // if (voltageY < ai_threshold) block
			}  // while (millis() - delayStart < trial_check_loop_time) loop

		if (press == true) { 				// reward is computed only if the Joystick bottomed
			bool good_distance = report_goodDistance(max_dist_mm, dist_thresh_mm);
			bool good_angle = report_goodAngle(angle, AnglePressVar.lower, AnglePressVar.upper);
			int trialType = give_trialType_AnglePress();

			if (abs(trialType) == 3) {
				give_normal_reward_AnglePress(good_distance, good_angle, angle);
			}
			else {
				give_clamp_reward_AnglePress(trialType, good_distance);
			}

			// Check if the session number should be changed based on on number of trials within the 40 min:
			if (changeBlockNumber()) {
				shouldRestart = true;
				saveAnalogData = false;
				break;
			}
		}
		}   // if(voltageY > origin_return_threshold) section
		if (camOff==0) {
			// -1 because trialCounter was incremented just after the matching
			// (64, N) line at press start -- both markers must report the same
			// N for the 64/74 pair to bracket one press.
			ReportData(74, AnglePressVar.trialCounter - 1, millis()-stateMachineStartTime);
			ReportData(63, 2000, millis()-stateMachineStartTime);
			GPIOOutDO.off();
			// diagnostic: pairs with the 21,0 line emitted by GPIOOutDO.off()
			camOff=1;
		}
	} // while(true) loop

	// If session number is changed based on on number of trials within the 40 min:
	if (shouldRestart == true){
		shouldRestart = false;
		AnglePressMachine();
	}
}

#endif
