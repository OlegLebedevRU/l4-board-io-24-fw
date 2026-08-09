#ifndef LOCAL_TEST_H
#define LOCAL_TEST_H

#include <stdbool.h>

/*
 * Local (DIP=0000) functional test. One TEST press starts exactly one
 * non-blocking pass of normal opening pulses through physical channels 1..24.
 * Power sequencing and the independent timeout remain owned by channel_output.
 */
void LocalTest_Init(void);
bool LocalTest_Start(void);
void LocalTest_Task(void);
void LocalTest_Cancel(void);
bool LocalTest_IsBusy(void);

#endif /* LOCAL_TEST_H */
