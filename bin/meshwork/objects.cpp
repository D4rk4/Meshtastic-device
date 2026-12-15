// Host regression for the M9 object receiver. A partial, stale or corrupt reply must
// never replace a verified result, and a repair must not reissue the user's command.
#include "MeshWorkObjects.h"
#include <SHA256.h>
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>

using namespace flipctl::meshwork;
using namespace flipctl::meshwork::wire;

static std::vector<Frame> response(const Frame &q, const std::string &text, uint8_t mode, const std::string &data)
{
    std::string body(23, '\0');
    memcpy(body.data(), q.bytes + 12, 4);
    body[4] = 9;
    body[5] = char(text.size());
    body[6] = char(text.size() >> 8);
    SHA256 hash;
    hash.update(text.data(), text.size());
    hash.finalize(body.data() + 7, 16);
    body += data;
    std::vector<Frame> packets((body.size() + 172) / 173);
    for (size_t i = 0; i < packets.size(); ++i) {
        auto &f = packets[i];
        memcpy(f.bytes, q.bytes, 12);
        f.bytes[3] = mode;
        f.bytes[12] = i;
        f.bytes[13] = packets.size();
        const size_t n = std::min<size_t>(173, body.size() - i * 173);
        memcpy(f.bytes + 14, body.data() + 173 * i, n);
        f.size = 14 + n;
    }
    return packets;
}

int main()
{
    // A compact control must bind to the request ID, operation and page.
    Frame req{}, sent{};
    req.size = HEADER;
    memcpy(req.bytes, "MW\3", 3);
    req.bytes[4] = 1;
    req.bytes[12] = 42;
    for (uint8_t op = 1; op <= 14; ++op) {
        req.bytes[3] = op;
        req.bytes[16] = isList(op) ? 7 : 0;
        if (isObject(op)) {
            assert(!encodeControl(req, sent));
            continue;
        }
        assert(encodeControl(req, sent));
        assert(sent.size == (op == Overview ? 12U : op == Tasks ? 17U : isList(op) ? 13U : 16U));
        Frame reply = sent;
        reply.bytes[3] = 0x90 | op;
        if (op == Overview)
            reply.size = 16;
        else if (isList(op)) {
            reply.bytes[12] = 7;
            reply.bytes[13] = 1;
            reply.size = 14;
        } else {
            reply.bytes[16] = op == Approval ? 5 : 9;
            reply.bytes[17] = 'x';
            reply.size = 18;
        }
        Control out;
        assert(decodeControl(req, reply.bytes, reply.size, out));
        if (isList(op))
            assert(out.page == 7 && out.more);
        if (op == Approval)
            assert(out.id == 42 && out.state == 5);
        for (unsigned offset : {2, 3, 7}) {
            reply.bytes[offset] ^= 1;
            assert(!decodeControl(req, reply.bytes, reply.size, out));
            reply.bytes[offset] ^= 1;
        }
        if (isList(op) || op == Read || op == Stop) {
            ++reply.bytes[12];
            assert(!decodeControl(req, reply.bytes, reply.size, out));
        }
    }
    puts("PASS compact control requests and typed replies, all 14 operations classified");
    Objects receiver;
    Frame p{}, q{}, repair{};
    p.size = HEADER;
    memcpy(p.bytes, "MW\3", 3);
    p.bytes[3] = 13;
    p.bytes[4] = 1;
    p.bytes[12] = 42;
    auto feed = [&](const Frame &f) { return receiver.append(f.bytes, f.size); };
    const std::string original(8192, 'x');
    assert(receiver.begin(p, q) && q.size == 18 && q.bytes[2] == 3);
    auto packets = response(q, original, 128, original);
    assert(packets.size() == 48);
    for (size_t i = 48; i-- > 0;) {
        if (i == 6)
            continue;
        assert(feed(packets[i]) == Progress::Advanced);
        assert(feed(packets[i]) == Progress::Ignore);
    }
    assert(receiver.repair(repair, true) && repair.bytes[3] == 31 && repair.bytes[12] == 0 && repair.bytes[13] == 64);
    assert(feed(packets[6]) == Progress::Complete);
    receiver.accept();
    std::string read;
    assert(receiver.cached(13, 42, read) && read == original && !receiver.cached(7, 42, read));
    ++p.bytes[4];
    assert(receiver.begin(p, q) && q.size == 34 && q.bytes[16] == 16);
    assert(feed(packets[0]) == Progress::Ignore);
    assert(feed(response(q, original, 130, "")[0]) == Progress::Complete);
    receiver.accept();
    assert(receiver.begin(p, q));
    const std::string edited = original.substr(0, 8000) + "A" + original.substr(8100);
    assert(feed(response(q, edited, 131, std::string("\x40\x1f\x5c\x00", 4) + "A")[0]) == Progress::Complete);
    receiver.accept();
    assert(receiver.cached(13, 42, read) && read == edited);
    assert(receiver.begin(p, q));
    assert(feed(response(q, edited, 131, std::string(4, '\xff'))[0]) == Progress::Invalid);
    receiver.accept();
    assert(receiver.repair(repair, false) && repair.bytes[3] == 30 && repair.size == 12 &&
           !memcmp(repair.bytes + 4, q.bytes + 4, 8));
    assert(!receiver.repair(repair, false));
    assert(feed(response(q, edited, 130, "")[0]) == Progress::Ignore);
    assert(feed(response(q, "a", 128, "b")[0]) == Progress::Invalid);
    assert(receiver.cached(13, 42, read) && read == edited);
    const std::string compressed("\x73\x74\x1c\x05\xa3\x60\x14\x8c\x54\x00\x00", 11);
    for (bool valid : {false, true}) {
        assert(receiver.begin(p, q));
        const auto frame = response(q, std::string(1024, 'A'), 129, compressed + (valid ? "" : "!"))[0];
        assert(feed(frame) == (valid ? Progress::Complete : Progress::Invalid));
    }
    receiver.accept();
    assert(receiver.cached(13, 42, read) && read == std::string(1024, 'A'));
    receiver.invalidate(42);
    assert(!receiver.cached(13, 42, read));
    p.bytes[3] = 5;
    p.size = HEADER + 153;
    memset(p.bytes + HEADER, 'x', 153);
    assert(receiver.begin(p, q) && q.size == MAX_PACKET);
    auto retry = q;
    receiver.clear();
    assert(receiver.begin(p, q, &retry) && !memcmp(q.bytes, retry.bytes, q.size));
    assert(feed(response(q, original, 130, "")[0]) == Progress::Invalid);
    p.size += 7;
    assert(receiver.begin(p, q) && q.size == 178 && !q.bytes[16]);
    receiver.clear();
    p.bytes[3] = 13;
    p.size = HEADER;
    for (int id = 1; id <= 17; ++id) {
        p.bytes[12] = id;
        assert(receiver.begin(p, q));
        for (auto &f : response(q, original, 128, original))
            feed(f);
        receiver.accept();
    }
    assert(!receiver.cached(13, 1, read) && receiver.cached(13, 2, read));
    assert(receiver.begin(p, q));
    auto conflict = response(q, original, 128, original).front();
    assert(feed(conflict) == Progress::Advanced);
    conflict.bytes[21] ^= 1;
    assert(feed(conflict) == Progress::Invalid);
    receiver.clear();
    assert(!receiver.cached(13, 2, read));
    puts("PASS MW3 reassembly, repair, integrity, cache bounds and retries");
}
