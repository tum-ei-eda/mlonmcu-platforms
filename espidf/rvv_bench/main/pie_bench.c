#include <inttypes.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "pie_config.h"

typedef void (*check_fn)(const void *, const void *, void *);
typedef uint32_t (*bench_fn)(const void *, const void *, void *);
enum operation {
    ADD, SUB, MIN, MAX, AND, OR, XOR, ZERO, LOAD, STORE, NOT,
    MUL, MUL8, QMAC16, QMAC8, NARROW_MUL16, SHL32, ASR32, LSR32, DOT16, DOT8, MUL_ADD, MUL_MUL
};

#define PIE_CASE(ID, OP, GROUP, LABEL, CAPTURE, SAR, ...) \
    void pie_check_##ID(const void *, const void *, void *); \
    uint32_t pie_bench_##ID(const void *, const void *, void *);
#include "pie_cases.def"
#undef PIE_CASE

static const struct {
    const char *name;
    enum operation op;
    unsigned group;
    check_fn check;
    bench_fn bench;
} cases[] = {
#define PIE_CASE(ID, OP, GROUP, LABEL, CAPTURE, SAR, ...) \
    {LABEL, OP, GROUP, pie_check_##ID, pie_bench_##ID},
#include "pie_cases.def"
#undef PIE_CASE
};

static const char *groups[] = {
    "Calibration", "Independent-input instructions", "Dependent instruction chains",
    "Accumulators and fused memory instructions", "Producer/consumer sequences"
};

/* Internal DRAM, including saturation boundaries and signed comparisons. */
static int16_t lhs[8] __attribute__((aligned(16))) = {-32768, 32767, -30000, 30000, -17, 17, 0, -1};
static int16_t rhs[8] __attribute__((aligned(16))) = {-1, 1, 1000, -1000, 19, -8, -1, 1};
static uint16_t output[32] __attribute__((aligned(16)));

static int32_t clamp(int32_t value, int32_t low, int32_t high) {
    return value < low ? low : value > high ? high : value;
}

static uint16_t expected(enum operation op, unsigned lane) {
    int16_t a = lhs[lane], b = rhs[lane];
    int32_t product = clamp((int32_t)a * b, INT16_MIN, INT16_MAX);
    switch (op) {
        case ADD: return (uint16_t)clamp((int32_t)a + b, INT16_MIN, INT16_MAX);
        case SUB: return (uint16_t)clamp((int32_t)a - b, INT16_MIN, INT16_MAX);
        case MUL: return (uint16_t)product;
        /* SRCMB with selection 0 extracts low bits without saturation. */
        case NARROW_MUL16: return (uint16_t)((int32_t)a * b);
        case MUL_ADD: return (uint16_t)clamp(product + b, INT16_MIN, INT16_MAX);
        case MUL_MUL: return (uint16_t)clamp(product * b, INT16_MIN, INT16_MAX);
        case MIN: return (uint16_t)(a < b ? a : b);
        case MAX: return (uint16_t)(a > b ? a : b);
        case AND: return (uint16_t)a & (uint16_t)b;
        case OR: return (uint16_t)a | (uint16_t)b;
        case XOR: return (uint16_t)a ^ (uint16_t)b;
        case NOT: return (uint16_t)~a;
        case ZERO: return 0;
        case LOAD:
        case STORE: return (uint16_t)a;
        case MUL8: {
            uint16_t value = 0;
            for (unsigned byte = 0; byte < 2; ++byte) {
                int8_t x = (uint16_t)a >> (byte * 8), y = (uint16_t)b >> (byte * 8);
                int32_t product8 = (int32_t)x * y;
                uint8_t result = (uint8_t)clamp(product8, INT8_MIN, INT8_MAX);
                value |= (uint16_t)result << (byte * 8);
            }
            return value;
        }
        case SHL32:
        case ASR32:
        case LSR32: {
            unsigned lo = lane & ~1U;
            uint32_t value = (uint16_t)lhs[lo] | ((uint32_t)(uint16_t)lhs[lo + 1] << 16);
            if (op == SHL32) value <<= 1;
            else if (op == ASR32) value = (uint32_t)((int32_t)value >> 1);
            else value >>= 1;
            return (uint16_t)(value >> ((lane & 1) * 16));
        }
        default: return 0;
    }
}

static int64_t expected_dot(enum operation op) {
    int64_t sum = 0;
    if (op == DOT16) {
        for (unsigned lane = 0; lane < 8; ++lane) sum += (int32_t)lhs[lane] * rhs[lane];
    } else {
        for (unsigned lane = 0; lane < 16; ++lane) {
            int8_t a = ((const uint8_t *)lhs)[lane], b = ((const uint8_t *)rhs)[lane];
            sum += (int32_t)a * b;
        }
    }
    return sum;
}

static int64_t decode_xacc(const uint32_t words[2]) {
    uint64_t bits = words[0] | ((uint64_t)(words[1] & 0xffU) << 32);
    int64_t value = (int64_t)bits;
    if (bits & (UINT64_C(1) << 39)) value -= INT64_C(1) << 40;
    return value;
}

int mlonmcu_init(void) {
    /* ESP-IDF initializes the task's PIE context on first use. Check one
     * execution of every test before any timed repetition. Accumulators and
     * SAR are reset by each assembly entry point, outside the timing window.
     */
    unsigned failures = 0;
    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        memset(output, 0xa5, sizeof(output));
        cases[i].check(lhs, rhs, output);
        if (cases[i].op == QMAC16 || cases[i].op == QMAC8) {
            unsigned lanes = cases[i].op == QMAC16 ? 8 : 16;
            for (unsigned lane = 0; lane < lanes; ++lane) {
                int64_t actual, ref;
                if (cases[i].op == QMAC16) {
                    memcpy(&actual, (const uint8_t *)output + lane * 8, 8);
                    ref = (int32_t)lhs[lane] * rhs[lane];
                } else {
                    int32_t word;
                    memcpy(&word, (const uint8_t *)output + lane * 4, 4);
                    actual = word;
                    int8_t a = ((const uint8_t *)lhs)[lane], b = ((const uint8_t *)rhs)[lane];
                    ref = (int32_t)a * b;
                }
                if (actual != ref) {
                    printf("PIE validation FAILED: %s accumulator lane %u: got %" PRId64 " expected %" PRId64 "\n",
                           cases[i].name, lane, actual, ref);
                    ++failures;
                    break;
                }
            }
            continue;
        }
        if (cases[i].op == DOT16 || cases[i].op == DOT8) {
            uint32_t words[2];
            memcpy(words, output, sizeof(words));
            int64_t actual = decode_xacc(words);
            int64_t ref = expected_dot(cases[i].op);
            if (actual != ref) {
                printf("PIE validation FAILED: %s: got %" PRId64 " expected %" PRId64 "\n",
                       cases[i].name, actual, ref);
                ++failures;
            }
            continue;
        }
        for (unsigned lane = 0; lane < 8; ++lane) {
            uint16_t ref = expected(cases[i].op, lane);
            if (output[lane] != ref) {
                printf("PIE validation FAILED: %s lane %u: got %04x expected %04x\n",
                       cases[i].name, lane, (unsigned)output[lane], (unsigned)ref);
                ++failures;
                break;
            }
        }
    }
    if (failures) return 1;
    printf("PIE validation PASS: %u cases\n", (unsigned)(sizeof(cases) / sizeof(cases[0])));
    printf("# Benchmark Unit: Cycles / test iteration\n");
    printf("# Benchmark Info: PIE v1 (Xespv2p1); correctness checks passed; IRAM code; "
           "aligned hot internal DRAM; median of %d samples; %d x %d test iterations/sample; "
           "single-instruction rows: cycles/instruction; 2-instruction rows: cycles/sequence; "
           "chains feed results back into the next instruction; accumulators have implicit dependencies; "
           "arithmetic values evolve during chains; includes loop/counter overhead and interrupts\n",
           PIE_RUNS, PIE_UNROLL, PIE_LOOPS);
    return 0;
}

int mlonmcu_run(void) {
    unsigned previous_group = UINT_MAX;
    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        if (cases[i].group != previous_group) {
            printf("# Benchmark Group: %s\n", groups[cases[i].group]);
            previous_group = cases[i].group;
        }
        uint32_t samples[PIE_RUNS];
        for (unsigned run = 0; run < PIE_RUNS; ++run) samples[run] = cases[i].bench(lhs, rhs, output);
        for (unsigned j = 1; j < PIE_RUNS; ++j) {
            uint32_t value = samples[j];
            unsigned k = j;
            while (k > 0 && samples[k - 1] > value) {
                samples[k] = samples[k - 1];
                --k;
            }
            samples[k] = value;
        }
        uint64_t count = PIE_UNROLL * PIE_LOOPS;
        uint32_t hundredths = ((uint64_t)samples[PIE_RUNS / 2] * 100 + count / 2) / count;
        printf("<tr><td>%s</td><td>%" PRIu32 ".%02" PRIu32 "</td></tr>\n",
               cases[i].name, hundredths / 100, hundredths % 100);
    }
    return 0;
}

int mlonmcu_check(void) { return 0; }
int mlonmcu_deinit(void) { return 0; }
