#ifndef _DistancePressMachine_
#define _DistancePressMachine_

#include <math.h>
#include <algorithm>
#include <string>
#include <vector>
#include <cstdlib> // for rand and srand
// #include <ctime>   // for srand

using namespace std;

///// Set DistancePress Parameters that remain unchanged throughout training: 

// General task variables 
int defNormTrials;                      // Default number of normal trials 
int defProbTrials;                      // Default number of probabilistic trials 
// int sessionNumber = 0;					// Number of sessions so far
int prevSessionNumber = -1;				// Previous session number 

// Boundary update related variables 
bool newtargetBoundaryUpdate = false;   // turn it to true; force updates boundaries whenever target is updated
double percentileTarget = 25;           // Percentile to shift 
bool shaping = true;                    // to shape reward boundaries (true) or not (false)
double minRewarded = 0.30;              // Minimum percentage rewarded, otherwise make easier 
double maxRewarded = 0.40;              // Maximum percentage rewarded, otherwise make harder 

// Probabilistic reward trial variables 
int blockJitter;                        // 
double rewardProbBlockClamp[3] = {0.10, 0.35, 0.75};    // Reward probability in block clamps
// double rewardProbMiniClamp = 0.5;                		// Reward probability for mini-clamps. 
bool randomReward = true;              				 	// Random reward on or off. If off, no max limit on trials per session. 
// int blockClampSessOrder[8] = {1, 2, 3, 4, 5, 6, 7, 8};	// Session number order for the block-clamp sessions, it is reset once the blockClampSequence has reached the end. 
// double miniClampProb = 0.05;            // Probability that the given trial is a miniclamp trial 
double SessionBlockClampRewardProb = 0;
int numOfBlockClamps = 3;
// int blockClampOff = 1;
// int miniClampOff = 0;

// Target update related variables 
double targetSeq[5] = {9.00,15.00,6.00,12.00,18.00};  // Sequence of target distance (in mm) 
//double targetSeq[2] = {8.00, 15.00};  // Sequence of target distance (in mm) 
double boundThreshJump = 1;          // Minimum distance between target and boundary for target jump (in mm)
double max_allowed_upper_bound = lever_max_mm - 3;
double min_allowed_lower_bound = ai_threshold * (double)lever_max_mm/lever_max_bits + 3;

//Changed from original 2.30 degrees.
int minNumberOfTrials = 50;              // Minimum number of normal trials for boundary update           
int minNumberOfTrialsForSession = 5;	// Minimum number of normal trials for sessNumOnTarget change
int maxSessionsOnTarget = 20;           // Maximum number of sessions on the same target 
int targetSeqNumber = 0; 				// Target sequence index
int countTargetChange = 0;				// Value 1 on Target change else 0

// Press parameters 
double dist_factor = 0.70;
// int dist_thresh = dist_factor*lever_max_bits;		// Minimum press distance 
// int half_press = 0.50*lever_max_bits;	// Half press distance 

void setDefaultParameters(){
	targetSeqNumber = 0;
	DistancePressVar.target = targetSeq[targetSeqNumber];
	DistancePressVar.upper = DistancePressVar.target + 4;
	DistancePressVar.lower = DistancePressVar.target - 4;
	DistancePressVar.blockClampSeqNumber = 4;
	DistancePressVar.numSessOnTarget = 1;
	DistancePressVar.blockClampIndex = 1;

	int newBlockClampSessOrder[] = {1, 2, 3, 4, 5, 6, 7, 8}; // Define a new array with the desired values
	// Assign the values to the DistancePressVar.blockClampSessOrder array
	for (int i = 0; i < 8; i++) {
    	DistancePressVar.blockClampSessOrder[i] = newBlockClampSessOrder[i];
	}

	ReportData(-786, 0, millis() - stateMachineStartTime);
	return;
}

// Compute angular distance for all the normal, completed, non-probabilistic trials from the previous session to the target. 
// Pick percentileTarget percentile distance as the location of the new reward boundaries 
void updateBoundaries() { 
	// commented the below code as in the first session either the anglePressConfig is read or setdefaultparameters()
	// if (DistancePressVar.numSessOnTarget == 1) {
	// 	DistancePressVar.lower = DistancePressVar.target - 20; 		// updates lower bound
	// 	DistancePressVar.upper = DistancePressVar.target + 20; 		// updates upper bound
	// 	return;
	// }

	// Target zone not updated due to insufficient normal trials in the previous session 
	if (DistancePressVar.numNormTrials <= minNumberOfTrials) { 
		ReportData(222222,1,millis()-stateMachineStartTime);
		return; 
	}
	
	// Expand the target zone in case of poor performance
	if (((DistancePressVar.numNormGoodDistTrials*100/DistancePressVar.numNormTrials) < percentileTarget - 5)){
		int n = DistancePressVar.numNormTrials;
		double distances[n]; 
		for (int i = 0; i < DistancePressVar.numNormTrials; i++) {
			distances[i] = fabs(DistancePressVar.target - DistancePressVar.press_distances[i]);
		} 
		sort(distances, distances+n); 
		int percentileTargetIndex = (int)round(n * percentileTarget/100);				//get the 35th percentile of distances
		DistancePressVar.lower = DistancePressVar.target - distances[percentileTargetIndex]; // updates lower bound
		DistancePressVar.upper = DistancePressVar.target + distances[percentileTargetIndex]; // updates upper bound
		ReportData(222222,2,millis()-stateMachineStartTime);
		return;
	}
	
	// Shrink the target zone in case of poor performance
	if (((DistancePressVar.numNormGoodDistTrials*100/DistancePressVar.numNormTrials) > percentileTarget + 5)){	
		int n = DistancePressVar.numNormTrials;
		double distances[n]; 
		for (int i = 0; i < DistancePressVar.numNormTrials; i++) {
			distances[i] = fabs(DistancePressVar.target - DistancePressVar.press_distances[i]);
		} 
		sort(distances, distances+n); 
		int percentileTargetIndex = (int)round(n * percentileTarget/100);				//get the 35th percentile of distances
		
		double new_lower_bound = DistancePressVar.target - distances[percentileTargetIndex];
		double new_upper_bound = DistancePressVar.target + distances[percentileTargetIndex];

		// updates lower bound for next session
		if (new_lower_bound <= min_allowed_lower_bound){
			DistancePressVar.lower = min_allowed_lower_bound;
		}
		else{
			DistancePressVar.lower = new_lower_bound;
		}

		// updates upper bound for next session
		if (new_upper_bound >= max_allowed_upper_bound){
			DistancePressVar.upper = max_allowed_upper_bound;
		}
		else{
			DistancePressVar.upper = new_upper_bound;
		}

		ReportData(222222,3,millis()-stateMachineStartTime);
		return;
	}
}

void updateBoundariesAsymmetrically(DistancePressStruct &var) {
	// Target zone not updated due to insufficient normal trials in the previous session 
	if (var.numNormTrials <= minNumberOfTrials) { 
		ReportData(222222,1,millis()-stateMachineStartTime);
		return; 
	}
	
	// Identify the trials which have lesser press_dist than target
	size_t n = var.numNormTrials;
	double distances[n];
	for (int i = 0; i < var.numNormTrials; i++) {
		distances[i] = (var.target - var.press_distances[i]);
	} 

    std::vector<double> pos_distances;
    std::vector<double> neg_distances;

    // Separate distances into positive and negative
    for (size_t i = 0; i < n; ++i) {
        if (distances[i] > 0) {
            pos_distances.push_back(distances[i]);
        } else if (distances[i] < 0) {
            neg_distances.push_back(distances[i]);
        }
    }

    double range, within_range_count, percentage;
    int percentileTargetIndex;

    // Handle negative distances
    if (!neg_distances.empty()) {
        range = var.target - var.lower;
        within_range_count = 0;

        for (double dist : neg_distances) {
            if (fabs(dist) <= fabs(range)) {
                within_range_count++;
            }
        }
        percentage = (within_range_count / neg_distances.size()) * 100.0;

        if (percentage < 30 || percentage > 40) {
            std::vector<double> abs_neg_distances(neg_distances.size());
            std::transform(neg_distances.begin(), neg_distances.end(), abs_neg_distances.begin(), [](double x) { return fabs(x); });

            // Sort absolute values and find 35th percentile
            std::sort(abs_neg_distances.begin(), abs_neg_distances.end());
            percentileTargetIndex = static_cast<int>(round(abs_neg_distances.size() * percentileTarget / 100.0)) - 1;
            var.lower = var.target - abs_neg_distances[percentileTargetIndex];
        }
    }

    // Handle positive distances
    if (!pos_distances.empty()) {
        range = var.upper - var.target;
        within_range_count = 0;

        for (double dist : pos_distances) {
            if (dist <= range) {
                within_range_count++;
            }
        }
        percentage = (within_range_count / pos_distances.size()) * 100.0;

        if (percentage < 30 || percentage > 40) {
            std::vector<double> abs_pos_distances(pos_distances.size());
            std::transform(pos_distances.begin(), pos_distances.end(), abs_pos_distances.begin(), [](double x) { return fabs(x); });

            // Sort absolute values and find 35th percentile
            std::sort(abs_pos_distances.begin(), abs_pos_distances.end());
            percentileTargetIndex = static_cast<int>(round(abs_pos_distances.size() * percentileTarget / 100.0)) - 1;
            var.upper = var.target + abs_pos_distances[percentileTargetIndex];
        }
    }
}

//update the mean target location
void updateTarget() {
	//1* If session number is 1, assign the target as first element of the targetSeq
	// Commented this as we are reading first session's reading from file
	// if (DistancePressVar.sessionNumber==1){
	// 	ReportData(111111, 0, millis()-stateMachineStartTime);
	// 	DistancePressVar.target=targetSeq[0]; // setting target for session number 1
	// }

	//2* Change target only if the number of sessions on a same target are more than 40 or the angle boundary is shorter than +-2.3
	if ((DistancePressVar.numSessOnTarget >= maxSessionsOnTarget) || (DistancePressVar.upper - DistancePressVar.lower <= 2.0*boundThreshJump) ){
		if((DistancePressVar.numSessOnTarget >= maxSessionsOnTarget)) 
			ReportData(111111,4,millis()-stateMachineStartTime); 
		else 
			ReportData(111111,1,millis()-stateMachineStartTime);

		targetSeqNumber++;
		if (targetSeqNumber >= (static_cast<int>(sizeof(targetSeq)/sizeof(targetSeq[0])))) {
			targetSeqNumber = 0; 
		}

		DistancePressVar.target = targetSeq[targetSeqNumber];
			
		// Strategy-1:
		// 1. Update boundaries to 35% percent reward rate with the new target. 
		// 2. But if last session has less than minNumberOfTrials, set it to +-5. 
		// 2.1. This may happen only when DistancePressVar.numSessOnTarget >= maxSessionsOnTarget condition is met
		if(DistancePressVar.numNormTrials <= minNumberOfTrials){
			DistancePressVar.lower = DistancePressVar.target - 5; 		// updates lower bound
			DistancePressVar.upper = DistancePressVar.target + 5; 		// updates upper bound
		}
		else {
			updateBoundaries();
			// updateBoundariesAsymmetrically(DistancePressVar);
		}
		
		countTargetChange = 1;   //store if the target has been changed now
	}
	
	//3* If the target has not changed and sufficient trials have passed, increase Session on the same target by 1
	if ((DistancePressVar.numNormTrials> minNumberOfTrialsForSession) && (countTargetChange == 0)){ 
		DistancePressVar.numSessOnTarget++;
		ReportData(111111,2,millis()-stateMachineStartTime);
	}
	
	// 4* If the target has changed, reset session on same target to 0
	if (countTargetChange == 1){ 
		ReportData(111111,3,millis()-stateMachineStartTime);
		DistancePressVar.numSessOnTarget = 1;
		countTargetChange = 0;	// again reset TargetChange Count to 0 since new target has just been assigned.
	}
	return; 
}


int give_trialType_DistancePress(){
	double randomNum; 
	int trialType;  // trialType = 1 blockClamp, 2 for miniClamp, and 3 for normal

	// 1* check whether the session contains block clamp. If it contains block clamp, check if it satisfies the trial number criteria. 
	// There are no miniClamps during blockClamps
	if ((DistancePressVar.blockClampSeqNumber <= numOfBlockClamps) \
		&& (DistancePressVar.trialCounter > DistancePressVar.numOfNormTrialsBeforeBlockClamp) \
		&& (DistancePressVar.trialCounter <= (DistancePressVar.numOfBlockClampTrials + DistancePressVar.numOfNormTrialsBeforeBlockClamp))) {	 
		// The trial is a blockClamp
		if (blockClampOff == 0) trialType = 1;  
		if (blockClampOff == 1) trialType = 3;  // If block clamps are set to off, the trial is a normal trial

	}


	// 2* else the trial is otside a block clamp. Next we will check for miniClamps
	else {  		
		// 2.1* Check if the previous trial was a miniclamp trial
		if (DistancePressVar.prevMiniClamp == DistancePressVar.trialCounter - 1) {  		
			// 2.1.1* Check if 3 miniClamp trials have just completed. If yes, end the miniClamp.
			if (DistancePressVar.trialCounter - DistancePressVar.miniclampStart == 3) { 
				DistancePressVar.miniclampStart = -4;  // End the miniClamp
				DistancePressVar.prevMiniClamp = -4; 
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
				DistancePressVar.miniclampStart = DistancePressVar.trialCounter;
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


bool report_goodAngle_DistancePress(double angle){
	bool good_angle;
	good_angle = true;
	/*
	Insert check criteria if needed. For now, it always returns good_angle = true
	*/
	return good_angle;
}


bool report_goodDistance_DistancePress(double press_distance){
	// press_distance should be in mm
	bool good_distance;

	// Convert distance from bits to mm
	// double press_dist_mm = press_distance * (lever_max_mm/lever_max_bits);
	//add the press_distance mm to the list

	if((DistancePressVar.upper >= press_distance) && (press_distance >= DistancePressVar.lower)){
		ReportData(63, 9, millis()-stateMachineStartTime);  // (63, 7) will denote normal trials whose press angle meets reward criteria
		good_distance = true;
		DistancePressVar.goodDistanceCounter++;
	}
	else{
		ReportData(63, -9, millis()-stateMachineStartTime);  // (63, -7) will denote normal trials whose press angle does not meet reward criteria
		good_distance = false;
	}

	return good_distance;
}

void give_normal_reward_DistancePress(bool good_distance, bool good_angle, double press_distance){
	double randomNum;
	bool tone = true;
	bool reward = true;
	int reward_pulses = waterPulses;

	DistancePressVar.press_distances[DistancePressVar.numNormTrials] = press_distance; 
	DistancePressVar.numNormTrials++;

	if ((good_distance == true) && (good_angle == true)){
		ReportData(63, 3, millis()-stateMachineStartTime);				//(63, 3) will denote valid normal trial
		DistancePressVar.numNormGoodDistTrials++;
		reward = true;  // default value of reward in case on valid presses
		// Whether tone should be present
		randomNum = ((double)rand() / (double)(RAND_MAX));
		if (randomNum <= NoToneButReward) {
			tone = false;
			ReportData(63, 1002, millis()-stateMachineStartTime);
			waitForLick(tone, reward, reward_pulses);
		}
		else{
			tone = true;
			ReportData(63, 1001, millis()-stateMachineStartTime);
			reward_pulses = get_rand_num_pulses();  // get the number of pulses to be delivered
			if (reward_pulses == 0) {
				DistancePressVar.ToneButNoRewardCounter++;
			}
			ToneRewardLick(tone, reward, reward_pulses);
		}
	}

	else{
		ReportData(63, -3, millis()-stateMachineStartTime);				//(63, 3) will denote invalidnormal trial
		reward = false;  // default value of reward in case on invalid presses
		// Whether tone should be present
		randomNum = ((double)rand() / (double)(RAND_MAX));
		double randomNum1 = ((double)rand() / (double)(RAND_MAX));
		if (randomNum <= ToneButNoReward) {
			tone = true;
			ReportData(63, 1003, millis()-stateMachineStartTime);
			DistancePressVar.ToneButNoRewardCounter++;
			ToneRewardLick(tone, reward, reward_pulses);  // reward is false
		}
		else {
			tone = false;
			// whether reward should be given
			if (randomNum1 <= NoToneButReward) {
				// reward on invalid presses 5% of the times
				reward = true;
				DistancePressVar.NoToneButRewardCounter++;
				reward_pulses = waterPulses;
				ReportData(63, 1002, millis()-stateMachineStartTime);
				waitForLick(tone, reward, reward_pulses);
			}
			else{
				// no reward
				ReportData(63, 1004, millis()-stateMachineStartTime);
				waitForLick(tone, reward, reward_pulses);
			}
		}
	}
}

void give_clamp_reward_DistancePress(int trialType){
	double randomNum; 
	bool tone;
	bool reward;
	int reward_pulses = waterPulses;

	// miniclamp trialType is 2
	if(trialType == 2){
		DistancePressVar.numofMiniClampTrials++;
		DistancePressVar.prevMiniClamp = DistancePressVar.trialCounter; // update previous miniClamp to current trial

		// Give probabilistic reward as per the miniClamp rewardProb
		randomNum = ((double)rand() / (double)(RAND_MAX));
		if (randomNum <= rewardProbMiniClamp) {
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
		randomNum = ((double)rand() / (double)(RAND_MAX));

		// Give reward based on the probability for that blockClampSeqNumber
		if(randomNum <= rewardProbBlockClamp[DistancePressVar.blockClampSeqNumber - 1]) {
			ReportData(63, 1, millis()-stateMachineStartTime);							//(63, 1) will denote rewarded block clamp trials
			DistancePressVar.numProbRewardedTrials++;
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
	if ((DistancePressVar.blockClampSeqNumber <= numOfBlockClamps) && (blockClampOff == false)) { 
		DistancePressVar.numOfNormTrialsBeforeBlockClamp = (rand() % 51) + 50; 
		DistancePressVar.numOfBlockClampTrials = (rand() % 51) + 50; // Number of block-clamp trials vary from 50 to 100
	}
	else{
		DistancePressVar.numOfNormTrialsBeforeBlockClamp = 1000; 
		DistancePressVar.numOfBlockClampTrials = 0; // Number of block-clamp trials vary from 50 to 100
	}
	return; 
}

//randomly assign 3 blockClamp out of 8 sessions
void resetBlockClamp() {
	if ((DistancePressVar.blockClampIndex == 8)) {
		//  || (DistancePressVar.sessionNumber == 1) Removed this as I am reading the sequence from params file.
		
		// Shuffle the block clamp order by using Fisher-Yates (or Knuth) shuffle algorithm
	    // Seed the random number generator
		// std::srand(static_cast<unsigned int>(std::time(nullptr)));

    	for (int i = 7; i > 0; i--) {
        	int j = std::rand() % (i + 1); // Generate a random index between 0 and i
        	std::swap(DistancePressVar.blockClampSessOrder[i], DistancePressVar.blockClampSessOrder[j]); // Swap the elements at indices i and j
    	}
		DistancePressVar.blockClampIndex = 1; 
	}

	else { 
		DistancePressVar.blockClampIndex++;
	}
	DistancePressVar.blockClampSeqNumber = DistancePressVar.blockClampSessOrder[DistancePressVar.blockClampIndex - 1];
	ReportData(1379, DistancePressVar.blockClampSeqNumber, DistancePressVar.blockClampIndex);
	return; 
}

// Resets the session variables
void resetSession() { 
 	DistancePressVar.numProbRewardedTrials = 0;            
 	DistancePressVar.numNormGoodDistTrials = 0;			   	 
 	DistancePressVar.numOfBlockClampTrials = 0;
 	DistancePressVar.numOfNormTrialsBeforeBlockClamp = 0;
 	DistancePressVar.numofMiniClampTrials = 0;                 
 	DistancePressVar.trialCounter = 0;                      
 	DistancePressVar.prevMiniClamp = -4;                    
 	DistancePressVar.miniclampStart = -4;                    
 	DistancePressVar.numNormTrials = 0;	
 	DistancePressVar.goodDistanceCounter = 0;	
 	SessionBlockClampRewardProb = 0;		
 	DistancePressVar.numofRewardedMiniClampTrials = 0;   
 	DistancePressVar.NoToneButRewardCounter = 0;
 	DistancePressVar.ToneButNoRewardCounter = 0;
}

void writeDistancePressConfig() {
	Serial.println("ClearAnglePressConfig,");
	Serial.print("X,target="); Serial.print(DistancePressVar.target); Serial.println();
	delayHK(10);
	Serial.print("X,targetSeqNumber="); Serial.print(targetSeqNumber); Serial.println();
	delayHK(10);
	Serial.print("X,upper="); Serial.print(DistancePressVar.upper); Serial.println();
	delayHK(10);
	Serial.print("X,lower="); Serial.print(DistancePressVar.lower); Serial.println();
	delayHK(10);
	Serial.print("X,blockClampSeqNumber="); Serial.print(DistancePressVar.blockClampSeqNumber); Serial.println();
	delayHK(10);
	Serial.print("X,numSessOnTarget="); Serial.print(DistancePressVar.numSessOnTarget); Serial.println();
	delayHK(10);
	Serial.print("X,blockClampIndex="); Serial.print(DistancePressVar.blockClampIndex); Serial.println();
	delayHK(10);
	Serial.print("X,blockClampSessOrder=");
	for (int i = 0; i < 8; i++) {
	    Serial.print(DistancePressVar.blockClampSessOrder[i]);
	    if (i < 7) {
	        Serial.print(", "); // Add a comma and space unless it's the last element
	    }
	}
	Serial.println();
	delayHK(10);
	Serial.print("X,end="); Serial.print(now()); Serial.println();
	Serial.println("I,...written distance.config");
	return;
}

int readDistancePressConfig(const String& receivedLine) {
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
            DistancePressVar.target = variableValue.toFloat(); return 0;
        } else if (variableName.equals("targetSeqNumber")) {
            targetSeqNumber = variableValue.toInt();
            DistancePressVar.target = targetSeq[targetSeqNumber]; return 0;
        } else if (variableName.equals("upper")) {
            DistancePressVar.upper = variableValue.toFloat(); return 0;
        } else if (variableName.equals("lower")) {
            DistancePressVar.lower = variableValue.toFloat(); return 0;
        } else if (variableName.equals("blockClampSeqNumber")) {
    		DistancePressVar.blockClampSeqNumber = variableValue.toInt(); return 0;
		} else if (variableName.equals("numSessOnTarget")) {
			DistancePressVar.numSessOnTarget = variableValue.toInt(); return 0;
		} else if (variableName.equals("blockClampIndex")) {
			DistancePressVar.blockClampIndex = variableValue.toInt(); return 0;
		} else if (variableName.equals("blockClampSessOrder")) {
            String valueList[8]; 
            // valueList = receivedLine.substring(equalsIndex + 1).split(',');
	        for (int i = 0; i < 8; i++) {
		        int commaIndex = variableValue.indexOf(',');
		        if (commaIndex != -1) {
		            valueList[i] = variableValue.substring(0, commaIndex);
		            variableValue = variableValue.substring(commaIndex + 1);
		        } else {
		            // This is the last element
		            valueList[i] = variableValue;
	        	}
        		// Convert the substring to an integer
        		DistancePressVar.blockClampSessOrder[i] = valueList[i].toInt(); return 0;
    		}
        } else if (variableName.equals("end")) {
			return 1;
        } else {
        	Serial.print("I,...Unexpected entry in distancePress.config: '"); Serial.print(receivedLine); Serial.println("'");
			return 2;
        } 

    }
    Serial.print("I,...'=' not found in the line in distancePress.config: '"); Serial.print(receivedLine); Serial.println("'");
	return 2;
}

void requestDistancePressConfig(){
    int readFlag = 0;
    unsigned long timeoutDuration = 5000; // Set a timeout of 5 seconds (adjust as needed)
    unsigned long start_time = millis();
    beginSerialConfigRead();  // serialEvent() must not take bytes from the config lines
    Serial.println("RequestDataFromPi,");
    Serial.println("I,...start reading data from distancePress.config");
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

        // Pass the received line to the readDistancePressConfig function
        // Serial.print("I,..."); Serial.println(receivedLine);

        readFlag = readDistancePressConfig(receivedLine);
        
        // if (readFlag == 0) {
        //     Serial.print("I,...");
        //     Serial.print(readFlag);
        //     Serial.println();
        // }
        if (readFlag == 1) {
            Serial.println("I,...distancePress.config readComplete");
            break;
        }
        if (readFlag == 2) {
            Serial.println("I,...distancePress.config not read due to unexpected entry");
            break;
        }
    }
    endSerialConfigRead();  // discard leftover config lines, then serialEvent() runs again

    if (readFlag != 1) {
        setDefaultParameters();
        Serial.print("E,...Error in reading the distancePress.config. Set default parameters. readFlag = ");
        Serial.println(readFlag);
    }

    return;
}

// Checks State Machine stateStop signal. If stateStop is true, then print end results and end the statemachine
int checkDistancePressStateStop(){
	if (stateStop) { 
		Session_DO.on();
		delay(1000);
		Session_DO.off();	

		// writeParameters();
		ReportData(999, DistancePressVar.sessionNumber, (millis()-stateMachineStartTime));
		ReportData1(998, DistancePressVar.target*100, DistancePressVar.numSessOnTarget);
		ReportData1(9971, DistancePressVar.lower*100, (millis()-stateMachineStartTime));
		ReportData1(9972, DistancePressVar.upper*100, (millis()-stateMachineStartTime));
		delayHK(10);
		ReportData(996, DistancePressVar.numNormTrials, DistancePressVar.numNormGoodDistTrials); 
		ReportData(995, DistancePressVar.goodDistanceCounter, DistancePressVar.numProbRewardedTrials);
		ReportData(994, DistancePressVar.numofMiniClampTrials, DistancePressVar.numofRewardedMiniClampTrials);
		delayHK(10);
		ReportData(993, DistancePressVar.numOfBlockClampTrials, DistancePressVar.numOfNormTrialsBeforeBlockClamp);
		
		if (DistancePressVar.blockClampSeqNumber <= numOfBlockClamps){
			SessionBlockClampRewardProb = rewardProbBlockClamp[DistancePressVar.blockClampSeqNumber - 1];
		}
		ReportData1(992, int(SessionBlockClampRewardProb*100), int(rewardProbMiniClamp*100));
		ReportData1(991, DistancePressVar.trialCounter, (millis()-stateMachineStartTime));
		ReportData1(990, DistancePressVar.NoToneButRewardCounter, DistancePressVar.ToneButNoRewardCounter);
		delayHK(10);

		// Find the next session's parameters:
		updateBoundaries();
		// updateBoundariesAsymmetrically(DistancePressVar);
		updateTarget();
		
		// resetSession();  // resetSession after updating target and boundaries but before blockClamp
		// resetBlockClamp();				
		// blockClamp(); 

		// Write next session's parameters:
		writeDistancePressConfig();

		// prevSessionNumber = DistancePressVar.sessionNumber;
		// DistancePressVar.sessionNumber++;       //The session number is increased in DistancePressMachine()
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
int changeSessionNumber() {
	// if 50 normal trials have been done then change session number
	if (DistancePressVar.numNormTrials > minNumberOfTrials) {	
		ReportData(989, DistancePressVar.sessionNumber, (millis()-stateMachineStartTime));
		ReportData1(988, DistancePressVar.target*100, DistancePressVar.numSessOnTarget);
		ReportData1(9871, DistancePressVar.lower*100, (millis()-stateMachineStartTime));
		ReportData1(9872, DistancePressVar.upper*100, (millis()-stateMachineStartTime));
		delayHK(10);
		ReportData(986, DistancePressVar.numNormTrials, DistancePressVar.numNormGoodDistTrials); 
		ReportData(985, DistancePressVar.goodDistanceCounter, DistancePressVar.numProbRewardedTrials);
		ReportData(984, DistancePressVar.numofMiniClampTrials, DistancePressVar.numofRewardedMiniClampTrials);
		delayHK(10);
		ReportData(983, DistancePressVar.numOfBlockClampTrials, DistancePressVar.numOfNormTrialsBeforeBlockClamp);
		
		if (DistancePressVar.blockClampSeqNumber <= numOfBlockClamps){
			SessionBlockClampRewardProb = rewardProbBlockClamp[DistancePressVar.blockClampSeqNumber - 1];
		}
		ReportData1(982, int(SessionBlockClampRewardProb*100), int(rewardProbMiniClamp*100));

		ReportData1(981, DistancePressVar.trialCounter, (millis()-stateMachineStartTime));

		// prevSessionNumber = DistancePressVar.sessionNumber;
		// DistancePressVar.sessionNumber++;  // Increase session number by 1
		
		// Find the next session's parameters:
		updateBoundaries();
		// updateBoundariesAsymmetrically(DistancePressVar);
		updateTarget();

		// Write next session's parameters:
		writeDistancePressConfig();

		return 1;
	}
	else {
		return 0;
	}
}

void DistancePressMachine() { 
	DistancePressVar.sessionNumber++;
	if(DistancePressVar.sessionNumber == 1){
		requestDistancePressConfig();
	}
	// Initialize state machine:
	resetSession();  // resetSession after updating target and boundaries but before blockClamp
	resetBlockClamp();
	blockClamp(); 

	RunStartANDEndStateMachine(&startStateMachine);
	InitializeStateMachine(); 		
	createAnalogFile();

	Session_DO.on();
	delay(1000);
	Session_DO.off();	

	// Initialization of variables:
	// dist_thresh = dist_factor*lever_max_bits;  //update in each session wrt to the lever_max_bits obtained for that session. Ideally, should not change much.
	int camOff = 2;	 				//is used to turn OFF the camera if it was turned ON during the press
	int delayStart;					//is used to run the 5s loop. These loops are run after each joystick release till stateStop
	bool press;						//is true when a press is detected
	int xStart;						//to store the start time of a loop	
	double max_dist;				//denotes the bottoming distance of joystick in bits
	double max_dist_mm;				//denotes the bottoming distance of joystick in mm
	double speed;					//denotes the distance(t, t-1); t in ms
	double prev_dist;
	double new_dist;
	double max_speed;				//stores maximum speed achieved in the movement in mm/s
	int quickest_time;				//stores the time at which maximum speed was achieved
	volatile int voltageY;			//is the binary voltage value used to get instantaneous voltageY or some function over them
	// bool prevInterruptFlag;			//is used to store the previous value of InterruptFlag which is toggled every time an interrupt is run to collect //analog data. See //analogInterruptHandler() in HardwareClass.cpp 
	int ticks = 0;					//is used to run the while loop averaging Voltages which is used in speed calculation

	int voltX[interruptCycles+1];  	// Initialize vector with fixed length to store interruptCycles+1 values of voltages
	int voltY[interruptCycles+1];
	long int sumVoltX[interruptCycles+1];
	long int sumVoltY[interruptCycles+1];
	// int reward = 0;
	// bool tone = false;

	/* If session number is changed based on on number of trials within the 40 min: 
	bool shouldRestart = false;
	*/

	//For angle calculations:
	double num = 0; 				// for angle computations 
	double denom = 1; 				// for angle computationsis used to run the while loop averaging Voltages which is used in speed calculation
	double angle = 0;
	double endPointAngle = 0;
	//For analog reads:
    JoystickX.anReadAvg(32);		//32 denotes how many values are being averaged together to smoothen the data by Teensy
	JoystickY.anReadAvg(32);
	//11x is used to denote the start of a stateMachine
	ReportData(110, DistancePressVar.sessionNumber, millis()-stateMachineStartTime);
	ReportData1(111, BinToVolt(origin_x)*1000, BinToVolt(JoystickX.binValue)*1000);    //10X and 11X are used to denote the start of a StateMachine
	ReportData1(112, BinToVolt(origin_y)*1000, BinToVolt(JoystickY.binValue)*1000);
	delayHK(10);
	ReportData(113, ai_threshold, millis()-stateMachineStartTime);  // dist_thresh);
	ReportData(114, vthresh, interruptCycles);             
	ReportData(115, lever_max_bits, lever_max_mm);
	delayHK(10);
	ReportData1(116, DistancePressVar.target*100, DistancePressVar.numSessOnTarget);
	ReportData1(1171, DistancePressVar.lower*100, (millis()-stateMachineStartTime));
	ReportData1(1172, DistancePressVar.upper*100, (millis()-stateMachineStartTime));

	if (DistancePressVar.blockClampSeqNumber <= numOfBlockClamps){
		SessionBlockClampRewardProb = rewardProbBlockClamp[DistancePressVar.blockClampSeqNumber - 1];
	}
	ReportData1(118, SessionBlockClampRewardProb*100, rewardProbMiniClamp*100);
	ReportData1(119, ToneButNoReward*100, NoToneButReward*100);
	ReportData1(120, miniClampOff, blockClampOff);
	//Run auxillary functions:
	// prevSessionNumber = DistancePressVar.sessionNumber;
	
	// //parseParameters(); 			// Get parameters from previous session. Is this of no use now? I have deleted the empty function

	// if (prevSessionNumber != DistancePressVar.sessionNumber) {
	// }
	while (1) {
		HouseKeeping();
		if (checkDistancePressStateStop()) break;
		
		/* If session number is changed based on on number of trials within the 40 min:
		if (changeSessionNumber()) {
			shouldRestart = true;
			break;
		}
		*/

		waitForInterrupt();
		voltageY = JoystickY.binValue;  				// get instantenous data		
		if (voltageY > ai_threshold) {					// Check if Joystick has been released by the Rats
			// Re-initialize variables in each press:
			delayStart = millis();
			press = false;
			max_dist = 0.0;
			max_dist_mm = 0.0;
			max_speed = 0.0;
			quickest_time = 0;
			num = 0; 
			denom = 0;
			for (int i = 0; i <= interruptCycles; i++) {
				voltX[i] = 	0;
				voltY[i] = 	0;
				sumVoltX[i] = 0; 
				sumVoltY[i] = 0;
			}
			ticks = 0;

			while (millis() - delayStart < 5000) { 					
				waitForInterrupt();
				voltageY = JoystickY.binValue;  						// get instantanous data
				if (voltageY < ai_threshold) { 							// check if below threshold
					GPIOOutDO.on();
					ReportData(63, 1000, millis()-stateMachineStartTime);
					press = true;
					DistancePressVar.trialCounter++;
					xStart = millis();
					camOff = 0;
					
					//Store the initial values of voltages and their sum. V0, V1, V2 and S0, S1, S2
					//The last sum, i.e., S2 = V2 + V3 + V4 and hence the loop runs for double the interrupt cycles (here, 6) 
					
					while(ticks < 2*interruptCycles){
						waitForInterrupt();					// InterruptCycles = the #values to be averaged while calculating speed
						int temp_volt_x = JoystickX.binValue;
						int temp_volt_y = JoystickY.binValue;

						for (int i = 0; i < interruptCycles; i++) {
							if(i > ticks-interruptCycles && i <= ticks) {
								sumVoltX[i] += temp_volt_x;			// Add the voltage readings (How many = interruptCycles)
								sumVoltY[i] += temp_volt_y;
							}
						}
						if(ticks >= interruptCycles){
							voltX[ticks - interruptCycles] = temp_volt_x;
							voltY[ticks - interruptCycles] = temp_volt_y;
						}
						ReportData1(194, temp_volt_x, temp_volt_y);
						num += (temp_volt_x - origin_x) * (temp_volt_y - origin_y );
						denom += pow((origin_x - temp_volt_x), 2);
						ticks++;
					}
											
					while ((millis() - xStart) <= 500) { 			// 500ms timer 
						waitForInterrupt();
						//The last value of volt and sumVolt vectors is updated with the newest value
						voltX[interruptCycles] = JoystickX.binValue;
						voltY[interruptCycles] = JoystickY.binValue;
						sumVoltX[interruptCycles] =	sumVoltX[interruptCycles - 1] + voltX[interruptCycles] - voltX[0];		// Add the voltage readings (How many = interruptCycles) to take 
						sumVoltY[interruptCycles] =	sumVoltY[interruptCycles - 1] + voltY[interruptCycles] - voltY[0];
						
						prev_dist = sqrt(pow(sumVoltX[0]/interruptCycles - origin_x, 2) + pow(sumVoltY[0]/interruptCycles - origin_y, 2));
						new_dist = sqrt(pow(sumVoltX[interruptCycles]/interruptCycles - origin_x, 2) + pow(sumVoltY[interruptCycles]/interruptCycles - origin_y, 2));
						speed = new_dist - prev_dist;

						// speed = sqrt(pow(sumVoltX[interruptCycles] - sumVoltX[0], 2) + pow(sumVoltY[interruptCycles] - sumVoltY[0], 2));		//Speed calculation as time = 1ms
						if (speed > max_speed) {
							max_speed = speed;
							quickest_time = millis()-stateMachineStartTime;
						}
						ReportData1(194, voltX[interruptCycles], voltY[interruptCycles]);

						if (speed <= vthresh) { 						// check if Joystick has bottomed
							max_dist = sqrt(pow(origin_x - voltX[interruptCycles], 2) + pow(origin_y - voltY[interruptCycles], 2));
							max_dist_mm = (double)(max_dist*lever_max_mm)/lever_max_bits;		
							ReportData1(199, max_dist, millis()-stateMachineStartTime);
							ReportData1(1991, max_dist_mm*1000, millis()-stateMachineStartTime);
							ReportData(191, voltX[interruptCycles], millis()-stateMachineStartTime);	
							ReportData(192, voltY[interruptCycles], millis()-stateMachineStartTime);
							ReportData1(193, max_speed, quickest_time);
							break;
						}
						
						num += (voltX[interruptCycles] - origin_x) * (voltY[interruptCycles] - origin_y ); 			
						// denom += pow((origin_x - voltX[interruptCycles]), 2); 
						denom += pow((origin_y - voltY[interruptCycles]), 2); 

						//The  first element (oldest) of volt and sumVolt vectors is discarded and other elements are shifted leftwards such that V[i] = V[i+1]
						for (int i = 0; i < interruptCycles; i++) {
							voltX[i] = 	voltX[i + 1]; 
							voltY[i] = 	voltY[i + 1];
							sumVoltX[i] = 	sumVoltX[i + 1]; 
							sumVoltY[i] = 	sumVoltY[i + 1];
						}
					}   // while ((millis() - xStart) <= 500) loop
						
					// get the regression line angle and end point angle
					angle = computeAngle(num, denom);
					endPointAngle = computeAngle((sumVoltX[interruptCycles - 1]/interruptCycles - origin_x), (sumVoltY[interruptCycles - 1]/interruptCycles - origin_y)); // this is the angle between origin and bottoming point
					ReportData1(177, angle*100, millis()-stateMachineStartTime);
					ReportData1(178, endPointAngle*100, millis()-stateMachineStartTime);
					break;		 //break when a press = true
				}  // if (voltageY < ai_threshold) block
			}  // while (millis() - delayStart < 5000) loop
		
		if (press == true) { 				// reward is computed only if the Joystick bottomed
			bool good_distance = report_goodDistance_DistancePress(max_dist_mm);
			bool good_angle = report_goodAngle_DistancePress(angle);
			int trialType = give_trialType_DistancePress();

			if (abs(trialType) == 3) {
				give_normal_reward_DistancePress(good_distance, good_angle, max_dist_mm);
			}
			else {
				give_clamp_reward_DistancePress(trialType);
			}
		}
		}   // if(voltageY > ai_threshold) section
		if (camOff==0) {
			ReportData(63, 2000, millis()-stateMachineStartTime);
			GPIOOutDO.off();
			camOff=1;
		}			
	} // while(true) loop
	
	/* If session number is changed based on on number of trials within the 40 min:
	if (shouldRestart == true){
		shouldRestart = false;
		DistancePressMachine();
	}
	*/
}

#endif
