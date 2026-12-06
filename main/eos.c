#include "ecore/capsmgr.h"
#include "ecore/dev.h"
#include "ecore/elf.h"
#include "ecore/fs.h"
#include "ecore/kcmd.h"
#include "ecore/log.h"
#include "ecore/proc.h"
#include "ecore/vfs.h"

#include "emisc/fancymacro.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#if defined(CONFIG_IDF_TARGET_ESP32S3)
#include "esp_private/rtc_clk.h"
#endif

// To make Application context actually work, we've to be inside pthread
void *eos_main(void *data) {
  (void)data;
  eos_proc_init();
  eos_vfs_init();
  eos_log_init();
  eos_capsmgr_init();
  eos_devtree_init();
  eos_fs_init();
  eos_elf_init_symbols();

  char kcmd_buf[EOS_KCMD_MAX_LEN] = {0};
  bool use_kcmd = eos_kcmd_consume(kcmd_buf, sizeof(kcmd_buf));

  while (1) {
    // Run init script (falls back to ush if init fails)
    int rc = -1;
    if (use_kcmd) {
      char init_cmd[EOS_KCMD_MAX_LEN + EOS_SMALL_STR_LEN];
      snprintf(init_cmd, sizeof(init_cmd), "init.sh %s", kcmd_buf);
      use_kcmd = false;
      rc = system(init_cmd);
    } else {
      rc = system("init.sh");
    }
    if (rc < 0) {
      system("ush");
    }
    usleep(EOS_US_PER_SEC);
  }
}

void app_main(void) {
#if defined(CONFIG_IDF_TARGET_ESP32S3)
  // Keep BBPLL clock alive so USB Serial/JTAG PHY clock is never removed by sleep hooks
  rtc_clk_bbpll_add_consumer();
#endif
  // Time to launch main thread

  pthread_t eos_main_thread;
  pthread_attr_t attr;

  pthread_attr_init(&attr);

  pthread_attr_setstacksize(&attr, EOS_MAIN_TASK_STACK_SIZE);

  pthread_create(&eos_main_thread, &attr, eos_main, NULL);
}
