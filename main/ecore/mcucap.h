#pragma once
///////////////////////////////////////////////////////
// EOS Project header file
///////////////////////////////////////////////////////
//
// MCU capabities subsystem
//
// Hardware resource management and limits
// (o_O)==\~

#include "pregen.h"
#include "ecore/dev.h"
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#define EOS_MCUCAP_OWNER_MAX 32

#define EOS_MCUCAP_GPIO_MAX_FALLBACK 64
#define EOS_MCUCAP_LEDC_TIMER_MAX_FALLBACK 4
#define EOS_MCUCAP_LEDC_CH_MAX_FALLBACK 8
#define EOS_MCUCAP_GDMA_CH_P4_MAX 16
#define EOS_MCUCAP_GDMA_CH_S3_MAX 5
#define EOS_MCUCAP_SPI_MAX_FALLBACK 3
#define EOS_MCUCAP_I2C_MAX_FALLBACK 2
#define EOS_MCUCAP_UART_MAX_FALLBACK 3
#define EOS_MCUCAP_RMT_MAX_FALLBACK 8
#define EOS_MCUCAP_GPTIMER_MAX_FALLBACK 4
#define EOS_MCUCAP_I2S_MAX_FALLBACK 2
#define EOS_MCUCAP_INTR_MAX_FALLBACK 32

typedef enum {
  EOS_MCUCAP_GPIO,
  EOS_MCUCAP_LEDC_TIMER,
  EOS_MCUCAP_LEDC_CHANNEL,
  EOS_MCUCAP_GDMA_CHANNEL,
  EOS_MCUCAP_SPI,
  EOS_MCUCAP_I2C,
  EOS_MCUCAP_UART,
  EOS_MCUCAP_RMT,
  EOS_MCUCAP_GPTIMER,
  EOS_MCUCAP_I2S,
  EOS_MCUCAP_INTR,
  EOS_MCUCAP_COUNT
} eos_mcucap_type_t;

typedef struct {
  eos_mcucap_type_t type;
  int32_t no;
  eos_dev_t *dev;
  char owner[EOS_MCUCAP_OWNER_MAX];
} eos_mcucap_t;

// Claim capability by type and index with device and optional owner string
bool eos_mcucap_claim_ext(eos_mcucap_type_t type, int32_t no, eos_dev_t *dev, const char *owner_label);

// Backward-compatible claim (calls eos_mcucap_claim_ext with NULL label)
bool eos_mcucap_claim(eos_mcucap_type_t type, int32_t no, eos_dev_t *dev);

// Releases specific capability
bool eos_mcucap_release(eos_mcucap_type_t type, int32_t no, eos_dev_t *dev);

// Releases all capabilities owned by dev (called on devctl detach)
size_t eos_mcucap_release_all_dev(eos_dev_t *dev);

// Checks if capability is free
bool eos_mcucap_is_free(eos_mcucap_type_t type, int32_t no);

// Gets owner of a capability; returns true if claimed, false if free
bool eos_mcucap_get_owner(eos_mcucap_type_t type, int32_t no, char *out_owner, size_t max_len);

// Gets maximum valid count/limit for given capability type on active SoC
int32_t eos_mcucap_get_max_id(eos_mcucap_type_t type);

// Converts capability type to string
const char *eos_mcucap_type_to_str(eos_mcucap_type_t type);

// Dumps all active capabilities into a dynamic string (caller must free with free())
char *eos_mcucap_dump_proc(void);

// Inits capsmgr: runs static bounds checks & boot snapshot
void eos_mcucap_init(void);
