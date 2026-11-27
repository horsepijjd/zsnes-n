/* RFC 1951 reader for ROM images. The output allocation also serves as the
 * sliding window. Input and output sizes are supplied by the archive reader. */
#include <string.h>
#include <stddef.h>

typedef struct {
    const unsigned char *next, *end;
    unsigned value, available;
    int failed;
} Bits;

static unsigned take(Bits *bits, unsigned count)
{
    unsigned result;
    while (bits->available < count) {
        if (bits->next == bits->end) { bits->failed = 1; return 0; }
        bits->value |= (unsigned)*bits->next++ << bits->available;
        bits->available += 8;
    }
    result = bits->value & ((1u << count) - 1);
    bits->available -= count;
    bits->value >>= count;
    return result;
}

typedef struct {
    unsigned short count[16], symbols[288];
} Codes;

static int build(Codes *tree, const unsigned char *length, unsigned n)
{
    unsigned offsets[16], i, index = 0;
    int free_codes = 1;
    memset(tree->count, 0, sizeof(tree->count));
    for (i = 0; i < n; ++i) if (length[i]) ++tree->count[length[i]];
    for (i = 1; i <= 15; ++i) {
        free_codes = 2 * free_codes - tree->count[i];
        if (free_codes < 0) return 0;
        offsets[i] = index;
        index += tree->count[i];
    }
    for (i = 0; i < n; ++i)
        if (length[i]) tree->symbols[offsets[length[i]]++] = (unsigned short)i;
    return 1;
}

static int symbol(Bits *bits, const Codes *codes)
{
    unsigned code = 0, first = 0, index = 0, length;
    for (length = 1; length <= 15; ++length) {
        unsigned count = codes->count[length];
        code = 2 * code + take(bits, 1);
        if (bits->failed) break;
        if (code - first < count) return codes->symbols[index + code - first];
        index += count;
        first = 2 * (first + count);
    }
    return -1;
}

static int tables(Bits *bits, unsigned type, Codes *literal, Codes *distance)
{
    static const unsigned char order[] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
    unsigned char lens[320], alphabet[19] = {0};
    unsigned i = 0, nl, nd, nc;
    Codes lengths;
    if (type == 1) {
        memset(lens, 8, 144);
        memset(lens + 144, 9, 112);
        memset(lens + 256, 7, 24);
        memset(lens + 280, 8, 8);
        memset(lens + 288, 5, 32);
        return build(literal, lens, 288) && build(distance, lens + 288, 32);
    }
    nl = 257 + take(bits, 5);
    nd = 1 + take(bits, 5);
    nc = 4 + take(bits, 4);
    if (nl > 286 || nd > 32) return 0;
    for (i = 0; i < nc; ++i) alphabet[order[i]] = (unsigned char)take(bits, 3);
    if (!build(&lengths, alphabet, 19)) return 0;
    i = 0;
    while (i < nl + nd) {
        int s = symbol(bits, &lengths);
        unsigned repeat = 1, len;
        if (s < 0) return 0;
        if (s < 16) len = (unsigned)s;
        else if (s == 16) {
            if (!i) return 0;
            len = lens[i - 1];
            repeat = 3 + take(bits, 2);
        } else {
            len = 0;
            repeat = s == 17 ? 3 + take(bits, 3) : 11 + take(bits, 7);
        }
        if (bits->failed || repeat > nl + nd - i) return 0;
        memset(lens + i, len, repeat);
        i += repeat;
    }
    return lens[256] && build(literal, lens, nl) && build(distance, lens + nl, nd);
}

int InflateROM(const unsigned char *src, size_t size, unsigned char *out, size_t expected)
{
    static const unsigned short lengths[] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,
        35,43,51,59,67,83,99,115,131,163,195,227,258};
    Bits bits = {src, src + size, 0, 0, 0};
    size_t used = 0;
    unsigned last;
    do {
        unsigned type;
        last = take(&bits, 1);
        type = take(&bits, 2);
        if (type == 0) {
            unsigned len, inverse;
            bits.available = bits.value = 0;
            len = take(&bits, 16);
            inverse = take(&bits, 16);
            if (bits.failed || (len ^ inverse) != 65535 || len > expected - used ||
                (size_t)(bits.end - bits.next) < len) return 0;
            memcpy(out + used, bits.next, len);
            bits.next += len;
            used += len;
        } else {
            Codes literal, distance;
            int s;
            if (type == 3 || !tables(&bits, type, &literal, &distance)) return 0;
            while ((s = symbol(&bits, &literal)) != 256) {
                unsigned length, back, extra, idx;
                if (s < 0 || s > 285) return 0;
                if (s < 256) {
                    if (used == expected) return 0;
                    out[used++] = (unsigned char)s;
                    continue;
                }
                idx = s - 257;
                extra = idx < 8 || idx == 28 ? 0 : idx / 4 - 1;
                length = lengths[idx] + take(&bits, extra);
                s = symbol(&bits, &distance);
                if (s < 0 || s > 29) return 0;
                extra = s < 4 ? 0 : (unsigned)s / 2 - 1;
                back = s < 4 ? (unsigned)s + 1 : ((2u + (s & 1)) << extra) + 1 + take(&bits, extra);
                if (bits.failed || back > used || length > expected - used) return 0;
                while (length--) { out[used] = out[used - back]; ++used; }
            }
        }
    } while (!last);
    return !bits.failed && used == expected && bits.next == bits.end;
}
