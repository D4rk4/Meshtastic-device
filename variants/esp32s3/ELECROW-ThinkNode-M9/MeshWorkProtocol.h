#pragma once
#include "MeshWork.h"

namespace flipctl::meshwork
{
enum Op : uint8_t {
    Spaces = 1,
    Tasks,
    Read,
    Create,
    Reply,
    Stop,
    History,
    Approval,
    Allow,
    Deny,
    Approvals,
    Activity,
    Report,
    Overview
};

namespace wire
{
constexpr uint8_t VERSION = 3, CONTROL = 0x90, ERROR_REPLY = 255;
constexpr size_t PREFIX = 12, HEADER = 18, BLOCK = 160, MAX_PACKET = 187;
constexpr bool isObject(uint8_t op)
{
    return op == Create || op == Reply || op == History || op == Activity || op == Report;
}
constexpr bool isList(uint8_t op)
{
    return op == Spaces || op == Tasks || op == Approvals;
}
bool validPrefix(const uint8_t *data, size_t size);
bool encodeControl(const Frame &request, Frame &packet);
struct Control {
    uint32_t id = 0;
    uint8_t state = 0, page = 0;
    bool more = false;
    const uint8_t *data = nullptr;
    size_t size = 0;
};
bool decodeControl(const Frame &request, const uint8_t *packet, size_t size, Control &out);
} // namespace wire
} // namespace flipctl::meshwork
