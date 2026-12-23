#pragma once
#ifdef __cplusplus
extern "C" {
#endif
void DriverBoard_EarlySafe(void);
void DriverBoard_Init(void);
void DriverBoard_Poll(void);
void DriverBoard_SerialIRQ(unsigned port);
__attribute__((noreturn)) void DriverBoard_Fatal(void);
#ifdef __cplusplus
}
#endif
