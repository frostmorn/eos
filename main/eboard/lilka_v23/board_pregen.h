#pragma once

#include <soc/soc_caps.h>

#define EOS_TARGET_LILKAV2

#define EOS_MAX_DEVICES 32

// Enabled drivers:
#define EOS_DRV_STORAGE_PARTITION_ENABLED
#define EOS_DRV_STORAGE_FLASH_ENABLED
#define EOS_DRV_STORAGE_SD_ENABLED

#define EOS_DRV_BUS_ROOT_ENABLED
#define EOS_DRV_BUS_SPI_ENABLED
#define EOS_DRV_BUS_I2C_ENABLED
#define EOS_DRV_BUS_GPIO_ENABLED
#define EOS_DRV_BUS_ADC_ENABLED
#define EOS_DRV_BUS_PWM_ENABLED
#define EOS_DRV_BUS_USB_ENABLED
#define EOS_DRV_USB_SERIAL_ENABLED
#define EOS_DRV_USB_MODEM_ENABLED
#define EOS_DRV_USB_MSC_ENABLED
#define EOS_DRV_USB_MTP_ENABLED
#define EOS_DRV_USB_HOST_MSC_ENABLED
#define EOS_DRV_USB_HOST_CDC_ENABLED
#define EOS_DRV_USB_HOST_HID_ENABLED

#define EOS_DRV_DISPLAY_ST7789_ENABLED
#define EOS_DRV_DISPLAY_COMPOSITOR_ENABLED
#define EOS_DRV_DISPLAY_VFB_ENABLED
#define EOS_DRV_DISPLAY_MEM_FB_ENABLED
#define EOS_DRV_INPUT_GPIO_KEYBOARD_ENABLED
#define EOS_DRV_SOUND_MAX98357_ENABLED
#define EOS_DRV_POWER_BATTERY_ENABLED

#define EOS_DRV_NET_WIFI_ENABLED
#define EOS_DRV_NET_STA_ENABLED
#define EOS_DRV_NET_AP_ENABLED
#define EOS_DRV_NET_BRIDGE_ENABLED

// CPU Core count
#define EOS_CPU_COUNT SOC_CPU_CORES_NUM

// Pin configuration:
// ESP32-S3 has GPIO0..GPIO48 in numbering,
// but GPIO22-GPIO25 do not exist on the chip.
// Using 49 as count so pin number == array index directly.
#define EOS_GPIO_COUNT SOC_GPIO_PIN_COUNT

// Reserved pins — claiming these will be rejected by eos_mcucap_claim().
// Covers:
//   19, 20         — USB D-/D+ (used by ESP-IDF USB stack)
//   22, 23, 24, 25 — do not exist on ESP32-S3 silicon
//   26..32         — SPI0/1 flash (always reserved)
//   33..37         — Octal PSRAM (reserved on R8 variant)
//   43, 44         — UART0 TX/RX (used by ROM/bootloader console)
// Note: Strapping pins (0, 3, 45, 46) are sampled only at boot and are
// usable as standard GPIOs at runtime (e.g. 0 for Select, 46 for LCD EN).
#define EOS_GPIO_RESERVED                                                      \
  {19, 20, 22, 23, 24, 25, 26, 27, 28, 29,                                     \
   30, 31, 32, 33, 34, 35, 36, 37, 43, 44}

// I2C
#define EOS_I2C_COUNT SOC_I2C_NUM

// SPI:
// First SPI interface is reserved for an external memory usage
#define EOS_SPI_COUNT SOC_SPI_PERIPH_NUM
#define EOS_SPI_RESERVED {0}

// UART:
#define EOS_UART_COUNT SOC_UART_NUM
#define EOS_UART_RESERVED {0}
