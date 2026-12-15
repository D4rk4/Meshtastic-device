#pragma once
#include "MeshWorkProtocol.h"
#include "storage/IStorage.h"
#include <ChaChaPoly.h>
#include <Crypto.h>
#include <cstdio>
#include <cstring>

namespace flipctl::meshwork::wire
{
// Direct-mapped receive cache. A torn or displaced record is always a recoverable miss.
class Card final : public Store
{
    static constexpr size_t NONCE = 12, BODY = 1 + BLOCK, TAG = 16;
    uint8_t secret[32]{};
    uint32_t scope[3]{};
    IStorage *volume = nullptr;
    void (*entropy)(void *, size_t) = nullptr;
    uint8_t packet[NONCE + BODY + TAG]{};
    uint8_t decoded[BODY]{};
    char path[24]{};

    bool start(ChaChaPoly &a, uint64_t id)
    {
        if (!a.setKey(secret, 32) || !a.setIV(packet, NONCE))
            return false;
        a.addAuthData("MW2-RX", 6);
        a.addAuthData(scope, sizeof(scope));
        a.addAuthData(&id, sizeof(id));
        return true;
    }
    void name(uint64_t id) { snprintf(path, sizeof(path), "/mw2/r%02x.bin", static_cast<unsigned>((id >> 1) & 127)); }

  public:
    bool verified = false;
    void clear()
    {
        volume = nullptr;
        verified = false;
        clean(secret);
        clean(decoded);
    }
    void bind(IStorage *storage, const uint8_t *key, uint32_t local, uint32_t peer, uint32_t hash, void (*random)(void *, size_t))
    {
        clear();
        volume = storage;
        entropy = random;
        memcpy(secret, key, sizeof(secret));
        scope[0] = local;
        scope[1] = peer;
        scope[2] = hash;
    }
    bool load(uint64_t id, Block &out) override
    {
        if (!volume)
            return false;
        name(id);
        auto file = volume->open(path, OpenMode::Read);
        if (!file || file->size() != sizeof(packet) || file->read(packet, sizeof(packet)) != int(sizeof(packet)))
            return false;
        file.reset();
        ChaChaPoly a;
        if (!start(a, id))
            return false;
        a.decrypt(decoded, packet + NONCE, BODY);
        const bool ok = a.checkTag(packet + NONCE + BODY, TAG) && decoded[0] >= 32 && decoded[0] <= BLOCK;
        if (ok) {
            out.id = id;
            out.size = decoded[0];
            memcpy(out.data, decoded + 1, out.size);
        }
        clean(decoded);
        return ok;
    }
    void save(const Block &block) override
    {
        verified = false;
        if (!volume || !entropy || !block.id || block.size < 32 || block.size > BLOCK)
            return;
        name(block.id);
        entropy(packet, NONCE);
        ChaChaPoly a;
        if (!start(a, block.id))
            return;
        decoded[0] = block.size;
        memcpy(decoded + 1, block.data, block.size);
        a.encrypt(packet + NONCE, decoded, BODY);
        a.computeTag(packet + NONCE + BODY, TAG);
        clean(decoded);
        auto file = volume->open(path, OpenMode::Write);
        if (!file || file->write(packet, sizeof(packet)) != int(sizeof(packet)))
            return;
        file.reset();
        Block check{};
        verified = load(block.id, check) && check.size == block.size && !memcmp(check.data, block.data, block.size);
        clean(check);
    }
};
} // namespace flipctl::meshwork::wire
