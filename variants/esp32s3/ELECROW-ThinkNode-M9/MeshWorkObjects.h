#pragma once
#include "MeshWorkProtocol.h"
#include <string>

namespace flipctl::meshwork::wire
{
constexpr uint8_t OBJECT_VERSION = 3;
enum Feature : uint8_t { Resources = 1, Commands = 2, Log = 4, Selective = 8 };
enum class Progress { Ignore, Advanced, Complete, Invalid };

class Objects
{
    struct Workspace;
    Workspace *work = nullptr;
    uint64_t mask = 0;
    uint16_t length = 0;
    uint8_t method = 0, count = 0, received = 0;
    bool full = false, verified = false;

    bool decode();
    void restart(bool literal);

  public:
    static constexpr size_t LIMIT = 8192, SLOTS = 128, BUDGET = 128 * 1024;
    Objects() = default;
    Objects(const Objects &) = delete;
    Objects &operator=(const Objects &) = delete;
    ~Objects();
    void clear();
    bool begin(const Frame &plain, Frame &packet, const Frame *retry = nullptr);
    Progress append(const uint8_t *p, size_t size);
    bool repair(Frame &packet, bool selective);
    void accept();
    void invalidate(uint32_t task);
    bool cached(uint8_t op, uint32_t task, std::string &out);
    uint8_t parts() const { return count; }
    uint8_t done() const { return received; }
    uint32_t task() const;
    uint8_t state() const;
    const uint8_t *data() const;
    size_t size() const;
};
} // namespace flipctl::meshwork::wire
