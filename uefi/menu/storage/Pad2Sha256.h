#ifndef PAD2_SHA256_H
#define PAD2_SHA256_H

#if defined(MDE_CPU_AARCH64) || defined(MDE_CPU_X64) || defined(MDE_CPU_ARM)
typedef UINT8  uint8_t;
typedef UINT32 uint32_t;
typedef UINT64 uint64_t;
typedef UINTN  size_t;
#else
#include <stddef.h>
#include <stdint.h>
#endif

/*
 * Default to portable C when __ARM_FEATURE_SHA2 is absent. A baseline
 * AArch64 Clang build can define PAD2_SHA256_MULTIVERSION before inclusion
 * to compile just the accelerated function with +sha2 (requires AdvSIMD).
 * A compiled backend is not a CPU feature probe. Pass use_arm=1 only after
 * establishing FEAT_SHA256: at EL1 or higher, read ID_AA64ISAR0_EL1,
 * SHA2[15:12] = 1 or 2. If unknown or inaccessible, pass 0. At EL0 use
 * an OS capability API. SIMD registers must be enabled and usable.
 */
#if defined(__ARM_NEON) && (defined(__ARM_FEATURE_SHA2) || \
    (defined(PAD2_SHA256_MULTIVERSION) && defined(__clang__) && defined(__aarch64__)))
#include <arm_neon.h>
#define PAD2_SHA256_HAS_ARM 1
#else
#define PAD2_SHA256_HAS_ARM 0
#endif

typedef struct {
  uint32_t state[8];
  uint64_t bytes;
  uint8_t tail[64];
  void (*blocks)(uint32_t *, const uint8_t *, size_t);
} Pad2Sha256Context;

static const uint32_t Pad2Sha256K[64] = {
  0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
  0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
  0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
  0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
  0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
  0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
  0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
  0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
};

static inline uint32_t Pad2Sha256Rotate(uint32_t x, unsigned n) {
  return (x >> n) | (x << (32 - n));
}

static inline void Pad2Sha256PortableBlocks(uint32_t *s, const uint8_t *p, size_t count) {
  for (; count; --count, p += 64) {
    uint32_t w[64];
    for (unsigned i = 0; i < 16; ++i) {
      const uint8_t *q = p + 4*i;
      w[i] = (uint32_t)q[0]<<24 | (uint32_t)q[1]<<16 | (uint32_t)q[2]<<8 | q[3];
    }
    for (unsigned i = 16; i < 64; ++i) {
      uint32_t x = w[i-15], y = w[i-2];
      uint32_t sigma0 = Pad2Sha256Rotate(x,7) ^ Pad2Sha256Rotate(x,18) ^ (x>>3);
      uint32_t sigma1 = Pad2Sha256Rotate(y,17) ^ Pad2Sha256Rotate(y,19) ^ (y>>10);
      w[i] = w[i-16] + sigma0 + w[i-7] + sigma1;
    }
    uint32_t a=s[0], b=s[1], c=s[2], d=s[3], e=s[4], f=s[5], g=s[6], h=s[7];
    for (unsigned i = 0; i < 64; ++i) {
      uint32_t sum1 = Pad2Sha256Rotate(e,6) ^ Pad2Sha256Rotate(e,11) ^ Pad2Sha256Rotate(e,25);
      uint32_t sum0 = Pad2Sha256Rotate(a,2) ^ Pad2Sha256Rotate(a,13) ^ Pad2Sha256Rotate(a,22);
      uint32_t t1 = h + sum1 + ((e & f) ^ (~e & g)) + Pad2Sha256K[i] + w[i];
      uint32_t t2 = sum0 + ((a & b) ^ (a & c) ^ (b & c));
      h=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
    }
    s[0]+=a; s[1]+=b; s[2]+=c; s[3]+=d; s[4]+=e; s[5]+=f; s[6]+=g; s[7]+=h;
  }
}

#if PAD2_SHA256_HAS_ARM
#if defined(__clang__) && defined(__aarch64__)
__attribute__((target("sha2"), noinline))
#endif
static void Pad2Sha256ArmBlocks(uint32_t *s, const uint8_t *p, size_t count) {
  uint32x4_t abcd = vld1q_u32(s), efgh = vld1q_u32(s+4);
  for (; count; --count, p += 64) {
    uint32x4_t initial0 = abcd, initial1 = efgh, w[4];
    for (unsigned i = 0; i < 4; ++i) {
      uint8x16_t bytes = vld1q_u8(p + 16*i);
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
      bytes = vrev32q_u8(bytes);
#endif
      w[i] = vreinterpretq_u32_u8(bytes);
    }
    for (unsigned i = 0; i < 16; ++i) {
      unsigned j = i & 3;
      if (i >= 4) {
        uint32x4_t partial = vsha256su0q_u32(w[j], w[(j+1)&3]);
        w[j] = vsha256su1q_u32(partial, w[(j+2)&3], w[(j+3)&3]);
      }
      uint32x4_t wk = vaddq_u32(w[j], vld1q_u32(Pad2Sha256K + 4*i));
      uint32x4_t old = abcd;
      abcd = vsha256hq_u32(abcd, efgh, wk);
      efgh = vsha256h2q_u32(efgh, old, wk);
    }
    abcd = vaddq_u32(abcd, initial0);
    efgh = vaddq_u32(efgh, initial1);
  }
  vst1q_u32(s, abcd);
  vst1q_u32(s+4, efgh);
}
#endif

static inline void Pad2Sha256Init(Pad2Sha256Context *ctx, int use_arm) {
  static const uint32_t iv[8] = {
    0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19
  };
  for (unsigned i = 0; i < 8; ++i) ctx->state[i] = iv[i];
  ctx->bytes = 0;
  ctx->blocks = Pad2Sha256PortableBlocks;
#if PAD2_SHA256_HAS_ARM
  if (use_arm) ctx->blocks = Pad2Sha256ArmBlocks;
#else
  (void)use_arm;
#endif
}

static inline void Pad2Sha256Copy(uint8_t *dst, const uint8_t *src, size_t len) {
  for (size_t i = 0; i < len; ++i) dst[i] = src[i];
}

/* Message length must be less than 2^64 bits, per SHA-256. */
static inline void Pad2Sha256Update(Pad2Sha256Context *ctx, const void *data, size_t len) {
  if (len == 0) return;
  const uint8_t *p = (const uint8_t *)data;
  size_t used = ctx->bytes & 63;
  ctx->bytes += len;
  if (used) {
    size_t take = 64 - used;
    if (take > len) take = len;
    Pad2Sha256Copy(ctx->tail + used, p, take);
    if (used + take < 64) return;
    ctx->blocks(ctx->state, ctx->tail, 1);
    p += take;
    len -= take;
  }
  if (len >= 64) {
    ctx->blocks(ctx->state, p, len / 64);
    p += len & ~(size_t)63;
  }
  Pad2Sha256Copy(ctx->tail, p, len & 63);
}

static inline void Pad2Sha256Final(Pad2Sha256Context *ctx, uint8_t digest[32]) {
  size_t used = ctx->bytes & 63;
  uint64_t bits = ctx->bytes << 3;
  ctx->tail[used++] = 0x80;
  if (used > 56) {
    while (used < 64) ctx->tail[used++] = 0;
    ctx->blocks(ctx->state, ctx->tail, 1);
    used = 0;
  }
  while (used < 56) ctx->tail[used++] = 0;
  for (unsigned i = 0; i < 8; ++i) ctx->tail[63-i] = (uint8_t)(bits >> (8*i));
  ctx->blocks(ctx->state, ctx->tail, 1);
  for (unsigned i = 0; i < 32; ++i)
    digest[i] = (uint8_t)(ctx->state[i/4] >> (24-8*(i%4)));
}

static inline void Pad2Sha256(const void *data, size_t len, uint8_t digest[32], int use_arm) {
  Pad2Sha256Context ctx;
  Pad2Sha256Init(&ctx, use_arm);
  Pad2Sha256Update(&ctx, data, len);
  Pad2Sha256Final(&ctx, digest);
}

static inline int Pad2Sha256AutoArm(void) {
#if PAD2_SHA256_HAS_ARM && defined(__aarch64__) && !defined(PAD2_HOST_TEST)
  uint64_t isar0 = 0;
  uint64_t cpacr = 0;
  __asm__ volatile ("mrs %0, id_aa64isar0_el1" : "=r"(isar0));
  __asm__ volatile ("mrs %0, cpacr_el1" : "=r"(cpacr));
  unsigned sha2 = (unsigned)((isar0 >> 12) & 0xFU);
  int simd_on = ((cpacr >> 20) & 0x3U) == 0x3U;
  return (simd_on && (sha2 == 1U || sha2 == 2U)) ? 1 : 0;
#else
  return 0;
#endif
}

static inline int Pad2Sha256Hash(const void *data, size_t len, uint8_t digest[32]) {
  if ((data == NULL && len != 0) || digest == NULL) return 0;
  Pad2Sha256(data, len, digest, Pad2Sha256AutoArm());
  return 1;
}

#endif
