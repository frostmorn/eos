#include "ecore/bin.h"
#include "ebin/membench/membench.h"
#include "emisc/fancymacro.h"

#include <esp_heap_caps.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// ── Config ────────────────────────────────────────────────────

static const size_t block_sizes[] = {64, 256, 1024, 4096, 16384, 65536};

static const struct {
  const char *name;
  uint32_t caps;
} mem_types[] = {
    {"DRAM", MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT},
    {"PSRAM", MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT},
    {"DRAM DMA", MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA},
};

// ── Table formatting ──────────────────────────────────────────

static void print_table_line(void) {
  printf("+----------+--------------+--------------+--------------+\n");
}

static void print_table_header(void) {
  print_table_line();
  printf("|  block   |  write MB/s  |   read MB/s  |   copy MB/s  |\n");
  print_table_line();
}

static void print_copy_table_line(void) {
  printf("+----------+--------------+\n");
}

static void print_copy_table_header(void) {
  print_copy_table_line();
  printf("|  block   |   copy MB/s  |\n");
  print_copy_table_line();
}

static void print_block(size_t block) {
  if (block < EOS_LARGE_STR_LEN)
    printf("| %6u B ", (unsigned)block);
  else
    printf("| %5u KB ", (unsigned)(block / EOS_LARGE_STR_LEN));
}

// ── Benchmark routines ────────────────────────────────────────

static float bench_write(void *buf, size_t block) {
  uint32_t *p = (uint32_t *)buf;
  size_t words = block / sizeof(uint32_t);

  int64_t start = esp_timer_get_time();
  int64_t end = start + MEMBENCH_DURATION_US;

  uint64_t bytes = 0;
  uint32_t value = 0xAAAAAAAA;

  while (esp_timer_get_time() < end) {

    for (size_t i = 0; i < words; i++)
      p[i] = value;

    bytes += words * sizeof(uint32_t);
    value += 0x11111111;
  }

  int64_t elapsed = esp_timer_get_time() - start;

  usleep(MEMBENCH_COOLDOWN_US);

  return (float)bytes / (elapsed / 1e6f) / MEMBENCH_MIB;
}

static float bench_read(void *buf, size_t block) {
  const uint32_t *p = (const uint32_t *)buf;

  size_t words = block / sizeof(uint32_t);

  volatile uint32_t sink;

  int64_t start = esp_timer_get_time();
  int64_t end = start + MEMBENCH_DURATION_US;

  uint64_t bytes = 0;

  while (esp_timer_get_time() < end) {

    uint32_t s0 = 0;
    uint32_t s1 = 0;
    uint32_t s2 = 0;
    uint32_t s3 = 0;

    size_t i = 0;

    for (; i + 3 < words; i += 4) {
      s0 += p[i + 0];
      s1 += p[i + 1];
      s2 += p[i + 2];
      s3 += p[i + 3];
    }

    for (; i < words; i++)
      s0 += p[i];

    sink = s0 + s1 + s2 + s3;

    bytes += words * sizeof(uint32_t);
  }

  (void)sink;

  int64_t elapsed = esp_timer_get_time() - start;

  usleep(MEMBENCH_COOLDOWN_US);

  return (float)bytes / (elapsed / 1e6f) / MEMBENCH_MIB;
}

static float bench_copy(void *dst, void *src, size_t block) {
  uint32_t *d = (uint32_t *)dst;
  const uint32_t *s = (const uint32_t *)src;

  size_t words = block / sizeof(uint32_t);

  int64_t start = esp_timer_get_time();
  int64_t end = start + MEMBENCH_DURATION_US;

  uint64_t bytes = 0;

  while (esp_timer_get_time() < end) {

    for (size_t i = 0; i < words; i++)
      d[i] = s[i];

    bytes += words * sizeof(uint32_t);
  }

  int64_t elapsed = esp_timer_get_time() - start;

  usleep(MEMBENCH_COOLDOWN_US);

  return (float)bytes / (elapsed / 1e6f) / MEMBENCH_MIB;
}

// ── Main ──────────────────────────────────────────────────────

static void bench_type_matrix(size_t min_block) {
  for (size_t t = 0; t < EOS_ARR_COUNT(mem_types); t++) {
    uint32_t caps = mem_types[t].caps;

    if (heap_caps_get_free_size(caps) < min_block * 2) {
      printf("[ %-8s ] - not available or insufficient memory\n\n",
             mem_types[t].name);
      continue;
    }

    printf("** %s\n\n", mem_types[t].name);
    print_table_header();

    for (size_t b = 0; b < EOS_ARR_COUNT(block_sizes); b++) {
      size_t block = block_sizes[b];
      size_t largest = heap_caps_get_largest_free_block(caps);
      if (largest < block) {
        print_block(block);
        printf("| %12s | %12s | %12s |\n", "skip (frag)", "skip (frag)", "skip (frag)");
        continue;
      }

      void *buf1 = heap_caps_malloc(block, caps);
      void *buf2 = heap_caps_malloc(block, caps);

      if (!buf1 || !buf2) {
        print_block(block);
        printf("| %12s | %12s | %12s |\n", "oom", "oom", "oom");
        heap_caps_free(buf1);
        heap_caps_free(buf2);
        continue;
      }

      memset(buf1, 0xAA, block);
      memset(buf2, 0x55, block);

      float w = bench_write(buf1, block);
      float r = bench_read(buf1, block);
      float c = bench_copy(buf2, buf1, block);

      print_block(block);
      printf("| %12.2f | %12.2f | %12.2f |\n", w, r, c);

      heap_caps_free(buf1);
      heap_caps_free(buf2);
    }

    print_table_line();
    printf("\n");
  }
}

static void bench_dram_psram_copy(size_t min_block) {
  if (heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) < min_block ||
      heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) < min_block) {
    return;
  }

  printf("** DRAM -> PSRAM copy\n\n");
  print_copy_table_header();

  for (size_t b = 0; b < EOS_ARR_COUNT(block_sizes); b++) {
    size_t block = block_sizes[b];
    size_t largest_dram = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    size_t largest_psram = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (largest_dram < block || largest_psram < block) {
      print_block(block);
      printf("| %12s |\n", "skip (frag)");
      continue;
    }

    void *dram = heap_caps_malloc(block, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    void *psram = heap_caps_malloc(block, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);

    if (!dram || !psram) {
      print_block(block);
      printf("| %12s |\n", "oom");
      heap_caps_free(dram);
      heap_caps_free(psram);
      continue;
    }

    memset(dram, 0xAA, block);
    float c = bench_copy(psram, dram, block);
    print_block(block);
    printf("| %12.2f |\n", c);

    heap_caps_free(dram);
    heap_caps_free(psram);
  }

  print_copy_table_line();
  printf("\n");
}

static void bench_registry_overhead(void) {
  printf("** Allocation Registry Overhead (F02 Tracking & Scalability)\n\n");
  printf("+----------+--------------+--------------+--------------+\n");
  printf("|  blocks  | alloc us/op  |  free us/op  | total us/op  |\n");
  printf("+----------+--------------+--------------+--------------+\n");

  static const size_t counts[] = {10, 50, 100, 250, 500, 1000, 2500, 5000};
  for (size_t c = 0; c < sizeof(counts) / sizeof(counts[0]); c++) {
    size_t count = counts[c];
    void **ptrs = (void **)malloc(count * sizeof(void *));
    if (!ptrs) continue;

    const int iterations = (count >= MEMBENCH_THRESHOLD_COUNT) ? 5 : 20;
    int64_t total_alloc_time = 0;
    int64_t total_free_time = 0;
    size_t blk_size = (count >= MEMBENCH_THRESHOLD_COUNT) ? EOS_SMALL_STR_LEN : EOS_LINE_STR_LEN;

    for (int it = 0; it < iterations; it++) {
      int64_t t0 = esp_timer_get_time();
      for (size_t i = 0; i < count; i++) {
        ptrs[i] = malloc(blk_size);
      }
      int64_t t1 = esp_timer_get_time();
      total_alloc_time += (t1 - t0);

      int64_t t2 = esp_timer_get_time();
      for (size_t i = 0; i < count; i++) {
        if (ptrs[i]) free(ptrs[i]);
      }
      int64_t t3 = esp_timer_get_time();
      total_free_time += (t3 - t2);
    }

    free(ptrs);

    double alloc_us_per_op = (double)total_alloc_time / (double)(iterations * count);
    double free_us_per_op = (double)total_free_time / (double)(iterations * count);
    double total_us_per_op = alloc_us_per_op + free_us_per_op;

    printf("|   %5u  | %12.2f | %12.2f | %12.2f |\n",
           (unsigned)count, alloc_us_per_op, free_us_per_op, total_us_per_op);
  }
  printf("+----------+--------------+--------------+--------------+\n\n");

  printf("** Unregistered Pointer Free (Miss-Path Fast-Exit Benchmark)\n\n");
  printf("+----------+--------------+--------------+--------------+\n");
  printf("|  blocks  | alloc us/op  |  free us/op  | total us/op  |\n");
  printf("+----------+--------------+--------------+--------------+\n");
  {
    const size_t miss_count = MEMBENCH_MISS_COUNT;
    void **unregistered = (void **)malloc(miss_count * sizeof(void *));
    if (unregistered) {
      for (size_t i = 0; i < miss_count; i++) {
        unregistered[i] = heap_caps_malloc(EOS_SMALL_STR_LEN, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
      }
      int64_t t_free_start = esp_timer_get_time();
      for (size_t i = 0; i < miss_count; i++) {
        if (unregistered[i]) free(unregistered[i]);
      }
      int64_t t_free_end = esp_timer_get_time();
      double miss_free_us = (double)(t_free_end - t_free_start) / (double)miss_count;
      printf("|   %5u  | %12s | %12.2f | %12s |\n",
             (unsigned)miss_count, "N/A (unreg)", miss_free_us, "N/A");
      printf("+----------+--------------+--------------+--------------+\n\n");
      free(unregistered);
    }
  }
}

static int membench_main(int argc, char **argv) {
  printf("\n");
  printf("===========================================================\n");
  printf("*                 EOS Memory Benchmark                    *\n");
  printf("===========================================================\n\n");

  size_t min_block = block_sizes[0];
  bench_type_matrix(min_block);
  bench_dram_psram_copy(min_block);
  bench_registry_overhead();

  printf("Benchmark complete.\n\n");
  return 0;
}

// ── Application manifest ──────────────────────────────────────

EOS_BIN_ATTR const eos_bin_t membench_app = {
    EOS_BIN_INITIALIZER,
    .filename = "membench",
    .name = "Memory Benchmark",
    .group = "Tools",
    .description = "Benchmark read, write, and copy throughput across DRAM, PSRAM, and DMA memory",
    .entry_point = membench_main,
};
