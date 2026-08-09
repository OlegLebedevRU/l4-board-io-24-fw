#ifndef TIC10X24_H
#define TIC10X24_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Driver for the TIC10024-Q1 (primary) / TIC12400-Q1 (pin-compatible) 24-input
 * monitor on SPI1 with a single active-low INT_N (PA11/EXTI11) and EN/WAKE (PA8,
 * confirmed active-LOW on hardware -- see Tic_Configure() in tic10x24.c).
 *
 * Datasheet contract: docs/tic10024-spi-contract.md (TI SCPS268A).
 *   - 32-bit MSB-first SPI frame, <=4 MHz, SPI mode 1 (CPOL=0, CPHA=1).
 *   - Frame: bit31 R/W, bits30..25 addr, bits24..1 data, bit0 odd parity.
 *   - INT_N active-low, base EXTI edge = falling; released on CS rising after
 *     an INT_STAT read.
 *   - Device CRC = CCITT-16 (poly 0x1021, init 0xFFFF) over config regs.
 */

/* 6-bit register addresses (datasheet Table 9-3). */
typedef enum
{
  TIC_REG_DEVICE_ID    = 0x01,
  TIC_REG_INT_STAT     = 0x02,
  TIC_REG_CRC          = 0x03,
  TIC_REG_IN_STAT_MISC = 0x04,
  TIC_REG_IN_STAT_COMP = 0x05,
  TIC_REG_CONFIG       = 0x1A,
  TIC_REG_IN_EN        = 0x1B,
  TIC_REG_CS_SELECT    = 0x1C,
  TIC_REG_WC_CFG0      = 0x1D,
  TIC_REG_WC_CFG1      = 0x1E,
  TIC_REG_THRES_COMP   = 0x21,
  TIC_REG_INT_EN_CFG0  = 0x24
} TicRegister;

/* CONFIG (0x1A) bit fields used by the driver. */
#define TIC_CONFIG_RESET      (1UL << 0)
#define TIC_CONFIG_CRC_T      (1UL << 9)
#define TIC_CONFIG_POLL_EN    (1UL << 10)
#define TIC_CONFIG_TRIGGER    (1UL << 11)
#define TIC_CONFIG_INT_CONFIG (1UL << 12)

/* DEVICE_ID (0x01): MAJOR revision is bits 10..4; TIC10024-Q1 == 0x12. */
#define TIC_DEVICE_ID_MAJOR_SHIFT 4
#define TIC_DEVICE_ID_MAJOR_MASK  0x7FUL
#define TIC_DEVICE_ID_MAJOR_VALUE 0x12UL

/* INT_STAT (0x02) status bits (also mirrored as SO status flags). */
#define TIC_INT_STAT_POR       (1UL << 0)
#define TIC_INT_STAT_SPI_FAIL  (1UL << 1)
#define TIC_INT_STAT_PRTY_FAIL (1UL << 2)
#define TIC_INT_STAT_SSC       (1UL << 3)

/* Enable all 24 inputs (IN_EN_23..IN_EN_0). */
#define TIC_IN_EN_ALL 0x00FFFFFFUL

/*
 * Switch-to-GND bring-up values (datasheet SCPS268A §9.4.8-9.4.11, §10.2.2
 * design example; board wiring: docs/hardware-reference/.../06-digital-inputs.md
 * "замыкание контакта на землю", VS = +12V_INT).
 *
 *   CS_SELECT  = 0 for all 24 inputs -> Current Source (CSO). Required for
 *                switch-to-GND: current sources out of INx, a closed switch
 *                pulls INx to GND (low), an open switch floats INx high.
 *   WC_CFG0/1  = 10 mA (typ.) wetting current on every 2-input group (code
 *                0x4 per 3-bit field), auto-scale-to-2mA left ENABLED
 *                (reset default, bits 21/22 of WC_CFG1 = 0) since this board
 *                has no automotive-specific reason to disable it.
 *   THRES_COMP = 0 (2 V comparator threshold on every group, reset default).
 *                With 10 mA wetting current, a closed switch sits near GND
 *                and an open switch is pulled toward VS, both well clear of
 *                2 V, so the reset threshold is adequate and is written back
 *                explicitly rather than left implicit.
 */
#define TIC_CS_SELECT_ALL_SOURCE   0x000000UL
#define TIC_WC_CFG0_10MA_ALL       0x924924UL /* IN11..IN0 groups, 0x4 each   */
#define TIC_WC_CFG1_10MA_ALL       0x124924UL /* IN23..IN12 groups, 0x4 each */
#define TIC_THRES_COMP_ALL_2V      0x000000UL

typedef enum
{
  TIC_OK = 0,
  TIC_NOT_CONFIGURED,   /* driver not initialised / device not present */
  TIC_ERROR,
  TIC_CRC_ERROR,
  TIC_PARITY_ERROR,
  TIC_TIMEOUT
} TicStatus;

/* Event capture (datasheet-independent). */
void Tic_Init(void);
bool Tic_HasEvent(void);   /* true if INT_N asserted since last clear */
void Tic_ClearEvent(void);

/*
 * Device bring-up per contract: wait tINITIATION, verify DEVICE_ID, software
 * reset, enable all 24 inputs, continuous mode + static INT, TRIGGER=1.
 * Returns TIC_OK only when DEVICE_ID matches and read-back verifies.
 */
TicStatus Tic_Configure(void);
TicStatus Tic_VerifyConfiguration(void);
bool      Tic_IsConfigured(void);

/*
 * Bring-up diagnostics: which Tic_Configure()/Tic_VerifyConfiguration() step
 * last failed (0 = none / not attempted yet since Tic_Init()). Values are
 * stable across firmware revisions of this driver; see tic10x24.c for the
 * meaning of each non-zero code. Exposed over Modbus via REG_RESERVED_000F
 * until a dedicated diagnostics register is allocated.
 */
uint32_t Tic_GetConfigFailStage(void);

/* Register access (main-context only; each call is one 32-bit CS-low frame). */
TicStatus Tic_ReadRegister(TicRegister reg, uint32_t *data24);
TicStatus Tic_WriteRegister(TicRegister reg, uint32_t data24);

/* High-level helpers. */
/*
 * Tic_ReadInputs: 24-bit logical DI snapshot, already normalized at this
 * single hardware-boundary point so callers (di_service.c) never handle raw
 * TIC electrical polarity. IN_STAT_COMP bit=1 means "INx above threshold",
 * i.e. switch OPEN for this board's switch-to-GND wiring; the returned bit
 * is inverted so bit=1 means "switch closed to GND / DI active" (matches the
 * board's LED convention: LED lit == contact closed == DI 1..24 logical 1).
 */
TicStatus Tic_ReadInputs(uint32_t *inputs_24);          /* logical snapshot, closed=1 */
TicStatus Tic_ReadInterruptStatus(uint32_t *status);    /* reads+clears INT_STAT */
TicStatus Tic_ClearInterruptStatus(void);

/*
 * Pure, HAL-free protocol primitives (exposed for host-side unit tests).
 *   Tic_OddParityBit - odd-parity bit for a frame whose bit0 is 0.
 *   Tic_BuildFrame   - assembles a 32-bit frame incl. parity.
 *   Tic_CrcCcitt     - CCITT-16 (poly 0x1021, init 0xFFFF, no reflect, xorout 0).
 */
uint32_t Tic_OddParityBit(uint32_t frame_without_parity);
uint32_t Tic_BuildFrame(bool write, uint8_t addr6, uint32_t data24);
uint16_t Tic_CrcCcitt(const uint8_t *data, uint32_t len);

#endif /* TIC10X24_H */
