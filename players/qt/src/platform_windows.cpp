#include "platform.h"

#include <windows.h>

void platformKeepAwake() { SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED); }
QString platformBoard() { return {}; }
QMargins platformObscured(const QWindow *) { return {}; }
void platformToBackground() {}
bool platformAllowsArguments() { return true; }
