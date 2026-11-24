/* Native Apple Silicon test. The host must support SHA2 if compiled for it. */
#define _POSIX_C_SOURCE 200809L
#include "Pad2Sha256.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static uint32_t random_state = 0x4a89f135;
static uint32_t next_random(void) {
  random_state ^= random_state << 13;
  random_state ^= random_state >> 17;
  random_state ^= random_state << 5;
  return random_state;
}

static void check(const uint8_t actual[32], const uint8_t expected[32],
                  size_t length, size_t split, int arm) {
  if (memcmp(actual, expected, 32) != 0) {
    fprintf(stderr, "digest mismatch: length=%zu split=%zu arm=%d\n", length, split, arm);
    exit(EXIT_FAILURE);
  }
}

static void vector(const void *p, size_t n, const char *hex) {
  uint8_t expected[32], actual[32];
  for (unsigned i = 0; i < 32; ++i) {
    char byte[3] = {hex[2*i], hex[2*i+1], 0};
    expected[i] = (uint8_t)strtoul(byte, NULL, 16);
  }
  for (int arm = 0; arm <= PAD2_SHA256_HAS_ARM; ++arm) {
    Pad2Sha256(p, n, actual, arm);
    check(actual, expected, n, n, arm);
  }
}

static void all_splits(const uint8_t *p, size_t n) {
  uint8_t expected[32], actual[32];
  Pad2Sha256(p, n, expected, 0);
  for (size_t split = 0; split <= n; ++split) {
    for (int arm = 0; arm <= PAD2_SHA256_HAS_ARM; ++arm) {
      Pad2Sha256Context ctx;
      Pad2Sha256Init(&ctx, arm);
      Pad2Sha256Update(&ctx, p, split);
      Pad2Sha256Update(&ctx, NULL, 0);
      Pad2Sha256Update(&ctx, p + split, n - split);
      Pad2Sha256Final(&ctx, actual);
      check(actual, expected, n, split, arm);
    }
  }
}

static double seconds(void) {
  struct timespec t;
  if (clock_gettime(CLOCK_MONOTONIC, &t) != 0) exit(EXIT_FAILURE);
  return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

static void benchmark(uint8_t *data, size_t n, int arm) {
  uint8_t digest[32];
  unsigned checksum = 0;
  double begin = seconds();
  for (unsigned i = 0; i < 8; ++i) {
    data[0] ^= (uint8_t)i;
    Pad2Sha256(data, n, digest, arm);
    checksum += digest[0];
  }
  printf("%s: %.1f MB/s (checksum %u)\n", arm ? "ARM SHA2" : "portable C",
         8.0*n / ((seconds() - begin)*1e6), checksum);
}

int main(void) {
  size_t large = (size_t)64 << 20;
  uint8_t *data = malloc(large);
  if (data == NULL) return EXIT_FAILURE;
  const char long_vector[] = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
  vector(NULL, 0, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  vector("abc", 3, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  vector(long_vector, sizeof(long_vector)-1,
         "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
  memset(data, 'a', 1000000);
  vector(data, 1000000, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
  puts("4 NIST vectors passed");

  for (size_t i = 0; i < large; ++i) data[i] = (uint8_t)next_random();
  uint8_t expected[32], actual[32];
  /* Deliberately start on an odd address for the small-buffer tests. */
  for (size_t n = 0; n <= 10000; ++n) {
    Pad2Sha256(data+1, n, expected, 0);
    Pad2Sha256(data+1, n, actual, PAD2_SHA256_HAS_ARM);
    check(actual, expected, n, n, PAD2_SHA256_HAS_ARM);
  }
  for (size_t n = 0; n <= 129; ++n) all_splits(data+1, n);
  for (unsigned i = 0; i < 64; ++i) all_splits(data+1, next_random() % 10001);
  all_splits(data+1, 10000);
  puts("Lengths 0..10000 passed; all splits passed for 0..129, 64 random lengths and 10000");

  Pad2Sha256(data, large, expected, 0);
  for (int arm = 0; arm <= PAD2_SHA256_HAS_ARM; ++arm) {
    Pad2Sha256Context ctx;
    Pad2Sha256Init(&ctx, arm);
    for (size_t pos = 0; pos < large;) {
      size_t take = 1 + next_random() % 8192;
      if (take > large-pos) take = large-pos;
      Pad2Sha256Update(&ctx, data+pos, take);
      pos += take;
    }
    Pad2Sha256Final(&ctx, actual);
    check(actual, expected, large, large, arm);
  }
  puts("64 MiB streaming cross-check passed");
  for (int arm = 0; arm <= PAD2_SHA256_HAS_ARM; ++arm) benchmark(data, large, arm);
  free(data);
  return EXIT_SUCCESS;
}
