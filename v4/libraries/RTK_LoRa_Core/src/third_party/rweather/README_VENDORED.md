# Vendored: rweather Arduino Cryptography Library (subset)

Source: https://github.com/rweather/arduinolibs, `libraries/Crypto`, commit 37a76b8f7516568e1c575b6dc9268da1ccaac6b6.
Licence: MIT (see `LICENSE.txt` and the notice at the top of each file). Files are unmodified.

Only the files needed for AES-128-GCM are included: AES128, AESCommon, BlockCipher, Cipher,
AuthenticatedCipher, GCM, GHASH, GF128, Crypto and three `utility/` headers. The same code ran on the
STM32WLE5 (about 3.3 ms per 255-byte seal) and the SAMD21 (about 7.5 ms) in Phase 0.

Do not install the rweather `Crypto` library alongside RTK_LoRa_Core in the same build: the class names
(`AES128`, `GCM`, ...) would be defined twice.
