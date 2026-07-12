#ifndef BOARD_LED_H
#define BOARD_LED_H

#include <stdbool.h>
#include "main.h"

/* The local .ioc initializes both LED pins low; low is treated as OFF. */
#define LED_STATUS_ACTIVE_LEVEL     GPIO_PIN_SET
#define LED_ERROR_ACTIVE_LEVEL      GPIO_PIN_SET

void BoardLeds_Init(void);
void BoardLeds_AllOff(void);
void LedStatus_Set(bool on);
void LedError_Set(bool on);
void LedStatus_Toggle(void);
void BoardLeds_StartupBlink(void);
void BoardLeds_Task(void);

#endif /* BOARD_LED_H */
