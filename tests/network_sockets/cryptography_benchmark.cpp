// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// How fast the console does what TLS does, with Mbed TLS's PSA calls (its headers are private to the SDK; this test is
// built against the source tree's): AES-128-GCM against ChaCha20-Poly1305 (the Pentium III has no AES instructions),
// X25519 against P-256 and P-384 key agreement, ECDSA P-256 signature checks, and RSA-2048's public operation (a
// signature check). Each prints an INFO line; the numbers chose ClientSettings' defaults.

#include <chrono>
#include <cstring>
#include <format>
#include <vector>
#include <xodk/network/tls.hpp>

#include <mbedtls/pk.h>
#include <mbedtls/rsa.h>
#include <mbedtls/x509_crt.h>
#include <psa/crypto.h>

#include "checks.hpp"

namespace tests::network {

namespace {

// The server's RSA-2048 certificate on the disc (make_certificates.py).
constexpr const char *RSA_CERTIFICATE_PATH = "D:\\certificates\\server_rsa.pem";
constexpr size_t CIPHER_BYTES = 256 * 1024;
constexpr int KEY_AGREEMENTS = 4;

double SecondsSince(std::chrono::steady_clock::time_point start)
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

void BenchmarkCipher(const char *name, psa_key_type_t type, size_t keyBits, psa_algorithm_t algorithm)
{
    psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&attributes, type);
    psa_set_key_bits(&attributes, keyBits);
    psa_set_key_usage_flags(&attributes, PSA_KEY_USAGE_ENCRYPT);
    psa_set_key_algorithm(&attributes, algorithm);
    psa_key_id_t key = 0;
    if (psa_generate_key(&attributes, &key) != PSA_SUCCESS) {
        Check(false, std::format("{} key", name), "psa_generate_key failed");
        return;
    }
    std::vector<uint8_t> plain(CIPHER_BYTES, 0x5A);
    std::vector<uint8_t> sealed(CIPHER_BYTES + 16);
    uint8_t nonce[12] = {};
    size_t length = 0;
    auto started = std::chrono::steady_clock::now();
    psa_status_t status =
        psa_aead_encrypt(key, algorithm, nonce, sizeof(nonce), nullptr, 0, plain.data(), plain.size(), sealed.data(), sealed.size(), &length);
    double seconds = SecondsSince(started);
    psa_destroy_key(key);
    Check(status == PSA_SUCCESS, std::format("{} speed", name),
          std::format("{:.2f} MB/s ({} KiB in {:.0f} ms)", CIPHER_BYTES / seconds / 1e6, CIPHER_BYTES / 1024, seconds * 1000));
}

void BenchmarkKeyAgreement(const char *name, psa_ecc_family_t family, size_t bits)
{
    psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&attributes, PSA_KEY_TYPE_ECC_KEY_PAIR(family));
    psa_set_key_bits(&attributes, bits);
    psa_set_key_usage_flags(&attributes, PSA_KEY_USAGE_DERIVE | PSA_KEY_USAGE_EXPORT);
    psa_set_key_algorithm(&attributes, PSA_ALG_ECDH);
    auto started = std::chrono::steady_clock::now();
    bool agreed = true;
    for (int round = 0; round < KEY_AGREEMENTS && agreed; round++) {
        psa_key_id_t ours = 0;
        psa_key_id_t theirs = 0;
        uint8_t theirPublic[PSA_EXPORT_PUBLIC_KEY_MAX_SIZE];
        size_t publicLength = 0;
        uint8_t secret[PSA_RAW_KEY_AGREEMENT_OUTPUT_MAX_SIZE];
        size_t secretLength = 0;
        agreed = psa_generate_key(&attributes, &ours) == PSA_SUCCESS && psa_generate_key(&attributes, &theirs) == PSA_SUCCESS &&
                 psa_export_public_key(theirs, theirPublic, sizeof(theirPublic), &publicLength) == PSA_SUCCESS &&
                 psa_raw_key_agreement(PSA_ALG_ECDH, ours, theirPublic, publicLength, secret, sizeof(secret), &secretLength) == PSA_SUCCESS;
        psa_destroy_key(ours);
        psa_destroy_key(theirs);
    }
    // Each round makes two keys (a scalar multiplication each) and one agreement (another): what one handshake's key
    // exchange costs the client is one key and one agreement, two thirds of a round.
    double perHandshake = SecondsSince(started) / KEY_AGREEMENTS * 2.0 / 3.0;
    Check(agreed, std::format("{} key exchange", name), std::format("{:.0f} ms a handshake (a key and an agreement)", perHandshake * 1000));
}

void BenchmarkEcdsaVerify()
{
    psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&attributes, PSA_KEY_TYPE_ECC_KEY_PAIR(PSA_ECC_FAMILY_SECP_R1));
    psa_set_key_bits(&attributes, 256);
    psa_set_key_usage_flags(&attributes, PSA_KEY_USAGE_SIGN_HASH | PSA_KEY_USAGE_VERIFY_HASH);
    psa_set_key_algorithm(&attributes, PSA_ALG_ECDSA(PSA_ALG_SHA_256));
    psa_key_id_t key = 0;
    uint8_t hash[32] = {1, 2, 3};
    uint8_t signature[PSA_SIGNATURE_MAX_SIZE];
    size_t length = 0;
    bool signedHash = psa_generate_key(&attributes, &key) == PSA_SUCCESS &&
                      psa_sign_hash(key, PSA_ALG_ECDSA(PSA_ALG_SHA_256), hash, sizeof(hash), signature, sizeof(signature), &length) == PSA_SUCCESS;
    auto started = std::chrono::steady_clock::now();
    bool verified = signedHash && psa_verify_hash(key, PSA_ALG_ECDSA(PSA_ALG_SHA_256), hash, sizeof(hash), signature, length) == PSA_SUCCESS;
    double seconds = SecondsSince(started);
    psa_destroy_key(key);
    Check(verified, "ECDSA P-256 signature check", std::format("{:.0f} ms", seconds * 1000));
}

void BenchmarkRsaPublic()
{
    mbedtls_x509_crt certificate;
    mbedtls_x509_crt_init(&certificate);
    if (mbedtls_x509_crt_parse_file(&certificate, RSA_CERTIFICATE_PATH) != 0 || mbedtls_pk_get_type(&certificate.pk) != MBEDTLS_PK_RSA) {
        Check(false, "RSA-2048 public operation", "the RSA certificate could not be read");
        mbedtls_x509_crt_free(&certificate);
        return;
    }
    mbedtls_rsa_context *rsa = mbedtls_pk_rsa(certificate.pk);
    uint8_t input[256] = {0x00, 0x01, 0x02};
    uint8_t output[256];
    auto started = std::chrono::steady_clock::now();
    int result = mbedtls_rsa_public(rsa, input, output);
    double seconds = SecondsSince(started);
    mbedtls_x509_crt_free(&certificate);
    Check(result == 0, "RSA-2048 public operation (a signature check)", std::format("{:.1f} ms", seconds * 1000));
}

}  // namespace

void BenchmarkCryptography()
{
    // Starts Mbed TLS and PSA in the SDK.
    std::byte warmUp[4];
    if (xodk::network::tls::GenerateRandom(warmUp) != xodk::network::tls::Result::SUCCESS) {
        Check(false, "cryptography", "the random generator did not start");
        return;
    }
    BenchmarkCipher("AES-128-GCM", PSA_KEY_TYPE_AES, 128, PSA_ALG_GCM);
    BenchmarkCipher("AES-256-GCM", PSA_KEY_TYPE_AES, 256, PSA_ALG_GCM);
    BenchmarkCipher("ChaCha20-Poly1305", PSA_KEY_TYPE_CHACHA20, 256, PSA_ALG_CHACHA20_POLY1305);
    BenchmarkKeyAgreement("X25519", PSA_ECC_FAMILY_MONTGOMERY, 255);
    BenchmarkKeyAgreement("P-256", PSA_ECC_FAMILY_SECP_R1, 256);
    BenchmarkKeyAgreement("P-384", PSA_ECC_FAMILY_SECP_R1, 384);
    BenchmarkEcdsaVerify();
    BenchmarkRsaPublic();
}

}  // namespace tests::network
