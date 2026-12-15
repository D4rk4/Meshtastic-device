// A host adapter for the same codec as M9. stdin/stdout carry hex, never radio credentials.
#include "MeshWorkProtocol.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <string>

using namespace flipctl::meshwork;

static void output(const char *event, const Frame &frame)
{
    printf("%s ", event);
    for (size_t i = 0; i < frame.size; i++)
        printf("%02x", frame.bytes[i]);
    puts("");
    fflush(stdout);
}

int main()
{
    wire::Codec codec;
    std::string action, hex;
    Frame last{};
    while (std::cin >> action >> hex) {
        Frame frame{}, decoded{};
        if (hex.size() % 2 || hex.size() > 2 * sizeof(frame.bytes))
            return 2;
        for (size_t i = 0; i < hex.size(); i += 2)
            frame.bytes[frame.size++] = std::stoul(hex.substr(i, 2), nullptr, 16);
        if (action == "clear") {
            codec.reset();
            output("cleared", {});
        } else if (action == "encode" || action == "literal") {
            last = frame;
            if (!codec.encode(last, decoded, action == "literal"))
                return 3;
            output("wire", decoded);
        } else if (action == "receive" || action == "inspect") {
            switch (codec.decode(frame.bytes, frame.size, decoded)) {
            case wire::Result::Complete:
                if (action == "receive")
                    codec.accept(decoded, frame.bytes);
                output("data", decoded);
                break;
            case wire::Result::Missing:
                output("miss", decoded);
                break;
            case wire::Result::Repair:
                if (!codec.encode(last, decoded, true))
                    return 4;
                output("repair", decoded);
                break;
            default:
                output("invalid", {});
                break;
            }
        } else
            return 5;
    }
}
