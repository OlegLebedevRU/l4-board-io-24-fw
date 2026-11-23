#ifndef MODBUS_DEVICE_H
#define MODBUS_DEVICE_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Binds the minimal Modbus RTU register map (plan Р­С‚Р°Рї 14 / PR10) to the board
 * subsystems: channel pulse state machine, DI service, DIP address, reset
 * reason and fault flags. Command registers are validated here and translated
 * into channel-service requests; the parser never touches power GPIO directly.
 *
 * CMD_RESULT codes (docs/.../09-protocol.md):
 *   0 = accepted/ok, 1 = busy, 2 = bad channel, 3 = fault,
 *   4 = duration exceeded MAX_PULSE_MS.
 */

#define MODBUS_RESULT_OK            (0U)
#define MODBUS_RESULT_BUSY          (1U)
#define MODBUS_RESULT_BAD_CHANNEL   (2U)
#define MODBUS_RESULT_FAULT         (3U)
#define MODBUS_RESULT_SEQ_CONFLICT  (5U)
#define MODBUS_RESULT_OVER_MAX      (4U)

/* Initialise the register model. node_address is the latched DIP address. */
void ModbusDevice_Init(uint8_t node_address);

/*
 * Drain complete RTU frames from the RS-485 transport, process them and send
 * responses. Non-blocking: intended to be called once per main-loop pass. Never
 * starts a pulse itself - it only forwards validated requests to the channel
 * service. Must not run inside an ISR.
 */
void ModbusDevice_Poll(void);

/* Uptime source hook (seconds). Wraps the HAL tick; overridable for tests. */
uint32_t ModbusDevice_UptimeSeconds(void);

#endif /* MODBUS_DEVICE_H */
