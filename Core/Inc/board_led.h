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

/* Runtime LED policy. Priority: reset-required dual blink, short-circuit
 * ERROR fast blink, then steady error and the STATUS pulse/heartbeat state. */
void BoardLeds_Task(bool pulse_active, bool error_active,
					bool short_circuit, bool reset_required);

#endif /* BOARD_LED_H */
