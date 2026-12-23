/**
 * @file Aead.h
 * @brief Authenticated encryption interface used by the frame codec (AES-128-GCM).
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace rtklora {

constexpr size_t kKeyBytes = 16;   ///< AES-128 key.
constexpr size_t kNonceBytes = 12; ///< GCM nonce.
constexpr size_t kTagBytes = 16;   ///< GCM tag.

/** Authenticated cipher. A board may supply a hardware implementation; GcmAead is the default. */
class Aead
{
  public:
    virtual ~Aead() {}

    /** Encrypt @p length bytes and compute the tag over @p aad and the ciphertext. */
    virtual bool seal(const uint8_t key[kKeyBytes], const uint8_t nonce[kNonceBytes], const uint8_t *aad,
                      size_t aadLen, const uint8_t *plain, size_t length, uint8_t *cipher,
                      uint8_t tag[kTagBytes]) = 0;

    /** Decrypt and verify. Returns false (and the plaintext must not be used) if the tag fails. */
    virtual bool open(const uint8_t key[kKeyBytes], const uint8_t nonce[kNonceBytes], const uint8_t *aad,
                      size_t aadLen, const uint8_t *cipher, size_t length, const uint8_t tag[kTagBytes],
                      uint8_t *plain) = 0;
};

/**
 * @brief Pass-through "cipher" for raw bit-error measurements (AT+CRYPTO=0 in test builds only).
 *
 * Copies the data in clear with a zero tag and accepts everything. With GCM a single bit error fails
 * authentication, so bit errors are invisible; this makes them countable. Never use it on air outside
 * a cabled bench test.
 */
class NullAead : public Aead
{
  public:
    bool seal(const uint8_t *, const uint8_t *, const uint8_t *, size_t, const uint8_t *plain, size_t length,
              uint8_t *cipher, uint8_t tag[kTagBytes]) override;
    bool open(const uint8_t *, const uint8_t *, const uint8_t *, size_t, const uint8_t *cipher, size_t length,
              const uint8_t *, uint8_t *plain) override;
};

/**
 * @brief AES-128-GCM in software (vendored rweather Crypto library).
 *
 * All GcmAead objects share one static cipher context (no heap), so create one per image.
 */
class GcmAead : public Aead
{
  public:
    struct Impl; ///< Implementation detail (the rweather GCM<AES128> object).

    GcmAead();
    ~GcmAead() override;
    bool seal(const uint8_t key[kKeyBytes], const uint8_t nonce[kNonceBytes], const uint8_t *aad, size_t aadLen,
              const uint8_t *plain, size_t length, uint8_t *cipher, uint8_t tag[kTagBytes]) override;
    bool open(const uint8_t key[kKeyBytes], const uint8_t nonce[kNonceBytes], const uint8_t *aad, size_t aadLen,
              const uint8_t *cipher, size_t length, const uint8_t tag[kTagBytes], uint8_t *plain) override;

  private:
    GcmAead(const GcmAead &) = delete;
    GcmAead &operator=(const GcmAead &) = delete;
    Impl *_impl;
};

/** Encrypt one 16-byte block with AES-128 (used to derive the public default key). */
void aes128EncryptBlock(const uint8_t key[kKeyBytes], const uint8_t in[16], uint8_t out[16]);

} // namespace rtklora
