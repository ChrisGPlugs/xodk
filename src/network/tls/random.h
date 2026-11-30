// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The random generator behind TLS (random.cpp): one CTR_DRBG for the title, seeded from the processor's timing jitter
// and the title's seed file, for Mbed TLS's TLS code (as its f_rng) and its PSA code (mbedtls_psa_external_get_random).

#pragma once

#include <cstddef>

namespace xodk::network::tls {

// Seeds the generator the first time (thread-safe), after StartMbedTls has set Mbed TLS's mutexes; false when the
// jitter source failed its health check.
[[nodiscard]] bool StartRandom();

// Mbed TLS's f_rng: length random bytes into output; 0, or an Mbed TLS error. context is unused.
int GenerateRandomBytes(void *context, unsigned char *output, size_t length);

}  // namespace xodk::network::tls
