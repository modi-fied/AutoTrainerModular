#ifndef _HouseLightsOnToneWaterMachine_h
#define _HouseLightsOnToneWaterMachine_h

// -----------------------------------------   HouseLightsOnToneWaterMachine
void HouseLightsOnToneWaterMachine(){
    InitializeStateMachine();
    lightsOn();
    SpeakerPwdAO.on(50); 
    RedLED_DO.on();      // Tone on
    GiveReward(waterPulses);
    delayHK(250);             // total speaker ON time = 250ms + ((rewardTime + 60)*waterPulses)
    SpeakerPwdAO.off(0); 
    RedLED_DO.off();      // Tone off
    delayHK(1000);
    EndCurrentStateMachine();
}

#endif
