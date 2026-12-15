#pragma once
#include "MeshWork.h"

namespace flipctl::meshwork::wire
{
constexpr size_t HEADER = 18, BLOCK = 160, MAX_PACKET = HEADER + 1 + 8 + BLOCK;
constexpr uint8_t VERSION = 2, RAW = 0, LZ = 1, DRE = 2, MISS = 3, RECEIPT = 4;
constexpr size_t WINDOW = 8;
enum class Result { Invalid, Complete, Missing, Repair };

struct Block {
    uint64_t id = 0;
    uint8_t size = 0;
    uint8_t data[BLOCK]{};
};

struct Store {
    virtual bool load(uint64_t id, Block &out) = 0;
    virtual void save(const Block &block) = 0;
    virtual ~Store() = default;
};

uint64_t token(const uint8_t *p);
uint32_t checksum(const uint8_t *data, size_t size);

// One instance per authenticated peer. No dynamic allocation, one in-flight request.
class Codec
{
    Block sent[WINDOW]{}, received[WINDOW]{};
    bool confirmed[WINDOW]{};
    size_t tx = 0, rx = 0;
    uint64_t receipt = 0, lastRef = 0, lastId = 0;
    uint8_t lastOp = 0, lastPage = 0;
    Store *store = nullptr;
    Block scratch{};

  public:
    void reset(Store *backend = nullptr);
    bool encode(const Frame &plain, Frame &packet, bool literal = false);
    Result decode(const uint8_t *p, size_t size, Frame &plain);
    // Only after the application has validated the decoded frame.
    void accept(const Frame &plain, const uint8_t *packet);
};
} // namespace flipctl::meshwork::wire
