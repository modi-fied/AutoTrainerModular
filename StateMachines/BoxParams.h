#ifndef _BoxParams_h
#define _BoxParams_h

/*
Per-box/per-animal parameters used by AnglePressMachine.h and
SpecificFunctions.h. Kept in its own file, copied per box and never
overwritten by a code update, so that AnglePressMachine.h and
SpecificFunctions.h themselves can be copied byte-for-byte between boxes
without ever touching calibration values, task parameters, or tone timing.
See README.md Tag 010 / CHANGELOG.md (2026-09-15).
*/

// ---- AnglePressMachine.h: target sequence (per-animal task) ----
// double targetSeq[10] = {0.00, 3.96, -12.98, -7.40, 8.10, -3.05, 5.73, 14.97, -3.47, -15.40};  // Sequence of target angles (in degrees)
// double targetSeq[11] = {-25.00, -20.00, -15.00, -10.00, -5.00, 0.00, 5.00, 10.00, 15.00, 20.00, 25.00};
double targetSeq[2] = {-20.00, 10.00};  // Sequence of target angles (in degrees)
// double targetSeq[2] = {-15, 15};  // Sequence of target angles (in degrees)

// ---- AnglePressMachine.h: block-change / target-change tuning ----
double boundWidth = 5.00;
int MAX_NUM_BLOCK_CHANGES = 1;
int MIN_NUM_TRIALS_IN_BLOCK = 100;
double prob_block_change = 0.0075;  // constant probability at each trial. Results in a Geometric distribution with mean = 1/p
double dist_factor = 0.40;

// ---- SpecificFunctions.h: tone timing ----
int unsigned toneDelay = 150;					// delay between press bottom and tone
int unsigned toneDuration = 250;			// tone duration in ms

// ---- SpecificFunctions.h: reward/tone-mismatch probabilities ----
double ToneButNoReward = -0.05;				// The probability reward computed as 1, tone appearing but no Reward
double NoToneButReward = -0.05;				// The probability that a reward will appear without tone
double probabilistic_reward = 0.10;			// The probability that a reward will appear without tone

// ---- SpecificFunctions.h: mini-clamp / block-clamp settings ----
int miniClampOff = 0;
double miniClampProb = 0.05;            	// Probability that the given trial is a miniclamp trial
double rewardProbMiniClamp = 0.5;           // Reward probability for mini-clamps.
int blockClampOff = 1;
int numOfBlockClamps = -1;
double rewardProbBlockClamp[3] = {0.10, 0.35, 0.75};    // Reward probability in block clamps

// ---- SpecificFunctions.h: reward-delivery timing/count ----
int maxRewardCounter = 200;	// Proceed to next statemachine if reward counter exceeds maxRewardCounter.
bool RAND_PULSES = false;
int maxRewDelay = 50;						// min delay between first lick and reward/no-reward
int minRewDelay = 50;						// max delay between first lick and reward/no-reward

#endif
