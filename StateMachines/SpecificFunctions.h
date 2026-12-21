 /* 
This file has all the functions that are shared between the state machines. 
*/

#ifndef _SpecificFunctions_h
#define _SpecificFunctions_h

// Per-box tone timing and reward/clamp probabilities now live in
// BoxParams.h -- copied per box, never overwritten -- so this file can be
// copied byte-for-byte between boxes. See README.md Tag 010 / CHANGELOG.md
// (2026-09-15).
#include "BoxParams.h"

// Variables common to all the Joystick Press machines
int unsigned rewDelay = 0;   				// Unsigned random number for random delay in reward delivery after lick
int lickTime = 0;               			// Used in reward delay timer (ms)

// Compute angle in degrees as inverse tangent(num/denom)
double computeAngle(double num, double denom) {
	return atan(num/denom)*180.00000/M_PI;
}

// Shared press/bottom-detection timing, used by AnglePressMachine.h and the
// press-tier machines (see below). See README.md Tag 011 / CHANGELOG.md
// (2026-09-15).
int QUIET_SAMPLES_FOR_BOTTOM = 5;
unsigned long trial_check_loop_time = 5000;      // in ms -- how long to wait for a press before giving up on the trial
unsigned long bottom_detection_loop_time = 500;  // in ms -- position-averaging window once past the bottoming threshold

// Shared press-detection/bottom-detection trajectory helpers, used by
// AnglePressMachine.h and (as of 2026-09-15, see README.md Tag 011 /
// CHANGELOG.md) OneThirdPress/HalfPress/TwoThirdPress/FullPressMachine.h.
// Live here (rather than in AnglePressMachine.h, where they originated)
// because StateMachineHeaders.h includes the press-tier machines *before*
// AnglePressMachine.h -- a function only defined there wouldn't yet be
// declared when those files are compiled.

// Scans backward through the trajectory buffer from the press-detection
// point to find where the press actually started (a sustained "quiet"
// region before the joystick began moving), rather than using the raw
// detection instant -- see AnglePressMachine.h's original doc comment
// (moved here 2026-09-15) for the full rationale.
int findTrueStartIdx(
    int detectIdx,
    int* trialBufferX,
    int* trialBufferY,
    double &max_speed,
    int &max_speed_idx,
    bool &is_max_speed_before_detect
) {
    int idx1;
    int idx0;

    float x1, y1;
    float x0, y0;

    float r1, r0;

    float radialSpeed;

    const int quietSamplesRequired = 10;
    int quietCount = 0;

    for (int k = 1; k < MAX_ONSET_SEARCH; k++) {
        idx1 =
            (detectIdx - k + TRAJ_BUFFER_SIZE)
            % TRAJ_BUFFER_SIZE;

        idx0 =
            (idx1 - 1 + TRAJ_BUFFER_SIZE)
            % TRAJ_BUFFER_SIZE;

        x1 = trialBufferX[idx1];
        y1 = trialBufferY[idx1];

        x0 = trialBufferX[idx0];
        y0 = trialBufferY[idx0];

        float dx1 = x1 - origin_x;
        float dy1 = y1 - origin_y;

        float dx0 = x0 - origin_x;
        float dy0 = y0 - origin_y;

        r1 = sqrt(dx1*dx1 + dy1*dy1);
        r0 = sqrt(dx0*dx0 + dy0*dy0);

        radialSpeed = r1 - r0;

        // Track maximum radial speed
        if (radialSpeed > max_speed)
        {
            max_speed = radialSpeed;
            max_speed_idx = idx1;
            is_max_speed_before_detect = true;
        }

        if (y0 > origin_return_threshold) {

	        // Quiet region detection
	        if (radialSpeed < startRadialSpeedThresh) {
	            quietCount++;
	        }
	        else {
	            quietCount = 0;
	        }

	        // Sustained quiet region found
	        if (quietCount >= quietSamplesRequired) {
	            return (idx1 + quietSamplesRequired) % TRAJ_BUFFER_SIZE;
        	}
    	}
    }

    return detectIdx;
}

// Regression-line angle of the trajectory from startIdx to endIdx (see
// findTrueStartIdx() above for how startIdx is chosen).
double traverseTrajectory(int startIdx, int endIdx, int* trialBufferX, int* trialBufferY) {
    double angle = 0;
	double num = 0; 				// for angle computations
	double denom = 0.01; 				// for angle computationsis used to run the while loop averaging Voltages which is used in speed calculation

	int idx = startIdx;
    while (idx != endIdx)
    {
        float x = trialBufferX[idx];
        float y = trialBufferY[idx];

	    // regression accumulators (unchanged logic)
	    num   += (x - origin_x) * (y - origin_y);
	    denom += (origin_y - y) * (origin_y - y);

        idx++;

        if (idx >= TRAJ_BUFFER_SIZE)
        {
            idx = 0;
        }
    }
    angle = computeAngle(num, denom);
    return angle;
}

// Shared good-distance check (press_distance and dist_thresh_mm both in mm).
bool report_goodDistance(double press_distance, double dist_thresh_mm){
	bool good_distance;

	// Check press distance
	if (press_distance >= dist_thresh_mm){
		ReportData(63, 9, millis()-stateMachineStartTime);  // (63, 9) will denote normal trials with sufficient press distance
		good_distance = true;
	}
	else{
		ReportData(63, -9, millis()-stateMachineStartTime);  // (63, -9) will denote normal trials with insufficient press distance
		good_distance = false;
	}
	return good_distance;
}

// Shared good-angle check (angleLower/angleUpper in degrees), used by every
// state machine that checks press angle -- AnglePress passes its own
// per-session adaptive AnglePressVar.lower/upper; the press-tier machines
// (OneThird/Half/TwoThird/FullPress) pass a fixed -25/+25 window. See
// README.md Tag 011 / CHANGELOG.md (2026-09-15).
bool report_goodAngle(double angle, double angleLower, double angleUpper){
	bool good_angle;

	if ((angleUpper >= angle) && (angle >= angleLower)){
		ReportData(63, 7, millis()-stateMachineStartTime);  // (63, 7) will denote normal trials whose press angle meets reward criteria
		good_angle = true;
	}
	else{
		ReportData(63, -7, millis()-stateMachineStartTime);  // (63, -7) will denote normal trials whose press angle does not meet reward criteria
		good_angle = false;
	}
	return good_angle;
}

void waitForInterrupt() {
	int InterruptFlagNow = interruptFlag;
	while (interruptFlag == InterruptFlagNow) {
		// Detects if an interrupt has run. interruptFlag toggles everytime an interrupt runs
		// Wait till the flag toggles
	}
	return;
}

int get_rand_num_pulses() {
	if (RAND_PULSES == false)
		return waterPulses;

	int numPulses = waterPulses;
	double randomNum = ((double)rand() / (double)(RAND_MAX));
    if ((randomNum <= 0.05))  {
        numPulses = 0;
    }
    else if (randomNum <= 0.10)  {
        numPulses = waterPulses / 2;
    }
    else if(randomNum <= 0.15) {
        numPulses = waterPulses * 2;
    }
    else {
        numPulses = waterPulses;
    }
    return numPulses;
}

int ToneRewardLick(bool tone, bool reward, int numPulses = waterPulses) {
    delayHK(toneDelay);

    int lickStart = millis();
    bool noLickReport = false;
    bool lick_detected = false;
    bool tone_is_on = false;

    if (tone == true) {
        SpeakerPwdAO.on(50);
        RedLED_DO.on();
        tone_is_on = true;
        // delayHK(250);
        // SpeakerPwdAO.off(0);
        // RedLED_DO.off();
    }
	else {
		SpeakerUnRewAO.on(50); 
		tone_is_on = true;
		// delayHK(250);
		// SpeakerUnRewAO.off(0);
	}

    while ((millis() - lickStart) <= 5000) {
        if ((tone_is_on) && (millis() - lickStart) >= toneDuration) {
	    	if (tone == true) {
	    		SpeakerPwdAO.off(0);
	    		RedLED_DO.off();
	    	}
			else SpeakerUnRewAO.off(0);
			tone_is_on = false;
		}
        if ((!lick_detected) && (LickDI.isOn()) && (JoystickY.binValue>origin_return_threshold)) {
            // SpeakerUnRewAO.off(0);
        	LickDI.clear();
        	lick_detected = true;
        	lickTime = millis();
            ReportData(24, 11, lickTime - stateMachineStartTime);
            if (tone == true) rewDelay = random(minRewDelay,maxRewDelay); // Random delay of 0-300 ms in reward delivery
            else rewDelay = minRewDelay;
            delayHK(rewDelay);
            if (reward == true) GiveReward(numPulses);
        }

        if(!tone_is_on && lick_detected) {
        	return 1;
        }

        if (((millis() - lickStart) >= 5000) && (noLickReport == false)) {
            // SpeakerUnRewAO.off(0);
            ReportData(24, 12, millis() - stateMachineStartTime);
            noLickReport = true;
            return 0;
        }
    }
    // safety feature: turn off the tone and return 0
    if (tone_is_on) {
    	if (tone == true) {
    		SpeakerPwdAO.off(0);
    		RedLED_DO.off();
    	}
		else SpeakerUnRewAO.off(0);
		tone_is_on = false;
	}
	return 0;
}

int waitForLick(bool tone, bool reward, int numPulses = waterPulses) {
	delayHK(toneDelay);

	int xStart = millis(); 							//is used to run 500ms loop after a press is detected
	int lickStart = millis();				// used for ending the tone
	bool noLickReport = false;
	bool invalidPressReport = true;
	int voltageY;
	bool lick_detected = false;
	bool tone_is_on = false;

	if (tone == true) {
		SpeakerPwdAO.on(50);
		RedLED_DO.on();
		// delayHK(250);
		// SpeakerPwdAO.off(0); 
		// RedLED_DO.off();
		tone_is_on = true;
	}
	else {
		SpeakerUnRewAO.on(50); 
		// delayHK(250);
		// SpeakerUnRewAO.off(0);
		tone_is_on = true;
	}

	while ((millis() - xStart) <= 5000) { 			// 5s timeout 
        if ((tone_is_on) && (millis() - lickStart) >= toneDuration) {
	    	if (tone == true) {
	    		SpeakerPwdAO.off(0);
	    		RedLED_DO.off();
	    	}
			else SpeakerUnRewAO.off(0);
			tone_is_on = false;
		}
		if ((!lick_detected) && (LickDI.isOn()) && (JoystickY.binValue>origin_return_threshold)) { 						// break if animal licks the tube 
			// SpeakerUnRewAO.off(0);
			LickDI.clear();
			lick_detected = true;
			ReportData(24, 21, millis() - stateMachineStartTime);
			if (tone == true) rewDelay = random(minRewDelay,maxRewDelay); // Random delay of 0-300 ms in reward delivery
        	else rewDelay = minRewDelay;
            delayHK(rewDelay);
			if (reward == true) GiveReward(numPulses);
		}

		if(!tone_is_on && lick_detected) return 1;

		waitForInterrupt();
		voltageY = JoystickY.binValue;
		if (voltageY > origin_return_threshold) invalidPressReport = false;
		if (voltageY < ai_threshold) {
			xStart = millis(); 						// the lever has to be released for 5s in case of no lick		
			if (invalidPressReport == false) {
				invalidPressReport = true;
				ReportData(2425, 1, millis() - stateMachineStartTime);
			}
		}

		if(((millis() - xStart) >= 5000) && (noLickReport == false)) {
			// SpeakerUnRewAO.off(0);
			ReportData(24, 22, millis() - stateMachineStartTime);
			noLickReport = true;
			return 0;	
		}
	}
	return 0;
}

void lightsOn() {
	HouseRedDO.on();     // House lights off
	HouseGreenDO.on();
	HouseBlueDO.on();
	IRLightDO.off();      // Turn IR light on 
	CamLeftDO.off();     // Side camera lights off
	CamRightDO.off();
	return; 	
}

void lightsOff() {
	HouseRedDO.off();     // House lights off
	HouseGreenDO.off();
	HouseBlueDO.off();
	IRLightDO.on();      // Turn IR light on 
	CamLeftDO.off();     // Side camera lights off
	CamRightDO.off(); 
	return; 	
}


// Histogram bin width for clusterAxis() -- see README.md Tag 009 / CHANGELOG.md
// (2026-09-15). Half the existing drift-check SD tolerance (0.010V), in the
// same Volt-to-bin units used throughout this file.
double originClusterBinWidth = VoltToBin(0.005);

// Finds the single most-populated histogram bin in `data` (the dominant
// physical state during the sampling window) and writes the mean/SD of just
// the samples inside that bin to outMean/outSD -- ignoring any minority
// cluster (e.g. a press) mixed into the same window. O(n), no sort needed.
// See README.md Tag 009 / CHANGELOG.md (2026-09-15).
void clusterAxis(float* data, int size, float &outMean, float &outSD) {
	float minVal = data[0];
	float maxVal = data[0];
	for (int i = 1; i < size; i++) {
		if (data[i] < minVal) minVal = data[i];
		if (data[i] > maxVal) maxVal = data[i];
	}

	const int MAX_BINS = 500;  // guards binCounts[] against a wildly noisy read
	int numBins = (int)((maxVal - minVal) / originClusterBinWidth) + 1;
	if (numBins < 1) numBins = 1;
	if (numBins > MAX_BINS) numBins = MAX_BINS;

	int binCounts[MAX_BINS] = {0};
	for (int i = 0; i < size; i++) {
		int b = (int)((data[i] - minVal) / originClusterBinWidth);
		if (b < 0) b = 0;
		if (b >= numBins) b = numBins - 1;
		binCounts[b]++;
	}

	int modeBin = 0;
	for (int b = 1; b < numBins; b++) {
		if (binCounts[b] > binCounts[modeBin]) modeBin = b;
	}
	float binLow = minVal + modeBin * originClusterBinWidth;
	float binHigh = binLow + originClusterBinWidth;

	float sum = 0;
	int count = 0;
	for (int i = 0; i < size; i++) {
		if (data[i] >= binLow && data[i] < binHigh) {
			sum += data[i];
			count++;
		}
	}
	outMean = (count > 0) ? (sum / count) : data[0];

	float sumDev = 0;
	for (int i = 0; i < size; i++) {
		if (data[i] >= binLow && data[i] < binHigh) {
			sumDev += pow(data[i] - outMean, 2);
		}
	}
	outSD = (count > 0) ? sqrt(sumDev / count) : 0;
}

/*
The below function measures the voltage from the joystick and changes the origin
*/
struct CalibrationResults {
  float medianY;
  float standardDeviationY;
  float medianX;
  float standardDeviationX;
};

CalibrationResults calibOrigin() {
  CalibrationResults results;
  const int dataSize = 1000;
  float dataX[dataSize];
  float dataY[dataSize];

  for (int i = 0; i < dataSize; i++) {
  	waitForInterrupt();
    dataX[i] = JoystickX.binValue;
    dataY[i] = JoystickY.binValue;
  }

  // Histogram-clustered mean/SD per axis, not a whole-window mean/median/SD
  // -- robust to a press occurring partway through this ~1s sample window.
  // See README.md Tag 009 / CHANGELOG.md (2026-09-15).
  float clusterMeanX, clusterSDX, clusterMeanY, clusterSDY;
  clusterAxis(dataX, dataSize, clusterMeanX, clusterSDX);
  clusterAxis(dataY, dataSize, clusterMeanY, clusterSDY);

  // ReportData
  ReportData1(101, clusterMeanX, clusterSDX*100);
  ReportData1(102, clusterMeanY, clusterSDY*100);
  ReportData(103, clusterMeanX, clusterMeanY);

  // Set the results in the struct
  results.medianY = clusterMeanY;
  results.standardDeviationY = clusterSDY;
  results.medianX = clusterMeanX;
  results.standardDeviationX = clusterSDX;

  return results;
}


#endif