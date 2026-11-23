#include "modbus_rtu.h"

#include "crc16.h"

#include <stddef.h>

/* Minimum RTU frame: address + function + CRC16. */
#define MODBUS_MIN_FRAME_LEN   (4U)
#define MODBUS_CRC_LEN         (2U)
#define MODBUS_EXCEPTION_FLAG  (0x80U)

static uint16_t Modbus_Read16(const uint8_t *p)
{
  return (uint16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
}

static void Modbus_Write16(uint8_t *p, uint16_t value)
{
  p[0] = (uint8_t)(value >> 8);
  p[1] = (uint8_t)(value & 0xFFU);
}

/* Append CRC (low byte first) and return the total frame length. */
static uint16_t Modbus_Finalize(uint8_t *resp, uint16_t body_len)
{
  uint16_t crc = Crc16_Modbus(resp, body_len);
  resp[body_len] = (uint8_t)(crc & 0xFFU);
  resp[body_len + 1U] = (uint8_t)(crc >> 8);
  return (uint16_t)(body_len + MODBUS_CRC_LEN);
}

static uint16_t Modbus_BuildException(uint8_t *resp, uint8_t address,
                                      uint8_t function, uint8_t exception)
{
  resp[0] = address;
  resp[1] = (uint8_t)(function | MODBUS_EXCEPTION_FLAG);
  resp[2] = exception;
  return Modbus_Finalize(resp, 3U);
}

static uint16_t Modbus_HandleRead(const ModbusInterface *iface,
                                  const uint8_t *req, uint16_t req_len,
                                  uint8_t *resp)
{
  uint8_t function = req[1];

  if (req_len != 8U)
  {
    return 0U; /* malformed: no reply */
  }

  uint16_t start = Modbus_Read16(&req[2]);
  uint16_t count = Modbus_Read16(&req[4]);

  if ((count == 0U) || (count > MODBUS_MAX_READ_REGISTERS))
  {
    return Modbus_BuildException(resp, iface->node_address, function,
                                 MODBUS_EXC_ILLEGAL_VALUE);
  }

  /* Validate the whole span before emitting any data. */
  for (uint16_t i = 0U; i < count; i++)
  {
    uint16_t value = 0U;
    if (!iface->read_register(iface->ctx, (uint16_t)(start + i), &value))
    {
      return Modbus_BuildException(resp, iface->node_address, function,
                                   MODBUS_EXC_ILLEGAL_ADDRESS);
    }
  }

  resp[0] = iface->node_address;
  resp[1] = function;
  resp[2] = (uint8_t)(count * 2U);
  for (uint16_t i = 0U; i < count; i++)
  {
    uint16_t value = 0U;
    (void)iface->read_register(iface->ctx, (uint16_t)(start + i), &value);
    Modbus_Write16(&resp[3U + (i * 2U)], value);
  }

  return Modbus_Finalize(resp, (uint16_t)(3U + (count * 2U)));
}

static uint16_t Modbus_HandleWriteSingle(const ModbusInterface *iface,
                                         const uint8_t *req, uint16_t req_len,
                                         uint8_t *resp)
{
  uint8_t function = req[1];

  if (req_len != 8U)
  {
    return 0U;
  }

  uint16_t address = Modbus_Read16(&req[2]);
  uint16_t value = Modbus_Read16(&req[4]);

  uint8_t exception = iface->validate_write(iface->ctx, address, value);
  if (exception == 0U)
  {
    exception = iface->write_register(iface->ctx, address, value);
  }
  if (exception != 0U)
  {
    return Modbus_BuildException(resp, iface->node_address, function, exception);
  }

  if (iface->commit_write != NULL)
  {
    iface->commit_write(iface->ctx);
  }

  /* Echo the request (address .. value). */
  resp[0] = iface->node_address;
  resp[1] = function;
  Modbus_Write16(&resp[2], address);
  Modbus_Write16(&resp[4], value);
  return Modbus_Finalize(resp, 6U);
}

static uint16_t Modbus_HandleWriteMultiple(const ModbusInterface *iface,
                                           const uint8_t *req, uint16_t req_len,
                                           uint8_t *resp)
{
  uint8_t function = req[1];

  if (req_len < 9U)
  {
    return 0U;
  }

  uint16_t start = Modbus_Read16(&req[2]);
  uint16_t count = Modbus_Read16(&req[4]);
  uint8_t byte_count = req[6];

  if ((count == 0U) || (count > MODBUS_MAX_WRITE_REGISTERS) ||
      (byte_count != (uint8_t)(count * 2U)) ||
      (req_len != (uint16_t)(7U + byte_count + MODBUS_CRC_LEN)))
  {
    return Modbus_BuildException(resp, iface->node_address, function,
                                 MODBUS_EXC_ILLEGAL_VALUE);
  }

  /* Validate every register; abort the whole transaction on the first failure so a
   * partially-applied command can never trigger a power action. */
  for (uint16_t i = 0U; i < count; i++)
  {
    uint16_t value = Modbus_Read16(&req[7U + (i * 2U)]);
    uint8_t exception = iface->validate_write(iface->ctx,
                                              (uint16_t)(start + i), value);
    if (exception != 0U)
    {
      return Modbus_BuildException(resp, iface->node_address, function,
                                   exception);
    }
  }

  for (uint16_t i = 0U; i < count; i++)
  {
    (void)iface->write_register(iface->ctx, (uint16_t)(start + i),
                                Modbus_Read16(&req[7U + i * 2U]));
  }
  if (iface->commit_write != NULL)
  {
    iface->commit_write(iface->ctx);
  }

  resp[0] = iface->node_address;
  resp[1] = function;
  Modbus_Write16(&resp[2], start);
  Modbus_Write16(&resp[4], count);
  return Modbus_Finalize(resp, 6U);
}

uint16_t Modbus_ProcessFrame(const ModbusInterface *iface,
                             const uint8_t *req, uint16_t req_len,
                             uint8_t *resp, uint16_t resp_capacity)
{
  if ((iface == NULL) || (iface->read_register == NULL) ||
      (iface->validate_write == NULL) || (iface->write_register == NULL) || (req == NULL) || (resp == NULL) ||
      (resp_capacity < 256U) || (req_len < MODBUS_MIN_FRAME_LEN))
  {
    return 0U;
  }

  uint8_t address = req[0];

  /* Only answer our own unicast address. Broadcast (0) carries separate safety
   * rules and is intentionally not acted upon in this minimal implementation. */
  if (address != iface->node_address)
  {
    return 0U;
  }

  /* Verify CRC before interpreting any field. */
  uint16_t received_crc = (uint16_t)(req[req_len - 2U] |
                                     ((uint16_t)req[req_len - 1U] << 8));
  uint16_t computed_crc = Crc16_Modbus(req, (uint16_t)(req_len - MODBUS_CRC_LEN));
  if (received_crc != computed_crc)
  {
    return 0U; /* silently drop, count handled by the transport/caller */
  }

  switch (req[1])
  {
    case MODBUS_FC_READ_HOLDING:
    case MODBUS_FC_READ_INPUT:
      return Modbus_HandleRead(iface, req, req_len, resp);

    case MODBUS_FC_WRITE_SINGLE:
      return Modbus_HandleWriteSingle(iface, req, req_len, resp);

    case MODBUS_FC_WRITE_MULTIPLE:
      return Modbus_HandleWriteMultiple(iface, req, req_len, resp);

    default:
      return Modbus_BuildException(resp, address, req[1],
                                   MODBUS_EXC_ILLEGAL_FUNCTION);
  }
}
