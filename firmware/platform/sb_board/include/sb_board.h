/*
 * sb_board.h - the main board, as the firmware sees it. EVERY pin number,
 * resistor ratio and bus speed is here and nowhere else.
 *
 * Source: hardware/main-board/design/architecture.md: section 3 (pins),
 * section 4 (display connector), section 8 (firmware rules, named F1 to F14
 * below). The board has not been built. When the schematic is drawn, compare
 * it with this file line by line.
 */
#ifndef SB_BOARD_H
#define SB_BOARD_H

/* ---- USB-C current sense -------------------------------------------- */
/* CC pin -> 100 k -> ADC pin (100 nF) -> 100 k -> ground: the ADC sees half.
 * Never enable a pull or an output on these two pins (F3). */
#define SB_PIN_CC1 1 /* ADC1 channel 0 */
#define SB_PIN_CC2 2 /* ADC1 channel 1 */
#define SB_CC1_ADC_CHANNEL 0
#define SB_CC2_ADC_CHANNEL 1
#define SB_CC_DIVIDER_NUM 2 /* CC millivolts = pin millivolts * NUM / DEN */
#define SB_CC_DIVIDER_DEN 1
/* GPIO1 and GPIO2 pull low for 60 us at power-up and empty the capacitor:
 * no reading before this (F1). */
#define SB_CC_SETTLE_MS 30
/* At the ADC pin. Under the level, or less than the dead band above it, is a
 * 500 mA source (F1). */
#define SB_CC_DECIDE_PIN_MV 328
#define SB_CC_DEAD_BAND_PIN_MV 15

/* ---- display: ST7789VI on SPI2, 240 x 320 ---------------------------- */
/* Take the names from here, not from the panel: in SPI mode the panel's DCX
 * pin is the clock and its WRX pin is data/command (section 4). */
#define SB_PIN_LCD_SCLK 12
#define SB_PIN_LCD_MOSI 11
#define SB_PIN_LCD_CS 10
#define SB_PIN_LCD_DC 13
#define SB_PIN_LCD_RESET 14
#define SB_PIN_LCD_SDO 41 /* the panel's ID (F9) */
#define SB_PIN_LCD_TE 42  /* not used yet */
/* Datasheet: a write clock cycle is at least 16 ns (62.5 MHz). */
#define SB_LCD_CLOCK_HZ (40 * 1000 * 1000)
/* and a read cycle at least 150 ns (6.67 MHz). */
#define SB_LCD_READ_CLOCK_HZ (4 * 1000 * 1000)
#define SB_PIN_BACKLIGHT 38 /* gate of the backlight switch, high = on */
#define SB_BACKLIGHT_PWM_HZ 25000 /* F10: at least 20 kHz */

/* ---- speaker: MAX98357A on I2S --------------------------------------- */
#define SB_PIN_I2S_BCLK 4
#define SB_PIN_I2S_LRCLK 5
#define SB_PIN_I2S_DOUT 6
#define SB_PIN_AMP_SD_MODE 47 /* low = off; high = on, left channel */
/* Not GPIO39: its pull-up in reset would switch the amplifier on. */
/* Datasheet: 7.5 ms at most from SD_MODE high to sound. */
#define SB_AMP_WAKE_MS 8
/*
 * Loudest output, in percent of digital full scale (F7: at most 1.5 W on
 * average; the power budget counts 1.49 W into 6.8 ohm, and twice that at the
 * peak). A sine of 1.49 W in 6.8 ohm has a peak of 4.50 V. Digital full scale
 * is a peak of 7.68 V: 2.1 dBV + 12.6 dB, the highest gain in the datasheet
 * with GAIN_SLOT at ground. 4.50 / 7.68 = 58.6 %. This bounds the peak as
 * well as the average.
 */
#define SB_AUDIO_CEILING_PCT 58
/* On a weak source a sound starts this much later: the frame that brought the
 * payment has been answered on the air by then, and the note about the sound
 * and the new picture are written (F2). */
#define SB_WEAK_AUDIO_DELAY_MS 100

/* ---- keypad: 4 x 4, no diodes ---------------------------------------- */
/* Rows are open-drain and only ever pulled low (F8). Columns have external
 * 2.2 k pull-ups; every line has 49.9 ohm in series. */
#define SB_PINS_KEY_ROWS { 7, 8, 9, 15 }
#define SB_PINS_KEY_COLS { 16, 17, 21, 40 }

/* ---- other ------------------------------------------------------------ */
/* UART0 (console header): 43 TX, 44 RX. USB: 19, 20. GPIO0: boot strap.
 * Never touch 3, 45, 46 (straps). Spare: 18, 39, 48. 35, 36, 37 are lost with
 * an octal-PSRAM module. */

/* ---- limits on a weak USB source (UP-008): PAPER VALUES --------------- */
/* Set again when a board can be measured. F2: backlight at most 25 %, sound
 * about 8 dB down (40 % of the amplitude is -8.0 dB). */
#define SB_WEAK_BACKLIGHT_PCT 25
#define SB_WEAK_VOLUME_PCT 40
#define SB_WEAK_WIFI_DBM 13
#define SB_FULL_WIFI_DBM 20
/* After a restart caused by low voltage the limits go down further. */
#define SB_BROWNOUT_BACKLIGHT_PCT 15
#define SB_BROWNOUT_VOLUME_PCT 25

/* ---- eFuse key blocks -------------------------------------------------- */
/*
 *   KEY0  Secure Boot digest 0 (the signing key)
 *   KEY1  flash encryption, first half   } burnt by the bootloader at the
 *   KEY2  flash encryption, second half  } first start, into free blocks
 *   KEY3  device key K_dev  (HMAC_UP, read-protected)
 *   KEY4  NVS encryption    (HMAC_UP, read-protected)
 *   KEY5  Secure Boot digest 1 (the spare signing key)
 * KEY5 cannot hold a flash-encryption key on the ESP32-S3 (ESP-IDF
 * SOC_EFUSE_BLOCK9_KEY_PURPOSE_QUIRK), so the spare digest goes there. It
 * must be burnt on the bench: at the first start ESP-IDF revokes every
 * digest slot that is still empty.
 *
 * eFuses are written only with radio, sound and backlight off (F4). Never burn
 * EFUSE_STRAP_JTAG_SEL: GPIO3 floats (F5). The other fuses of F5 are burnt on
 * the bench; the firmware does not check them.
 */
#define SB_EFUSE_KEY_DEVICE 3
#define SB_EFUSE_KEY_NVS 4 /* also CONFIG_NVS_SEC_HMAC_EFUSE_KEY_ID */

#endif /* SB_BOARD_H */
