#include <stdio.h>
#include <string.h>
#include <cpuid.h>
#include <go32.h>
#include <pc.h>
#include <sys/farptr.h>
#include <sys/time.h>
#include <wolfssl/options.h>
#include <wolfssl/wolfcrypt/hash.h>
#include "netrng.h"

extern int NetCryptoConfigPath(char *, size_t, const char *);

enum { WARMUP_SAMPLES = 256, BOOT_SAMPLES = 3, JITTER_SAMPLES = 16 };
static unsigned char state[WC_SHA256_DIGEST_SIZE + 1];
static int input_pending;
static int external_seed, timing_used, require_complete;
static unsigned timing_samples, timing_changes;
static unsigned cpu_ecx, cpu_edx;

static void cpu_features(void)
{
    static int checked;
    unsigned eax, ebx;
    if (!checked) {
        __get_cpuid(1, &eax, &ebx, &cpu_ecx, &cpu_edx);
        checked = 1;
    }
}

static int hardware_seed(unsigned char *out, unsigned int size)
{
    unsigned int random, count, tries;
    unsigned char success;
    cpu_features();
    if (!(cpu_ecx & bit_RDRND)) return 0;
    while (size) {
        for (tries = 0; tries < 10; ++tries) {
            __asm__ volatile ("rdrand %0; setc %1" : "=r"(random), "=qm"(success) :: "cc");
            if (success) break;
        }
        if (tries == 10) {
            cpu_ecx &= ~bit_RDRND;
            return 0;
        }
        count = size < sizeof random ? size : sizeof random;
        memcpy(out, &random, count);
        out += count;
        size -= count;
    }
    return 1;
}

static void erase(void *data, size_t size)
{
    volatile unsigned char *p = data;
    while (size--) *p++ = 0;
}

/* Legacy CPUs and emulators can use 32 random bytes supplied by a trusted
   host. Claim the file before opening it and consume it once per process. */
static int load_seed(unsigned char *seed)
{
    char path[1024], claimed[1024];
    FILE *file;
    int ok = 0;
    if (!NetCryptoConfigPath(path, sizeof path, "ZSNES.RND") ||
        !NetCryptoConfigPath(claimed, sizeof claimed, "ZSEED.TMP") ||
        rename(path, claimed)) return 0;
    file = fopen(claimed, "rb");
    if (file) {
        ok = fread(seed, 1, WC_SHA256_DIGEST_SIZE, file) == WC_SHA256_DIGEST_SIZE &&
             fgetc(file) == EOF && !ferror(file);
        fclose(file);
    }
    if (remove(claimed) || !ok) {
        erase(seed, WC_SHA256_DIGEST_SIZE);
        return 0;
    }
    return 1;
}

static unsigned long tsc_low(void)
{
    unsigned long low, high;
    __asm__ volatile ("rdtsc" : "=a"(low), "=d"(high) :: "memory");
    return low;
}

static int warmed(void)
{
    return timing_samples >= WARMUP_SAMPLES && timing_changes >= WARMUP_SAMPLES / 2;
}

/* Keep the entire key bitmap, so releases and changes to a chord are visible.
   Input is supplemental and does not count toward the timing health check. */
static int collect_input(unsigned x, unsigned y, unsigned buttons, const unsigned char *keys)
{
    static unsigned last_x, last_y, last_buttons;
    static unsigned char last_keys[DOS_ENTROPY_KEYS / 8];
    struct {
        unsigned char pool[WC_SHA256_DIGEST_SIZE], bitmap[DOS_ENTROPY_KEYS / 8];
        unsigned x, y, buttons;
        unsigned long tick, tsc;
        struct timeval wall;
    } sample;
    unsigned i;
    int changed;
    if (!keys) return 0;
    memset(&sample, 0, sizeof sample);
    for (i = 0; i < DOS_ENTROPY_KEYS; ++i)
        if (keys[i]) sample.bitmap[i >> 3] |= 1u << (i & 7);
    if (x == last_x && y == last_y && buttons == last_buttons &&
        !memcmp(sample.bitmap, last_keys, sizeof last_keys)) return 0;
    memcpy(sample.pool, state, sizeof sample.pool);
    sample.x = x;
    sample.y = y;
    sample.buttons = buttons;
    sample.tick = _farpeekl(_dos_ds, 0x46c);
    if (cpu_edx & (1u << 4)) sample.tsc = tsc_low();
    gettimeofday(&sample.wall, NULL);
    changed = wc_Sha256Hash((const unsigned char *)&sample, sizeof sample, state) == 0;
    if (changed) {
        input_pending = 1;
        last_x = x;
        last_y = y;
        last_buttons = buttons;
        memcpy(last_keys, sample.bitmap, sizeof last_keys);
    }
    erase(&sample, sizeof sample);
    return changed;
}

int DOSNetEntropyPoll(unsigned x, unsigned y, unsigned buttons, const unsigned char *keys)
{
    static unsigned long last_tick, last_jitter;
    struct {
        unsigned char pool[WC_SHA256_DIGEST_SIZE];
        unsigned long tick;
        struct timeval wall;
        struct { unsigned long delta; unsigned port_bits; } jitter[JITTER_SAMPLES];
    } sample;
    unsigned i;
    unsigned long tick, jitter = 0;
    int input_collected;
    cpu_features();
    input_collected = collect_input(x, y, buttons, keys);
    if (external_seed || warmed() || (cpu_ecx & bit_RDRND)) return input_collected;
    tick = _farpeekl(_dos_ds, 0x46c);
    if (timing_samples && tick == last_tick) return input_collected;
    memset(&sample, 0, sizeof sample);
    memcpy(sample.pool, state, sizeof sample.pool);
    sample.tick = last_tick = tick;
    gettimeofday(&sample.wall, NULL);
    for (i = 0; i < JITTER_SAMPLES; ++i) {
        unsigned long before = cpu_edx & (1u << 4) ? tsc_low() : 0;
        unsigned ports = inportb(0x40);
        ports |= (unsigned)inportb(0x40) << 8;
        ports |= (unsigned)inportb(0x64) << 16;
        ports |= (unsigned)inportb(0x3da) << 24;
        sample.jitter[i].port_bits = ports;
        sample.jitter[i].delta = cpu_edx & (1u << 4) ? tsc_low() - before : 0;
        jitter = (jitter << 7) ^ (jitter >> 25) ^ ports ^ sample.jitter[i].delta;
    }
    if (wc_Sha256Hash((const unsigned char *)&sample, sizeof sample, state) == 0) {
        if (timing_samples < WARMUP_SAMPLES) ++timing_samples;
        if (jitter != last_jitter && timing_changes < WARMUP_SAMPLES / 2) ++timing_changes;
        last_jitter = jitter;
    }
    erase(&sample, sizeof sample);
    return input_collected;
}

const char *DOSNetEntropyStatus(void)
{
    static char status[36];
    cpu_features();
    if (cpu_ecx & bit_RDRND) return "RNG: RDRAND";
    if (external_seed) return "RNG: EXTERNAL SEED";
    if (warmed()) return "RNG: TIMING POOL WARM";
    if (timing_used) return "RNG: TIMING POOL STILL WARMING";
    sprintf(status, "RNG WARMUP: %u%%", timing_samples * 100 / WARMUP_SAMPLES);
    return status;
}

int DOSNetEntropyPrepare(int require_warmup)
{
    unsigned char seed[2 * WC_SHA256_DIGEST_SIZE];
    unsigned spins;
    require_complete = require_warmup;
    if (hardware_seed(seed, 1)) {
        erase(seed, sizeof seed);
        return 1;
    }
    if (!external_seed && load_seed(seed)) {
        memcpy(seed + WC_SHA256_DIGEST_SIZE, state, WC_SHA256_DIGEST_SIZE);
        external_seed = wc_Sha256Hash(seed, sizeof seed, state) == 0;
    }
    erase(seed, sizeof seed);
    if (external_seed || warmed()) return 1;
    if (require_warmup) return 0;
    for (spins = 0; spins < 262144 && timing_samples < BOOT_SAMPLES; ++spins)
        DOSNetEntropyPoll(0, 0, 0, NULL);
    timing_used = timing_samples != 0;
    return timing_used;
}

int DOSNetRandomSeed(unsigned char *out, unsigned int size)
{
    unsigned char block[WC_SHA256_DIGEST_SIZE];
    unsigned char next[WC_SHA256_DIGEST_SIZE];
    unsigned char *start = out;
    unsigned int total = size, count;
    int hardware = hardware_seed(out, size);
    if (hardware && !input_pending) return 0;
    if (!hardware && ((require_complete && !external_seed && !warmed()) ||
        (!external_seed && !timing_used && !warmed()))) {
        if (!DOSNetEntropyPrepare(require_complete)) {
            erase(out, size);
            return -1;
        }
    }
    while (size) {
        state[WC_SHA256_DIGEST_SIZE] = 0;
        if (wc_Sha256Hash(state, sizeof state, block) != 0) break;
        state[WC_SHA256_DIGEST_SIZE] = 1;
        if (wc_Sha256Hash(state, sizeof state, next) != 0) break;
        memcpy(state, next, sizeof next);
        count = size < sizeof block ? size : sizeof block;
        if (hardware) {
            unsigned i;
            for (i = 0; i < count; ++i) out[i] ^= block[i];
        } else {
            memcpy(out, block, count);
        }
        out += count;
        size -= count;
    }
    erase(block, sizeof block);
    erase(next, sizeof next);
    if (!size) {
        input_pending = 0;
        return 0;
    }
    erase(start, total);
    return -1;
}
