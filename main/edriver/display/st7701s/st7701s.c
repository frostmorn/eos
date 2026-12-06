#ifdef EOS_DRV_DISPLAY_ST7701S_ENABLED

#include <driver/gpio.h>
#include <driver/ledc.h>
#include <esp_err.h>
#include <esp_heap_caps.h>
#include <esp_lcd_mipi_dsi.h>
#include <esp_lcd_panel_io.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_vendor.h>
#include <esp_lcd_st7701.h>
#include <esp_ldo_regulator.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "ecore/mcucap.h"
#include "ecore/drv.h"
#include "ecore/ioctl.h"
#include "emisc/psram_alloc.h"

// ── State ─────────────────────────────────────────────────────

typedef struct {
  esp_lcd_dsi_bus_handle_t dsi_bus;
  esp_lcd_panel_io_handle_t io;
  esp_lcd_panel_handle_t panel;
  esp_ldo_channel_handle_t ldo_phy;
  int32_t width;
  int32_t height;
  int32_t native_w;
  int32_t native_h;
  int32_t dpi_clk_mhz;
  uint32_t format;
  uint8_t rotation;
  eos_clip_rect_t clip;
  int32_t bl_pin;
  int32_t rst_pin;
  bool bl_ledc_active;
  uint8_t brightness;
  char pwm_dev_name[EOS_SMALL_STR_LEN];
  SemaphoreHandle_t disp_lock;
} st7701s_state_t;

// JC4880P443C 4.3" 480x800 ST7701S initialization sequence
static const st7701_lcd_init_cmd_t s_st7701_init_cmds_480_800[] = {
    {0xFF, (uint8_t []){0x77, 0x01, 0x00, 0x00, 0x13}, 5, 0},
    {0xEF, (uint8_t []){0x08}, 1, 0},
    {0xFF, (uint8_t []){0x77, 0x01, 0x00, 0x00, 0x10}, 5, 0},
    {0xC0, (uint8_t []){0x63, 0x00}, 2, 0}, // 800 lines
    {0xC1, (uint8_t []){0x0D, 0x02}, 2, 0},
    {0xC2, (uint8_t []){0x10, 0x08}, 2, 0},
    {0xCC, (uint8_t []){0x10}, 1, 0},

    {0xB0, (uint8_t []){0x80, 0x09, 0x53, 0x0C, 0xD0, 0x07, 0x0C, 0x09, 0x09, 0x28, 0x06, 0xD4, 0x13, 0x69, 0x2B, 0x71}, 16, 0},
    {0xB1, (uint8_t []){0x80, 0x94, 0x5A, 0x10, 0xD3, 0x06, 0x0A, 0x08, 0x08, 0x25, 0x03, 0xD3, 0x12, 0x66, 0x6A, 0x0D}, 16, 0},
    {0xFF, (uint8_t []){0x77, 0x01, 0x00, 0x00, 0x11}, 5, 0},

    {0xB0, (uint8_t []){0x5D}, 1, 0},
    {0xB1, (uint8_t []){0x58}, 1, 0},
    {0xB2, (uint8_t []){0x87}, 1, 0},
    {0xB3, (uint8_t []){0x80}, 1, 0},
    {0xB5, (uint8_t []){0x4E}, 1, 0},
    {0xB7, (uint8_t []){0x85}, 1, 0},
    {0xB8, (uint8_t []){0x21}, 1, 0},
    {0xB9, (uint8_t []){0x10, 0x1F}, 2, 0},
    {0xBB, (uint8_t []){0x03}, 1, 0},
    {0xBC, (uint8_t []){0x00}, 1, 0},

    {0xC1, (uint8_t []){0x78}, 1, 0},
    {0xC2, (uint8_t []){0x78}, 1, 0},
    {0xD0, (uint8_t []){0x88}, 1, 0},

    {0xE0, (uint8_t []){0x00, 0x3A, 0x02}, 3, 0},
    {0xE1, (uint8_t []){0x04, 0xA0, 0x00, 0xA0, 0x05, 0xA0, 0x00, 0xA0, 0x00, 0x40, 0x40}, 11, 0},
    {0xE2, (uint8_t []){0x30, 0x00, 0x40, 0x40, 0x32, 0xA0, 0x00, 0xA0, 0x00, 0xA0, 0x00, 0xA0, 0x00}, 13, 0},
    {0xE3, (uint8_t []){0x00, 0x00, 0x33, 0x33}, 4, 0},
    {0xE4, (uint8_t []){0x44, 0x44}, 2, 0},
    {0xE5, (uint8_t []){0x09, 0x2E, 0xA0, 0xA0, 0x0B, 0x30, 0xA0, 0xA0, 0x05, 0x2A, 0xA0, 0xA0, 0x07, 0x2C, 0xA0, 0xA0}, 16, 0},
    {0xE6, (uint8_t []){0x00, 0x00, 0x33, 0x33}, 4, 0},
    {0xE7, (uint8_t []){0x44, 0x44}, 2, 0},
    {0xE8, (uint8_t []){0x08, 0x2D, 0xA0, 0xA0, 0x0A, 0x2F, 0xA0, 0xA0, 0x04, 0x29, 0xA0, 0xA0, 0x06, 0x2B, 0xA0, 0xA0}, 16, 0},

    {0xEB, (uint8_t []){0x00, 0x00, 0x4E, 0x4E, 0x00, 0x00, 0x00}, 7, 0},
    {0xEC, (uint8_t []){0x08, 0x01}, 2, 0},

    {0xED, (uint8_t []){0xB0, 0x2B, 0x98, 0xA4, 0x56, 0x7F, 0xFF, 0xFF, 0xFF, 0xFF, 0xF7, 0x65, 0x4A, 0x89, 0xB2, 0x0B}, 16, 0},
    {0xEF, (uint8_t []){0x08, 0x08, 0x08, 0x45, 0x3F, 0x54}, 6, 0},
    {0xFF, (uint8_t []){0x77, 0x01, 0x00, 0x00, 0x00}, 5, 0},

    {0x11, (uint8_t []){0x00}, 1, 120},
    {0x29, (uint8_t []){0x00}, 1, 20},
};

// ── Backlight helper ──────────────────────────────────────────

static void st7701s_backlight_init(int32_t bl_pin, bool *out_ledc_active) {
  if (bl_pin < 0) return;

  const ledc_timer_config_t bl_timer = {
      .speed_mode = LEDC_LOW_SPEED_MODE,
      .duty_resolution = LEDC_TIMER_10_BIT,
      .timer_num = LEDC_TIMER_1,
      .freq_hz = 5000,
      .clk_cfg = LEDC_AUTO_CLK,
  };
  if (ledc_timer_config(&bl_timer) == ESP_OK) {
    const ledc_channel_config_t bl_chan = {
        .gpio_num = bl_pin,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_0,
        .intr_type = LEDC_INTR_DISABLE,
        .timer_sel = LEDC_TIMER_1,
        .duty = 0,
        .hpoint = 0,
    };
    if (ledc_channel_config(&bl_chan) == ESP_OK) {
      if (out_ledc_active) *out_ledc_active = true;
      return;
    }
  }

  // Fallback to plain GPIO
  gpio_set_direction(bl_pin, GPIO_MODE_OUTPUT);
  gpio_set_level(bl_pin, 0);
  if (out_ledc_active) *out_ledc_active = false;
}

static void st7701s_backlight_on(int32_t bl_pin, bool ledc_active) {
  if (bl_pin < 0) return;
  if (ledc_active) {
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, 1023); // 100%
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
  } else {
    gpio_set_direction(bl_pin, GPIO_MODE_OUTPUT);
    gpio_set_level(bl_pin, 1);
  }
}

static void st7701s_backlight_off(int32_t bl_pin, bool ledc_active) {
  if (bl_pin < 0) return;
  if (ledc_active) {
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, 0);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
    ledc_stop(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, 0);
  } else {
    gpio_set_level(bl_pin, 0);
  }
}

// ── Driver functions ──────────────────────────────────────────

static bool st7701s_create_bus_and_io(st7701s_state_t *state, int32_t lane_num, int32_t bitrate_mbps) {
  esp_lcd_dsi_bus_config_t bus_config = {
      .bus_id = 0,
      .num_data_lanes = lane_num,
      .phy_clk_src = 0,
      .lane_bit_rate_mbps = bitrate_mbps,
  };
  esp_err_t err = esp_lcd_new_dsi_bus(&bus_config, &state->dsi_bus);
  if (err != ESP_OK) {
    EOS_LOGE("st7701s: new DSI bus failed: %s", esp_err_to_name(err));
    return false;
  }

  esp_lcd_dbi_io_config_t dbi_config = {
      .virtual_channel = 0,
      .lcd_cmd_bits = 8,
      .lcd_param_bits = 8,
  };
  err = esp_lcd_new_panel_io_dbi(state->dsi_bus, &dbi_config, &state->io);
  if (err != ESP_OK) {
    EOS_LOGE("st7701s: new panel IO DBI failed: %s", esp_err_to_name(err));
    esp_lcd_del_dsi_bus(state->dsi_bus);
    state->dsi_bus = NULL;
    return false;
  }
  return true;
}

static bool st7701s_create_panel(eos_dev_t *dev, st7701s_state_t *state, int32_t native_w, int32_t native_h, int32_t dpi_clk_mhz, int32_t rst_pin, uint32_t format);

static void st7701s_power_phy_ldo(st7701s_state_t *state, int32_t ldo_chan, int32_t ldo_mv) {
  if (ldo_chan < 0) return;
  esp_ldo_channel_config_t ldo_cfg = {
      .chan_id = ldo_chan,
      .voltage_mv = ldo_mv,
  };
  esp_err_t err = esp_ldo_acquire_channel(&ldo_cfg, &state->ldo_phy);
  if (err != ESP_OK) {
    EOS_LOGE("st7701s: acquire LDO chan %d failed: %s", (int)ldo_chan, esp_err_to_name(err));
    state->ldo_phy = NULL;
  } else {
    EOS_LOGI("st7701s: MIPI DSI PHY powered via LDO %d (%dmV)", (int)ldo_chan, (int)ldo_mv);
  }
}

static int st7701s_set_brightness(st7701s_state_t *st, uint32_t b) {
  if (b > EOS_PERCENT_MAX) b = EOS_PERCENT_MAX;
  st->brightness = (uint8_t)b;
  eos_dev_t *pdev = eos_dev_find_by_name(st->pwm_dev_name[0] ? st->pwm_dev_name : "pwm0");
  if (pdev) {
    eos_dev_ioctl_call(pdev, EOS_DRV_FD, EOS_PWM_IOCTL_SET_DUTY, b);
  } else if (st->bl_pin >= 0) {
    if (st->bl_ledc_active) {
      uint32_t hw = (b * 1023) / EOS_PERCENT_MAX;
      ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, hw);
      ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
    } else {
      gpio_set_level(st->bl_pin, b > 0 ? 1 : 0);
    }
  }
  return 0;
}

static int st7701s_switch_format(eos_dev_t *dev, st7701s_state_t *st, uint32_t fmt) {
  if (fmt == st->format) return 0;
  if (fmt != EOS_DISPLAY_FMT_RGB565 && fmt != EOS_DISPLAY_FMT_RGB888) {
    errno = ENOTSUP;
    return -1;
  }
  if (st->disp_lock) xSemaphoreTakeRecursive(st->disp_lock, portMAX_DELAY);
  if (st->panel) {
    esp_lcd_panel_disp_on_off(st->panel, false);
    esp_lcd_panel_del(st->panel);
    st->panel = NULL;
  }
  if (!st7701s_create_panel(dev, st, st->native_w, st->native_h, st->dpi_clk_mhz, st->rst_pin, fmt)) {
    if (st->disp_lock) xSemaphoreGiveRecursive(st->disp_lock);
    errno = EIO;
    return -1;
  }
  esp_lcd_panel_reset(st->panel);
  vTaskDelay(pdMS_TO_TICKS(120));
  esp_lcd_panel_init(st->panel);
  esp_lcd_panel_disp_on_off(st->panel, true);
  st->format = fmt;
  if (st->disp_lock) xSemaphoreGiveRecursive(st->disp_lock);
  EOS_LOGI("st7701s: color format switched to %s", (fmt == EOS_DISPLAY_FMT_RGB888) ? "RGB888" : "RGB565");
  return 0;
}

static bool st7701s_create_panel(eos_dev_t *dev, st7701s_state_t *state, int32_t native_w, int32_t native_h, int32_t dpi_clk_mhz, int32_t rst_pin, uint32_t format) {
  (void)dev;
  lcd_color_format_t clr_fmt = (format == EOS_DISPLAY_FMT_RGB888) ? LCD_COLOR_FMT_RGB888 : LCD_COLOR_FMT_RGB565;
  uint32_t bpp = (format == EOS_DISPLAY_FMT_RGB888) ? 24 : 16;
  esp_lcd_dpi_panel_config_t dpi_config = {
      .virtual_channel = 0,
      .dpi_clk_src = MIPI_DSI_DPI_CLK_SRC_DEFAULT,
      .dpi_clock_freq_mhz = dpi_clk_mhz,
      .in_color_format = clr_fmt,
      .out_color_format = clr_fmt,
      .num_fbs = 1,
      .video_timing = {
          .h_size = native_w,
          .v_size = native_h,
          .hsync_back_porch = 42,
          .hsync_pulse_width = 12,
          .hsync_front_porch = 42,
          .vsync_back_porch = 8,
          .vsync_pulse_width = 2,
          .vsync_front_porch = 166,
      },
  };

  st7701_vendor_config_t vendor_config = {
      .init_cmds = (native_w == EOS_DISPLAY_ST7701S_WIDTH && native_h == EOS_DISPLAY_ST7701S_HEIGHT)
                       ? s_st7701_init_cmds_480_800
                       : NULL,
      .init_cmds_size =
          (native_w == EOS_DISPLAY_ST7701S_WIDTH && native_h == EOS_DISPLAY_ST7701S_HEIGHT)
              ? (sizeof(s_st7701_init_cmds_480_800) / sizeof(st7701_lcd_init_cmd_t))
              : 0,
      .flags = {
          .use_mipi_interface = 1,
      },
      .mipi_config = {
          .dsi_bus = state->dsi_bus,
          .dpi_config = &dpi_config,
      },
  };

  esp_lcd_panel_dev_config_t panel_cfg = {
      .reset_gpio_num = rst_pin,
      .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
      .bits_per_pixel = bpp,
      .vendor_config = &vendor_config,
  };

  esp_err_t err = esp_lcd_new_panel_st7701(state->io, &panel_cfg, &state->panel);
  if (err != ESP_OK) {
    EOS_LOGE("st7701s: new panel ST7701 failed: %s", esp_err_to_name(err));
    return false;
  }
  return true;
}

bool driver_display_st7701s_init(eos_dev_t *dev) {
  st7701s_state_t *state = eos_psram_calloc_prefer(1, sizeof(st7701s_state_t));
  if (!state)
    return false;
  dev->state = state;

  int32_t native_w = eos_cfg_get_i(dev->cfg, "width", EOS_DISPLAY_ST7701S_WIDTH);
  int32_t native_h = eos_cfg_get_i(dev->cfg, "height", EOS_DISPLAY_ST7701S_HEIGHT);
  uint8_t rotation = eos_cfg_get_i(dev->cfg, "rotation", 0);
  int32_t lane_num = eos_cfg_get_i(dev->cfg, "lane_num", 2);
  int32_t bitrate_mbps = eos_cfg_get_i(dev->cfg, "bitrate_mbps", 750);
  int32_t dpi_clk_mhz = eos_cfg_get_i(dev->cfg, "dpi_clk_mhz", 28);
  int32_t ldo_chan = eos_cfg_get_i(dev->cfg, "ldo_chan", 3);
  int32_t ldo_mv = eos_cfg_get_i(dev->cfg, "ldo_voltage_mv", 2500);

  int32_t rst_pin = eos_pin_get_no(dev->pins, "rst");
  int32_t bl_pin = eos_pin_get_no(dev->pins, "backlight");
  if (bl_pin < 0) {
    bl_pin = eos_pin_get_no(dev->pins, "backlight_pwm");
  }

  state->bl_pin = bl_pin;
  state->rst_pin = rst_pin;
  state->brightness = EOS_PERCENT_MAX;
  char *pwm_s = eos_cfg_get_s(dev->cfg, "pwm", "");
  if (pwm_s) snprintf(state->pwm_dev_name, sizeof(state->pwm_dev_name), "%s", pwm_s);
  state->width = native_w;
  state->height = native_h;
  state->native_w = native_w;
  state->native_h = native_h;
  state->dpi_clk_mhz = dpi_clk_mhz;
  state->format = EOS_DISPLAY_FMT_RGB565;
  state->rotation = rotation;

  // Claim GPIOs
  if (rst_pin >= 0) {
    if (!eos_mcucap_claim(EOS_MCUCAP_GPIO, rst_pin, dev)) {
      free(state);
      dev->state = NULL;
      return false;
    }
  }

  if (bl_pin >= 0) {
    if (!eos_mcucap_claim(EOS_MCUCAP_GPIO, bl_pin, dev)) {
      if (rst_pin >= 0)
        eos_mcucap_release(EOS_MCUCAP_GPIO, rst_pin, dev);
      free(state);
      dev->state = NULL;
      return false;
    }
    st7701s_backlight_init(bl_pin, &state->bl_ledc_active);
  }

  // Supply power to MIPI DSI PHY via internal LDO if configured
  st7701s_power_phy_ldo(state, ldo_chan, ldo_mv);

  if (!st7701s_create_bus_and_io(state, lane_num, bitrate_mbps)) {
    if (state->ldo_phy)
      esp_ldo_release_channel(state->ldo_phy);
    if (bl_pin >= 0)
      eos_mcucap_release(EOS_MCUCAP_GPIO, bl_pin, dev);
    if (rst_pin >= 0)
      eos_mcucap_release(EOS_MCUCAP_GPIO, rst_pin, dev);
    free(state);
    dev->state = NULL;
    return false;
  }

  if (!st7701s_create_panel(dev, state, native_w, native_h, dpi_clk_mhz, rst_pin, state->format)) {
    esp_lcd_panel_io_del(state->io);
    esp_lcd_del_dsi_bus(state->dsi_bus);
    if (state->ldo_phy)
      esp_ldo_release_channel(state->ldo_phy);
    if (bl_pin >= 0)
      eos_mcucap_release(EOS_MCUCAP_GPIO, bl_pin, dev);
    if (rst_pin >= 0)
      eos_mcucap_release(EOS_MCUCAP_GPIO, rst_pin, dev);
    free(state);
    dev->state = NULL;
    return false;
  }

  esp_err_t err = esp_lcd_panel_reset(state->panel);
  if (err != ESP_OK) {
    EOS_LOGE("st7701s: panel reset failed: %s", esp_err_to_name(err));
  }
  // Allow hardware reset sequence to fully settle
  vTaskDelay(pdMS_TO_TICKS(120));

  err = esp_lcd_panel_init(state->panel);
  if (err != ESP_OK) {
    EOS_LOGE("st7701s: panel init failed: %s", esp_err_to_name(err));
  } else {
    EOS_LOGI("st7701s: panel initialized (%dx%d, %d MHz DPI)", (int)native_w, (int)native_h, (int)dpi_clk_mhz);
  }

  err = esp_lcd_panel_disp_on_off(state->panel, true);
  if (err != ESP_OK) {
    EOS_LOGE("st7701s: display ON failed: %s", esp_err_to_name(err));
  }

  if (bl_pin >= 0) {
    st7701s_backlight_on(bl_pin, state->bl_ledc_active);
    EOS_LOGI("st7701s: backlight ON on GPIO %d (LEDC=%d)", (int)bl_pin, state->bl_ledc_active);
  }

  state->disp_lock = xSemaphoreCreateRecursiveMutex();

  return true;
}

ssize_t driver_display_st7701s_write(eos_dev_t *dev, int fd, const void *buf, size_t len) {
  (void)fd;
  if (!dev || !dev->state || !buf || len == 0) {
    errno = EINVAL;
    return -1;
  }

  st7701s_state_t *state = dev->state;
  if (state->disp_lock) {
    xSemaphoreTakeRecursive(state->disp_lock, portMAX_DELAY);
  }

  eos_rect_t r;
  eos_clip_rect_consume(&state->clip, (uint32_t)state->width, (uint32_t)state->height, &r);

  size_t bytes_per_pixel = eos_display_format_bytes_per_pixel(state->format);
  if ((len % bytes_per_pixel) != 0) {
    if (state->disp_lock) xSemaphoreGiveRecursive(state->disp_lock);
    errno = EINVAL;
    return -1;
  }
  uint32_t total_rows = eos_rect_calc_rows(len, r.w, bytes_per_pixel, r.h);
  if (total_rows == 0) {
    if (state->disp_lock) xSemaphoreGiveRecursive(state->disp_lock);
    errno = EINVAL;
    return -1;
  }
  size_t row_bytes = (size_t)r.w * bytes_per_pixel;

  if (esp_lcd_panel_draw_bitmap(state->panel, r.x, r.y, r.x + r.w, r.y + total_rows, buf) != ESP_OK) {
    if (state->disp_lock) xSemaphoreGiveRecursive(state->disp_lock);
    return -1;
  }
  if (state->disp_lock) xSemaphoreGiveRecursive(state->disp_lock);
  return (ssize_t)((size_t)total_rows * row_bytes);
}

int driver_display_st7701s_ioctl(eos_dev_t *dev, int fd, int cmd, va_list args) {
  (void)fd;
  st7701s_state_t *st = dev->state;
  if (!st) {
    errno = ENODEV;
    return -1;
  }

  switch (cmd) {
  case EOS_DISPLAY_IOCTL_SET_WINDOW:
    return eos_clip_rect_set(&st->clip, va_arg(args, const eos_display_rect_t *),
                            (uint32_t)st->width, (uint32_t)st->height);

  case EOS_DISPLAY_IOCTL_GET_WIDTH: {
    uint32_t *w = va_arg(args, uint32_t *);
    if (!w) {
      errno = EINVAL;
      return -1;
    }
    *w = st->width;
    return 0;
  }

  case EOS_DISPLAY_IOCTL_GET_WINDOW:
    return eos_clip_rect_get(&st->clip, (uint32_t)st->width, (uint32_t)st->height,
                            va_arg(args, eos_display_rect_t *));

  case EOS_DISPLAY_IOCTL_GET_HEIGHT: {
    uint32_t *h = va_arg(args, uint32_t *);
    if (!h) {
      errno = EINVAL;
      return -1;
    }
    *h = st->height;
    return 0;
  }
  case EOS_DISPLAY_IOCTL_LOCK:
    if (st->disp_lock) {
      xSemaphoreTakeRecursive(st->disp_lock, portMAX_DELAY);
    }
    return 0;

  case EOS_DISPLAY_IOCTL_UNLOCK:
    if (st->disp_lock) {
      xSemaphoreGiveRecursive(st->disp_lock);
    }
    return 0;

  case EOS_DISPLAY_IOCTL_GET_FORMATS: {
    uint32_t *fmts = va_arg(args, uint32_t *);
    if (!fmts) { errno = EINVAL; return -1; }
    *fmts = EOS_DISPLAY_FMT_MASK_RGB565 | EOS_DISPLAY_FMT_MASK_RGB888;
    return 0;
  }

  case EOS_DISPLAY_IOCTL_GET_FORMAT: {
    uint32_t *fmt = va_arg(args, uint32_t *);
    if (!fmt) { errno = EINVAL; return -1; }
    *fmt = st->format;
    return 0;
  }

  case EOS_DISPLAY_IOCTL_SET_FORMAT: {
    uint32_t fmt = va_arg(args, uint32_t);
    return st7701s_switch_format(dev, st, fmt);
  }

  case EOS_DISPLAY_IOCTL_SET_BRIGHTNESS: {
    uint32_t b = va_arg(args, uint32_t);
    return st7701s_set_brightness(st, b);
  }

  case EOS_DISPLAY_IOCTL_GET_BRIGHTNESS: {
    uint8_t *out = va_arg(args, uint8_t *);
    if (!out) { errno = EINVAL; return -1; }
    *out = st->brightness;
    return 0;
  }

  default:
    errno = ENOTTY;
    return -1;
  }
}

void driver_display_st7701s_shutdown(eos_dev_t *dev) {
  st7701s_state_t *state = dev->state;
  if (!state)
    return;

  if (state->disp_lock) {
    vSemaphoreDelete(state->disp_lock);
    state->disp_lock = NULL;
  }

  if (state->bl_pin >= 0) {
    st7701s_backlight_off(state->bl_pin, state->bl_ledc_active);
  }

  if (state->panel) {
    esp_lcd_panel_disp_on_off(state->panel, false);
    esp_lcd_panel_del(state->panel);
  }
  if (state->io) {
    esp_lcd_panel_io_del(state->io);
  }
  if (state->dsi_bus) {
    esp_lcd_del_dsi_bus(state->dsi_bus);
  }
  if (state->ldo_phy) {
    esp_ldo_release_channel(state->ldo_phy);
  }

  if (state->bl_pin >= 0) {
    eos_mcucap_release(EOS_MCUCAP_GPIO, state->bl_pin, dev);
  }
  if (state->rst_pin >= 0) {
    eos_mcucap_release(EOS_MCUCAP_GPIO, state->rst_pin, dev);
  }

  free(state);
  dev->state = NULL;
}

EOS_DRV_ATTR eos_drv_t driver_display_st7701s = {
    EOS_DRV_INIT,
    .scope = "display",
    .name = "st7701s",
    .devname = "fb",
    .init = driver_display_st7701s_init,
    .write = driver_display_st7701s_write,
    .ioctl = driver_display_st7701s_ioctl,
    .shutdown = driver_display_st7701s_shutdown};

#endif
