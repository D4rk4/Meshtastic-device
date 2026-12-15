// Host tests cover lossless reconstruction, cache receipts, recovery and wire bounds.
#include "MeshWorkProtocol.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
using namespace flipctl::meshwork;

Frame make(uint64_t id, const std::string &body, bool reply = false)
{
    Frame frame{};
    memcpy(frame.bytes, "MW\2", 3);
    frame.bytes[3] = reply ? 132 : 4;
    for (int i = 0; i < 8; i++)
        frame.bytes[4 + i] = id >> (8 * i);
    memcpy(frame.bytes + 18, body.data(), body.size());
    frame.size = 18 + body.size();
    return frame;
}

int main()
{
    using wire::Result;
    assert(wire::checksum((const uint8_t *)"123456789", 9) == 0xe3069283);
    wire::Codec a, b;
    Frame packet{}, decoded{}, miss{}, answer{};
    std::mt19937 rnd(9805);
    unsigned counts[3]{};
    auto send = [&](wire::Codec &src, wire::Codec &dst, const Frame &frame) {
        assert(src.encode(frame, packet));
        assert(packet.size <= 187);
        const auto mode = packet.bytes[18] & 3;
        assert(mode < 3);
        counts[mode]++;
        assert(dst.decode(packet.bytes, packet.size, decoded) == Result::Complete);
        assert(decoded.size == frame.size && !memcmp(frame.bytes, decoded.bytes, frame.size));
        dst.accept(decoded, packet.bytes);
        return mode;
    };
    const std::string base = "The quick brown fox jumps over the lazy dog. Compile firmware / compare metrics / review changes.";
    assert(send(a, b, make(11, base)) == 0);
    assert(send(a, b, make(12, base)) == 0);
    send(b, a, make(12, "accepted", true));
    assert(send(a, b, make(13, base + " 中文")) == 2);
    packet.bytes[20] ^= 1;
    assert(b.decode(packet.bytes, packet.size, miss) == Result::Missing);
    packet.bytes[20] ^= 1;
    b.reset();
    assert(b.decode(packet.bytes, packet.size, miss) == Result::Missing);
    auto stale = miss;
    stale.bytes[4]++;
    assert(a.decode(stale.bytes, stale.size, decoded) == Result::Invalid);
    assert(a.decode(miss.bytes, miss.size, decoded) == Result::Repair);
    assert(a.decode(miss.bytes, miss.size, decoded) == Result::Invalid);
    assert(a.encode(make(13, base + " 中文"), answer, true));
    assert(b.decode(answer.bytes, answer.size, decoded) == Result::Complete);
    assert(send(a, b, make(14, std::string(160, 'a'))) == 1);
    for (size_t n = 0; n < packet.size; n++)
        assert(b.decode(packet.bytes, n, decoded) != Result::Complete);
    packet.bytes[20] ^= 1;
    assert(b.decode(packet.bytes, packet.size, decoded) == Result::Invalid);
    for (unsigned i = 0; i < 5000; i++) {
        std::string data(rnd() % 161, 0);
        for (char &x : data)
            x = char(rnd() % (i % 2 ? 4 : 256));
        if (i % 4 == 0)
            data = base + std::to_string(i);
        send(a, b, make(i + 100, data));
        send(b, a, make(i + 100, i % 3 ? data : std::string{}, true));
    }
    assert(counts[0] && counts[1] && counts[2]);
    printf("PASS RAW=%u LZ=%u DRE=%u codec=%zu bytes\n", counts[0], counts[1], counts[2], sizeof(a));
}
