#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

void StartupClock_Begin(void);
void StartupClock_End(void);
bool StartupClock_TryHsiFallback(void);

#ifdef __cplusplus
}
#endif
