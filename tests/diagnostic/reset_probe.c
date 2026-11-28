/* Linked only into the native fatal-reset test target. */
#include "qpc.h"
void st_probe_fault(void){Q_onError("reset_probe",77);}
