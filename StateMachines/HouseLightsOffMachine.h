#ifndef _HouseLightsOffMachine_h
#define _HouseLightsOffMachine_h

// -----------------------------------------   HouseLightsOffMachine
void HouseLightsOffMachine(){
    if (ligS.applied) {
        InitializeStateMachine();
    }

    lightsOff();

    if (ligS.applied) {
        EndCurrentStateMachine();
    }

    ligS.applied = true;
}

#endif
