/*
 * sb_panel.c - Newhaven NHD-2.8-240320AF-CSXP-F (Sitronix ST7789VI), 4-wire
 * SPI. See sb_panel.h.
 *
 * The register values are the panel maker's own example (Newhaven datasheet
 * revision 11, pages 11 and 12), with one change: 0x3A is 0x55 (16 bits per
 * pixel, ST7789VI datasheet section 9.1.32) instead of 0x66 (18 bits), to
 * match the RGB565 strips. Delays are the longer of the two documents.
 */
#include "sb_panel.h"

#include <string.h>

#include "driver/gpio.h"
#include "driver/ledc.h"
#include "driver/spi_master.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sb_board.h"
#include "sb_ui.h"

static const char *TAG = "panel";
static spi_device_handle_t dev;

typedef struct {
    uint8_t cmd;
    uint8_t len;
    uint8_t data[14];
} step_t;

static const step_t setup_steps[] = {
    { 0x36, 1, { 0x40 } },                         /* MADCTL: RGB, turned by 180 degrees: tail up */
    { 0x3A, 1, { 0x55 } },                         /* COLMOD: 16 bits per pixel */
    { 0x21, 0, { 0 } },                            /* INVON: an IPS panel */
    { 0xB2, 5, { 0x0C, 0x0C, 0x00, 0x33, 0x33 } }, /* PORCTRL */
    { 0xB7, 1, { 0x35 } },                         /* GCTRL */
    { 0xBB, 1, { 0x2B } },                         /* VCOMS */
    { 0xC0, 1, { 0x2C } },                         /* LCMCTRL */
    { 0xC2, 2, { 0x01, 0xFF } },                   /* VDVVRHEN */
    { 0xC3, 1, { 0x11 } },                         /* VRHS */
    { 0xC4, 1, { 0x20 } },                         /* VDVS */
    { 0xC6, 1, { 0x0F } },                         /* FRCTRL2: 60 Hz */
    { 0xD0, 2, { 0xA4, 0xA1 } },                   /* PWCTRL1 */
    { 0xE0, 14, { 0xD0, 0x00, 0x05, 0x0E, 0x15, 0x0D, 0x37, 0x43, 0x47, 0x09, 0x15, 0x12, 0x16,
                  0x19 } }, /* PVGAMCTRL */
    { 0xE1, 14, { 0xD0, 0x00, 0x05, 0x0D, 0x0C, 0x06, 0x2D, 0x44, 0x40, 0x0E, 0x1C, 0x18, 0x16,
                  0x19 } }, /* NVGAMCTRL */
    { 0x2A, 4, { 0x00, 0x00, 0x00, 0xEF } },       /* CASET: columns 0 to 239 */
};

/* D/C is set by the transaction's user field, just before it starts. */
static void IRAM_ATTR before(spi_transaction_t *t)
{
    (void)gpio_set_level(SB_PIN_LCD_DC, (uint32_t)(uintptr_t)t->user);
}

static bool send(bool is_data, const void *bytes, size_t len)
{
    spi_transaction_t t = { .length = len * 8u, .user = (void *)(uintptr_t)(is_data ? 1 : 0) };

    if (len == 0u) {
        return true;
    }
    if (len <= sizeof t.tx_data) {
        t.flags = SPI_TRANS_USE_TXDATA;
        memcpy(t.tx_data, bytes, len);
    } else {
        t.tx_buffer = bytes;
    }
    return spi_device_transmit(dev, &t) == ESP_OK;
}

static bool command(uint8_t cmd, const uint8_t *data, size_t len)
{
    return send(false, &cmd, 1) && send(true, data, len);
}

static bool backlight_init(void)
{
    const ledc_timer_config_t timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = LEDC_TIMER_10_BIT,
        .timer_num = LEDC_TIMER_0,
        .freq_hz = SB_BACKLIGHT_PWM_HZ,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    const ledc_channel_config_t channel = {
        .gpio_num = SB_PIN_BACKLIGHT,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_0,
        .timer_sel = LEDC_TIMER_0,
        .duty = 0,
    };

    return ledc_timer_config(&timer) == ESP_OK && ledc_channel_config(&channel) == ESP_OK;
}

void sb_panel_backlight(uint8_t pct)
{
    uint32_t duty = pct >= 100u ? 1024u : (uint32_t)pct * 1024u / 100u;

    (void)ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, duty);
    (void)ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

/*
 * RDDID, command 04h: 8 bits out, one dummy clock, 24 bits back on SDO
 * (ST7789VI datasheet sections 8.4.5 and 9.1.3). The driver chip's default is
 * 85 85 52; the panel maker does not say what it programs, so any answer
 * counts. With no panel the pull-up on SDO reads as all ones.
 */
static bool read_id(void)
{
    const spi_device_interface_config_t cfg = {
        .command_bits = 8,
        .dummy_bits = 1,
        .clock_speed_hz = SB_LCD_READ_CLOCK_HZ,
        .mode = 0,
        .spics_io_num = SB_PIN_LCD_CS,
        .queue_size = 1,
        .flags = SPI_DEVICE_HALFDUPLEX,
        .pre_cb = before,
    };
    spi_transaction_t t = { .flags = SPI_TRANS_USE_RXDATA, .cmd = 0x04, .rxlength = 24 };
    spi_device_handle_t reader;
    esp_err_t err;

    if (spi_bus_add_device(SPI2_HOST, &cfg, &reader) != ESP_OK) {
        return false;
    }
    (void)gpio_set_pull_mode(SB_PIN_LCD_SDO, GPIO_PULLUP_ONLY);
    err = spi_device_transmit(reader, &t);
    (void)spi_bus_remove_device(reader);
    ESP_LOGI(TAG, "panel ID %02x %02x %02x", t.rx_data[0], t.rx_data[1], t.rx_data[2]);
    return err == ESP_OK &&
           !(t.rx_data[0] == 0xFF && t.rx_data[1] == 0xFF && t.rx_data[2] == 0xFF) &&
           !(t.rx_data[0] == 0x00 && t.rx_data[1] == 0x00 && t.rx_data[2] == 0x00);
}

bool sb_panel_init(size_t max_bytes, bool *answers)
{
    const gpio_config_t pins = {
        .pin_bit_mask = (1ULL << SB_PIN_LCD_DC) | (1ULL << SB_PIN_LCD_RESET),
        .mode = GPIO_MODE_OUTPUT,
    };
    const spi_bus_config_t bus = {
        .sclk_io_num = SB_PIN_LCD_SCLK,
        .mosi_io_num = SB_PIN_LCD_MOSI,
        .miso_io_num = SB_PIN_LCD_SDO,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = (int)max_bytes,
    };
    const spi_device_interface_config_t cfg = {
        .clock_speed_hz = SB_LCD_CLOCK_HZ,
        .mode = 0,
        .spics_io_num = SB_PIN_LCD_CS,
        .queue_size = 1,
        /* The panel wants chip select low 15 ns before the first clock edge and
         * after the last one (rev11 p.10). Half a clock is 12.5 ns: too short. */
        .cs_ena_pretrans = 1,
        .cs_ena_posttrans = 1,
        /* Write only: the read limit of the shared pins does not apply. */
        .flags = SPI_DEVICE_HALFDUPLEX | SPI_DEVICE_NO_DUMMY,
        .pre_cb = before,
    };
    const uint8_t sleep_out = 0x11;
    const uint8_t display_on = 0x29;
    size_t i;
    bool ok;

    if (!backlight_init()) {
        ESP_LOGE(TAG, "backlight");
        return false;
    }
    /* Reset first, always: after a restart of the chip alone the panel is
     * still awake. Low for at least 10 us; then 120 ms before "sleep out"
     * (ST7789VI section 7.4.5, notes 2 and 7). */
    if (gpio_config(&pins) != ESP_OK) {
        return false;
    }
    (void)gpio_set_level(SB_PIN_LCD_RESET, 0);
    vTaskDelay(pdMS_TO_TICKS(2));
    (void)gpio_set_level(SB_PIN_LCD_RESET, 1);
    vTaskDelay(pdMS_TO_TICKS(125));

    if (spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO) != ESP_OK) {
        ESP_LOGE(TAG, "SPI bus");
        return false;
    }
    *answers = read_id(); /* the reader is gone again before the writer comes */
    if (spi_bus_add_device(SPI2_HOST, &cfg, &dev) != ESP_OK) {
        ESP_LOGE(TAG, "SPI");
        return false;
    }
    ok = command(sleep_out, NULL, 0);
    vTaskDelay(pdMS_TO_TICKS(125));
    for (i = 0; i < sizeof setup_steps / sizeof setup_steps[0]; i++) {
        ok = ok && command(setup_steps[i].cmd, setup_steps[i].data, setup_steps[i].len);
    }
    ok = ok && command(display_on, NULL, 0);
    return ok;
}

bool sb_panel_write(uint16_t y, uint16_t rows, const uint16_t *pixels)
{
    const uint16_t last = (uint16_t)(y + rows - 1u);
    const uint8_t range[4] = { (uint8_t)(y >> 8), (uint8_t)y, (uint8_t)(last >> 8), (uint8_t)last };
    const uint8_t write = 0x2C;

    return command(0x2B, range, sizeof range) && send(false, &write, 1) &&
           send(true, pixels, (size_t)rows * SB_UI_COLS * sizeof pixels[0]);
}
