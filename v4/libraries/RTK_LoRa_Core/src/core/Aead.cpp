#include "core/Aead.h"

#include <string.h>
#include "third_party/rweather/AES.h"
#include "third_party/rweather/GCM.h"

namespace rtklora {

bool NullAead::seal(const uint8_t *, const uint8_t *, const uint8_t *, size_t, const uint8_t *plain, size_t length,
                    uint8_t *cipher, uint8_t tag[kTagBytes])
{
    if (cipher != plain)
        memmove(cipher, plain, length);
    memset(tag, 0, kTagBytes);
    return true;
}

bool NullAead::open(const uint8_t *, const uint8_t *, const uint8_t *, size_t, const uint8_t *cipher, size_t length,
                    const uint8_t *, uint8_t *plain)
{
    if (plain != cipher)
        memmove(plain, cipher, length);
    return true;
}

struct GcmAead::Impl
{
    GCM<AES128> gcm;
};

// One static instance: no heap on the MCUs. GcmAead is used as a singleton per image.
static GcmAead::Impl *gcmStorage()
{
    static GcmAead::Impl impl;
    return &impl;
}

GcmAead::GcmAead() : _impl(gcmStorage()) {}

GcmAead::~GcmAead()
{
    _impl->gcm.clear();
}

bool GcmAead::seal(const uint8_t key[kKeyBytes], const uint8_t nonce[kNonceBytes], const uint8_t *aad,
                   size_t aadLen, const uint8_t *plain, size_t length, uint8_t *cipher, uint8_t tag[kTagBytes])
{
    GCM<AES128> &g = _impl->gcm;
    g.clear();
    if (!g.setKey(key, kKeyBytes) || !g.setIV(nonce, kNonceBytes))
        return false;
    g.addAuthData(aad, aadLen);
    g.encrypt(cipher, plain, length);
    g.computeTag(tag, kTagBytes);
    return true;
}

bool GcmAead::open(const uint8_t key[kKeyBytes], const uint8_t nonce[kNonceBytes], const uint8_t *aad,
                   size_t aadLen, const uint8_t *cipher, size_t length, const uint8_t tag[kTagBytes],
                   uint8_t *plain)
{
    GCM<AES128> &g = _impl->gcm;
    g.clear();
    if (!g.setKey(key, kKeyBytes) || !g.setIV(nonce, kNonceBytes))
        return false;
    g.addAuthData(aad, aadLen);
    g.decrypt(plain, cipher, length);
    return g.checkTag(tag, kTagBytes);
}

void aes128EncryptBlock(const uint8_t key[kKeyBytes], const uint8_t in[16], uint8_t out[16])
{
    AES128 aes;
    aes.setKey(key, kKeyBytes);
    aes.encryptBlock(out, in);
    aes.clear();
}

} // namespace rtklora
