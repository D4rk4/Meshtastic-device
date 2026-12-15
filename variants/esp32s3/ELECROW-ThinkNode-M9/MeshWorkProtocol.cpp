#ifdef M9_FLIPCTL_FOCUS
#include "MeshWorkProtocol.h"
#include <algorithm>
#include <cstring>

namespace flipctl::meshwork::wire
{
namespace
{
constexpr size_t MIN_CACHE = 32;
void put(uint8_t *p, uint64_t value, unsigned n)
{
    while (n--) {
        *p++ = uint8_t(value);
        value >>= 8;
    }
}

bool validHeader(const uint8_t *p)
{
    uint8_t op = p[3] & 127;
    return !memcmp(p, "MW\2", 3) && token(p + 4) && ((op >= 1 && op <= 14) || p[3] == 255) &&
           (p[3] < 128 ? p[17] == 0 : (p[17] & 127) <= 10);
}

void remember(Block &b, const Frame &frame)
{
    b.id = token(frame.bytes + 4);
    b.size = frame.size - HEADER;
    memcpy(b.data, frame.bytes + HEADER, b.size);
}

// Greedy longest match. LZ can overlap; dictionary positions are absolute.
size_t pack(const uint8_t *src, size_t n, const Block *base, uint8_t *out, size_t budget)
{
    size_t used = 0, literals = 0;
    for (size_t i = 0; i < n;) {
        size_t best = 2;
        uint8_t pos = 0, kind = 0;
        auto scan = [&](const uint8_t *data, size_t end, size_t bound, bool external) {
            for (size_t j = 0; j < end && best < 66; ++j) {
                size_t limit = std::min({n - i, bound - j, size_t(66)});
                if (limit <= best || data[j] != src[i])
                    continue;
                size_t k = 1;
                while (k < limit && data[j + k] == src[i + k])
                    ++k;
                if (k > best) {
                    best = k;
                    pos = external ? j : i - j;
                    kind = external ? 192 : 128;
                }
            }
        };
        scan(src, i, n, false);
        if (base)
            scan(base->data, base->size, base->size, true);
        if (used + 2 > budget)
            return 0;
        if (kind) {
            out[used++] = kind + best - 3;
            out[used++] = pos;
            i += best;
            literals = 0;
        } else {
            if (!literals)
                out[used++] = 0;
            out[used - literals - 1] = literals;
            out[used++] = src[i++];
            literals = (literals + 1) % 128;
        }
    }
    return used;
}

bool unpack(const uint8_t *p, size_t n, const Block *base, uint8_t *out, size_t goal)
{
    size_t used = 0;
    bool referenced = false;
    while (n) {
        const uint8_t t = *p++;
        --n;
        const size_t count = t < 128 ? t + 1 : (t & 63) + 3;
        if (count > goal - used)
            return false;
        if (t < 128) {
            if (count > n)
                return false;
            memcpy(out + used, p, count);
            p += count;
            n -= count;
        } else {
            if (!n)
                return false;
            uint8_t pos = *p++;
            --n;
            if (t < 192) {
                if (!pos || pos > used)
                    return false;
                for (size_t i = 0; i < count; ++i)
                    out[used + i] = out[used + i - pos];
            } else {
                if (!base || pos + count > base->size)
                    return false;
                memcpy(out + used, base->data + pos, count);
                referenced = true;
            }
        }
        used += count;
    }
    return used == goal && (!base || referenced);
}
} // namespace

uint64_t token(const uint8_t *p)
{
    uint64_t id = 0;
    for (unsigned i = 0; i < 8; i++)
        id |= uint64_t(p[i]) << (8 * i);
    return id;
}

uint32_t checksum(const uint8_t *data, size_t size)
{
    uint32_t crc = ~0U;
    while (size--) {
        crc ^= *data++;
        for (int i = 0; i < 8; i++)
            crc = (crc >> 1) ^ ((crc & 1) ? 0x82f63b78U : 0U);
    }
    return ~crc;
}

void Codec::reset(Store *backend)
{
    for (size_t i = 0; i < WINDOW; ++i) {
        sent[i] = {};
        received[i] = {};
        confirmed[i] = false;
    }
    tx = rx = 0;
    receipt = lastId = lastRef = 0;
    store = backend;
    scratch = {};
}

bool Codec::encode(const Frame &plain, Frame &packet, bool literal)
{
    if (plain.size < HEADER || plain.size > HEADER + BLOCK || !validHeader(plain.bytes))
        return false;
    static_assert(sizeof(packet.bytes) >= MAX_PACKET);
    packet = plain;
    auto p = packet.bytes;
    lastId = token(p + 4);
    lastOp = p[3];
    lastPage = p[16];
    lastRef = 0;
    size_t start = HEADER + 1;
    p[HEADER] = RAW;
    if (receipt) {
        p[HEADER] |= RECEIPT;
        put(p + start, receipt, 8);
        start += 8;
        receipt = 0;
    }
    const size_t n = plain.size - HEADER;
    const auto src = plain.bytes + HEADER;
    memcpy(p + start, src, n);
    size_t best = n;
    if (!literal && n > 7) {
        uint8_t work[BLOCK]{};
        const uint32_t crc = checksum(plain.bytes, plain.size);
        for (size_t i = 0; i <= WINDOW; ++i) {
            const auto *base = i ? &sent[i - 1] : nullptr;
            const size_t overhead = base ? 13 : 5;
            if (best <= overhead + 2)
                break;
            if (base && (!confirmed[i - 1] || !base->id || base->id == lastId))
                continue;
            const size_t len = pack(src, n, base, work, best - overhead - 1);
            if (!len)
                continue;
            best = overhead + len;
            p[HEADER] = (p[HEADER] & RECEIPT) | (base ? DRE : LZ);
            p[start] = n;
            put(p + start + 1, crc, 4);
            lastRef = base ? base->id : 0;
            if (base)
                put(p + start + 5, base->id, 8);
            memcpy(p + start + overhead, work, len);
        }
    }
    packet.size = start + best;
    if (n >= MIN_CACHE && lastOp != 255) {
        size_t slot = tx;
        for (size_t i = 0; i < WINDOW; i++)
            if (sent[i].id == lastId)
                slot = i;
        if (slot == tx)
            tx = (tx + 1) % WINDOW;
        remember(sent[slot], plain);
        confirmed[slot] = false;
    }
    return true;
}

Result Codec::decode(const uint8_t *p, size_t size, Frame &plain)
{
    if (size < HEADER + 1 || size > MAX_PACKET || !validHeader(p) || p[HEADER] > 6)
        return Result::Invalid;
    const auto kind = p[HEADER] & 3;
    if (kind == MISS) {
        if (size != HEADER + 9 || !lastRef || lastId != token(p + 4) || lastOp != p[3] || lastPage != p[16] ||
            lastRef != token(p + HEADER + 1))
            return Result::Invalid;
        // A peer restart can invalidate every old receipt, not only this locator.
        for (auto &ok : confirmed)
            ok = false;
        lastRef = 0;
        return Result::Repair;
    }
    const size_t start = HEADER + 1 + ((p[HEADER] & RECEIPT) ? 8 : 0);
    if (size < start || size - start > BLOCK || (start > HEADER + 1 && !token(p + HEADER + 1)))
        return Result::Invalid;
    plain = {};
    memcpy(plain.bytes, p, HEADER);
    const auto data = p + start;
    const size_t n = size - start;
    if (kind == RAW) {
        memcpy(plain.bytes + HEADER, data, n);
        plain.size = HEADER + n;
        return Result::Complete;
    }
    size_t prefix = kind == DRE ? 13 : 5;
    if (n <= prefix || data[0] > BLOCK || n >= data[0])
        return Result::Invalid;
    const Block *base = nullptr;
    uint64_t ref = 0;
    if (kind == DRE) {
        ref = token(data + 5);
        if (!ref || ref == token(p + 4))
            return Result::Invalid;
        for (auto &entry : received)
            if (entry.id == ref)
                base = &entry;
        if (!base && store && store->load(ref, scratch) && scratch.id == ref && scratch.size <= BLOCK)
            base = &scratch;
    }
    plain.size = HEADER + data[0];
    if ((kind != DRE || base) && unpack(data + prefix, n - prefix, base, plain.bytes + HEADER, data[0])) {
        const auto crc = checksum(plain.bytes, plain.size);
        uint8_t expected[4];
        put(expected, crc, 4);
        if (!memcmp(data + 1, expected, 4))
            return Result::Complete;
    }
    if (kind != DRE)
        return Result::Invalid;
    plain.bytes[HEADER] = MISS;
    put(plain.bytes + HEADER + 1, ref, 8);
    plain.size = HEADER + 9;
    return Result::Missing;
}

void Codec::accept(const Frame &plain, const uint8_t *packet)
{
    if (packet[HEADER] & RECEIPT) {
        const auto ack = token(packet + HEADER + 1);
        for (size_t i = 0; i < WINDOW; i++)
            if (sent[i].id == ack)
                confirmed[i] = true;
    }
    if (plain.size < HEADER + MIN_CACHE || plain.size > HEADER + BLOCK || plain.bytes[3] == 255)
        return;
    receipt = token(plain.bytes + 4);
    for (auto &entry : received)
        if (entry.id == receipt)
            return;
    Block &b = received[rx];
    rx = (rx + 1) % WINDOW;
    remember(b, plain);
    if (store)
        store->save(b);
}
} // namespace flipctl::meshwork::wire
#endif
