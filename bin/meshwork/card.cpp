// Use only a newly created, disposable host directory for this test.
#include "MeshWorkCache.h"
#include "storage/PosixStorage.h"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>

using namespace flipctl::meshwork;

static void randomBytes(void *p, size_t n)
{
    std::random_device device;
    auto dst = static_cast<uint8_t *>(p);
    while (n--)
        *dst++ = device();
}

int main(int argc, char **argv)
{
    if (argc != 2 || !std::filesystem::create_directory(argv[1]))
        return 2;
    std::filesystem::create_directories(std::filesystem::path(argv[1]) / "mw2");
    PosixStorage fs(argv[1]);
    wire::Card card;
    uint8_t key[32]{};
    randomBytes(key, 32);
    card.bind(&fs, key, 10, 11, 101, randomBytes);
    wire::Block original{}, loaded{};
    original.id = 1;
    original.size = 160;
    randomBytes(original.data, 160);
    card.save(original);
    assert(card.verified);
    auto path = std::filesystem::path(argv[1]) / "mw2/r00.bin";
    assert(std::filesystem::file_size(path) == 189);
    std::ifstream in(path, std::ios::binary);
    std::string bytes((std::istreambuf_iterator<char>(in)), {});
    assert(bytes.find(std::string((const char *)original.data, 160)) == std::string::npos);
    wire::Card restarted;
    restarted.bind(&fs, key, 10, 11, 101, randomBytes);
    assert(restarted.load(1, loaded) && loaded.size == 160 && !memcmp(original.data, loaded.data, 160));
    card.bind(&fs, key, 10, 12, 101, randomBytes);
    assert(!card.load(1, loaded));
    bytes.back() ^= 1;
    std::ofstream(path, std::ios::binary).write(bytes.data(), bytes.size());
    assert(!restarted.load(1, loaded));
    std::filesystem::resize_file(path, 77);
    assert(!restarted.load(1, loaded));
    original.id = 257;
    restarted.save(original);
    assert(restarted.verified && restarted.load(257, loaded) && !restarted.load(1, loaded));
    restarted.clear();
    assert(!restarted.load(257, loaded));
    puts("PASS encrypted 189-byte record, reload, peer scope, damaged tag, torn write, eviction and detach");
}
