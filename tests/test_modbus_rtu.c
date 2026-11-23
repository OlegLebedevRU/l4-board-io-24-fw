/*
 * Host-side unit test for the Modbus RTU CRC-16 and PDU processor (no HAL).
 *
 * Build & run from tests/, e.g.:
 *   gcc -I../Core/Inc ../Core/Src/crc16.c ../Core/Src/modbus_rtu.c \
 *       test_modbus_rtu.c -o test_modbus_rtu
 *   ./test_modbus_rtu
 *
 * Exit code 0 = all cases passed; non-zero = failure count.
 */
#include "crc16.h"
#include "modbus_rtu.h"

#include <stdio.h>
#include <string.h>

static int failures;

static void expect_u32(const char *name, uint32_t got, uint32_t expected)
{
  if (got != expected)
  {
    printf("FAIL %-30s got=0x%08lX expected=0x%08lX\n", name,
           (unsigned long)got, (unsigned long)expected);
    failures++;
  }
  else
  {
    printf("ok   %-30s = 0x%08lX\n", name, (unsigned long)got);
  }
}

/* --- Mock register bank ------------------------------------------------- */

#define MOCK_REG_COUNT 8U
static uint16_t mock_regs[MOCK_REG_COUNT];
static int mock_commits;
static uint16_t mock_last_write_addr;

static bool mock_read(void *ctx, uint16_t address, uint16_t *value)
{
  (void)ctx;
  if (address >= MOCK_REG_COUNT)
  {
    return false;
  }
  *value = mock_regs[address];
  return true;
}

static uint8_t mock_validate(void *ctx, uint16_t address, uint16_t value)
{
  (void)ctx;
  if (address >= MOCK_REG_COUNT)
  {
    return MODBUS_EXC_ILLEGAL_ADDRESS;
  }
  if (value == 0xDEADU)
  {
    return MODBUS_EXC_ILLEGAL_VALUE;
  }
  return 0U;
}

static uint8_t mock_write(void *ctx, uint16_t address, uint16_t value)
{
  (void)ctx;
  mock_regs[address] = value;
  mock_last_write_addr = address;
  return 0U;
}

static void mock_commit(void *ctx)
{
  (void)ctx;
  mock_commits++;
}

static void append_crc(uint8_t *frame, uint16_t body_len)
{
  uint16_t crc = Crc16_Modbus(frame, body_len);
  frame[body_len] = (uint8_t)(crc & 0xFFU);
  frame[body_len + 1U] = (uint8_t)(crc >> 8);
}

int main(void)
{
  ModbusInterface iface;
  iface.node_address = 0x05U;
  iface.read_register = mock_read;
  iface.validate_write = mock_validate;
  iface.write_register = mock_write;
  iface.commit_write = mock_commit;
  iface.ctx = NULL;

  uint8_t resp[256];
  uint16_t rlen;

  /* 1. CRC known-answer from the protocol doc: "05 03 00 00 00 04" -> 45 8D. */
  {
    const uint8_t body[] = {0x05, 0x03, 0x00, 0x00, 0x00, 0x04};
    uint16_t crc = Crc16_Modbus(body, sizeof(body));
    expect_u32("doc CRC low byte", crc & 0xFFU, 0x45U);
    expect_u32("doc CRC high byte", (crc >> 8) & 0xFFU, 0x8DU);
  }

  /* 2. Read holding registers 0..3. */
  {
    mock_regs[0] = 0x4C34U;
    mock_regs[1] = 0x0100U;
    mock_regs[2] = 0x0102U;
    mock_regs[3] = 0x0100U;
    uint8_t req[8] = {0x05, 0x03, 0x00, 0x00, 0x00, 0x04};
    append_crc(req, 6U);
    rlen = Modbus_ProcessFrame(&iface, req, sizeof(req), resp, sizeof(resp));
    expect_u32("read len", rlen, 3U + 8U + 2U);
    expect_u32("read byte count", resp[2], 8U);
    expect_u32("read reg0 hi", resp[3], 0x4CU);
    expect_u32("read reg0 lo", resp[4], 0x34U);
    expect_u32("read reg2 hi", resp[7], 0x01U);
    expect_u32("read reg2 lo", resp[8], 0x02U);
    uint16_t crc = Crc16_Modbus(resp, (uint16_t)(rlen - 2U));
    expect_u32("read resp crc", (uint32_t)(resp[rlen - 2U] | (resp[rlen - 1U] << 8)), crc);
  }

  /* 3. Wrong node address -> no response. */
  {
    uint8_t req[8] = {0x06, 0x03, 0x00, 0x00, 0x00, 0x01};
    append_crc(req, 6U);
    rlen = Modbus_ProcessFrame(&iface, req, sizeof(req), resp, sizeof(resp));
    expect_u32("wrong addr silent", rlen, 0U);
  }

  /* 4. Corrupted CRC -> no response. */
  {
    uint8_t req[8] = {0x05, 0x03, 0x00, 0x00, 0x00, 0x01};
    append_crc(req, 6U);
    req[7] ^= 0xFFU;
    rlen = Modbus_ProcessFrame(&iface, req, sizeof(req), resp, sizeof(resp));
    expect_u32("bad crc silent", rlen, 0U);
  }

  /* 5. Illegal data address exception on read. */
  {
    uint8_t req[8] = {0x05, 0x03, 0x00, 0x06, 0x00, 0x04};
    append_crc(req, 6U);
    rlen = Modbus_ProcessFrame(&iface, req, sizeof(req), resp, sizeof(resp));
    expect_u32("read oob is exception", resp[1], 0x83U);
    expect_u32("read oob code", resp[2], MODBUS_EXC_ILLEGAL_ADDRESS);
    (void)rlen;
  }

  /* 6. Write single register, echo + commit. */
  {
    mock_commits = 0;
    uint8_t req[8] = {0x05, 0x06, 0x00, 0x02, 0x12, 0x34};
    append_crc(req, 6U);
    rlen = Modbus_ProcessFrame(&iface, req, sizeof(req), resp, sizeof(resp));
    expect_u32("write single len", rlen, 8U);
    expect_u32("write stored", mock_regs[2], 0x1234U);
    expect_u32("write echo addr", (uint32_t)((resp[2] << 8) | resp[3]), 0x0002U);
    expect_u32("write echo val", (uint32_t)((resp[4] << 8) | resp[5]), 0x1234U);
    expect_u32("write committed", (uint32_t)mock_commits, 1U);
  }

  /* 7. Write single illegal value -> exception, no commit. */
  {
    mock_commits = 0;
    uint8_t req[8] = {0x05, 0x06, 0x00, 0x02, 0xDE, 0xAD};
    append_crc(req, 6U);
    rlen = Modbus_ProcessFrame(&iface, req, sizeof(req), resp, sizeof(resp));
    expect_u32("write illegal is exc", resp[1], 0x86U);
    expect_u32("write illegal code", resp[2], MODBUS_EXC_ILLEGAL_VALUE);
    expect_u32("write illegal no commit", (uint32_t)mock_commits, 0U);
    (void)rlen;
  }

  /* 8. Write multiple registers, all-or-nothing + one commit. */
  {
    mock_commits = 0;
    uint8_t req[13] = {0x05, 0x10, 0x00, 0x00, 0x00, 0x02, 0x04,
                       0x00, 0x07, 0x00, 0x08};
    append_crc(req, 11U);
    rlen = Modbus_ProcessFrame(&iface, req, sizeof(req), resp, sizeof(resp));
    expect_u32("write multi len", rlen, 8U);
    expect_u32("write multi r0", mock_regs[0], 0x0007U);
    expect_u32("write multi r1", mock_regs[1], 0x0008U);
    expect_u32("write multi commit", (uint32_t)mock_commits, 1U);
    expect_u32("write multi echo cnt", (uint32_t)((resp[4] << 8) | resp[5]), 2U);
  }

  /* 9. Write multiple with a failing register commits nothing new. */
  {
    mock_commits = 0;
    mock_regs[0] = 0x1111U;
    uint8_t req[13] = {0x05, 0x10, 0x00, 0x00, 0x00, 0x02, 0x04,
                       0x00, 0x08, 0xDE, 0xAD};
    append_crc(req, 11U);
    rlen = Modbus_ProcessFrame(&iface, req, sizeof(req), resp, sizeof(resp));
    expect_u32("write multi fail exc", resp[1], 0x90U);
    expect_u32("first register preserved", mock_regs[0], 0x1111U);
    expect_u32("write multi no commit", (uint32_t)mock_commits, 0U);
    (void)rlen;
  }

  /* 10. Unsupported function -> illegal function exception. */
  {
    uint8_t req[8] = {0x05, 0x01, 0x00, 0x00, 0x00, 0x01};
    append_crc(req, 6U);
    rlen = Modbus_ProcessFrame(&iface, req, sizeof(req), resp, sizeof(resp));
    expect_u32("illegal function exc", resp[1], 0x81U);
    expect_u32("illegal function code", resp[2], MODBUS_EXC_ILLEGAL_FUNCTION);
    (void)rlen;
  }

  if (failures == 0)
  {
    printf("\nALL MODBUS-RTU TESTS PASSED\n");
  }
  else
  {
    printf("\n%d TEST(S) FAILED\n", failures);
  }
  return failures;
}
