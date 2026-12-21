#ifndef _HouseLightsOnMachine_h
#define _HouseLightsOnMachine_h

// -----------------------------------------   HouseLightsOnMachine
void HouseLightsOnMachine(){
	
    if (ligS.applied){
        InitializeStateMachine();
    }
  
    lightsOn();

    if (ligS.applied){
        EndCurrentStateMachine();
    }

    ligS.applied = true;
}

#endif
