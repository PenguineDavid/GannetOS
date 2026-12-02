/*
 * Copyright (C) 2026 David S
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "kernel/crypto/rsa.h"
#include "kernel/crypto/sha256.h"
#include "kernel/crypto/sha384.h"
#include <string.h>

#define RSA_MAX_LIMBS (RSA_MAX_MODULUS_BYTES / 4u)

static int limbs_compare(const uint32_t *a, const uint32_t *b, size_t count)
{
    for (size_t i = count; i > 0; i--)
    {
        if (a[i - 1] != b[i - 1])
        {
            return a[i - 1] > b[i - 1] ? 1 : -1;
        }
    }
    return 0;
}

static uint32_t limbs_subtract(uint32_t *a, const uint32_t *b, size_t count)
{
    uint64_t borrow = 0;
    for (size_t i = 0; i < count; i++)
    {
        uint64_t subtrahend = (uint64_t)b[i] + borrow;
        uint32_t old = a[i];
        a[i] = old - (uint32_t)subtrahend;
        borrow = (uint64_t)old < subtrahend;
    }
    return (uint32_t)borrow;
}

static void limbs_double_mod(uint32_t *value, const uint32_t *modulus,
                             size_t count)
{
    uint32_t carry = 0;
    for (size_t i = 0; i < count; i++)
    {
        uint32_t next_carry = value[i] >> 31;
        value[i] = (value[i] << 1) | carry;
        carry = next_carry;
    }
    if (carry || limbs_compare(value, modulus, count) >= 0)
    {
        limbs_subtract(value, modulus, count);
    }
}

static void limbs_add_mod(uint32_t *value, const uint32_t *addend,
                          const uint32_t *modulus, size_t count)
{
    uint64_t carry = 0;
    for (size_t i = 0; i < count; i++)
    {
        uint64_t sum = (uint64_t)value[i] + addend[i] + carry;
        value[i] = (uint32_t)sum;
        carry = sum >> 32;
    }
    if (carry || limbs_compare(value, modulus, count) >= 0)
    {
        limbs_subtract(value, modulus, count);
    }
}

static void limbs_multiply_mod(uint32_t *out, const uint32_t *a,
                               const uint32_t *b, const uint32_t *modulus,
                               size_t count)
{
    uint32_t result[RSA_MAX_LIMBS] = {0};
    for (size_t bit = count * 32; bit > 0; bit--)
    {
        limbs_double_mod(result, modulus, count);
        size_t bit_index = bit - 1;
        if ((b[bit_index / 32] >> (bit_index % 32)) & 1u)
        {
            limbs_add_mod(result, a, modulus, count);
        }
    }
    memcpy(out, result, count * sizeof(uint32_t));
}

static void bytes_to_limbs(const uint8_t *bytes, size_t byte_count,
                           uint32_t *limbs, size_t limb_count)
{
    memset(limbs, 0, limb_count * sizeof(uint32_t));
    for (size_t i = 0; i < byte_count; i++)
    {
        size_t from_end = byte_count - i - 1;
        limbs[from_end / 4] |= (uint32_t)bytes[i] << ((from_end % 4) * 8);
    }
}

static void limbs_to_bytes(const uint32_t *limbs, uint8_t *bytes,
                           size_t byte_count)
{
    for (size_t i = 0; i < byte_count; i++)
    {
        size_t from_end = byte_count - i - 1;
        bytes[i] = (uint8_t)(limbs[from_end / 4] >> ((from_end % 4) * 8));
    }
}

int rsa_public_operation(const uint8_t *modulus, size_t modulus_bytes,
                         uint32_t public_exponent,
                         const uint8_t *signature, uint8_t *out)
{
    if (!modulus || !signature || !out || modulus_bytes == 0 ||
        modulus_bytes > RSA_MAX_MODULUS_BYTES ||
        public_exponent < 3 || (public_exponent & 1u) == 0 ||
        modulus[0] == 0 || (modulus[modulus_bytes - 1] & 1u) == 0)
    {
        return 0;
    }

    size_t limb_count = (modulus_bytes + 3) / 4;
    uint32_t modulus_limbs[RSA_MAX_LIMBS];
    uint32_t base[RSA_MAX_LIMBS];
    uint32_t result[RSA_MAX_LIMBS] = {0};
    uint32_t temporary[RSA_MAX_LIMBS];
    bytes_to_limbs(modulus, modulus_bytes, modulus_limbs, limb_count);
    bytes_to_limbs(signature, modulus_bytes, base, limb_count);
    if (limbs_compare(base, modulus_limbs, limb_count) >= 0)
    {
        return 0;
    }

    result[0] = 1;
    if (limbs_compare(result, modulus_limbs, limb_count) >= 0)
    {
        limbs_subtract(result, modulus_limbs, limb_count);
    }
    int highest_bit = 31;
    while (((public_exponent >> highest_bit) & 1u) == 0)
    {
        highest_bit--;
    }
    for (int bit = highest_bit; bit >= 0; bit--)
    {
        limbs_multiply_mod(temporary, result, result,
                           modulus_limbs, limb_count);
        memcpy(result, temporary, limb_count * sizeof(uint32_t));
        if ((public_exponent >> bit) & 1u)
        {
            limbs_multiply_mod(temporary, result, base,
                               modulus_limbs, limb_count);
            memcpy(result, temporary, limb_count * sizeof(uint32_t));
        }
    }

    uint8_t encoded[RSA_MAX_MODULUS_BYTES];
    limbs_to_bytes(result, encoded, modulus_bytes);
    memcpy(out, encoded, modulus_bytes);
    memset(modulus_limbs, 0, sizeof(modulus_limbs));
    memset(base, 0, sizeof(base));
    memset(result, 0, sizeof(result));
    memset(temporary, 0, sizeof(temporary));
    memset(encoded, 0, sizeof(encoded));
    return 1;
}

static void mgf1_sha256(const uint8_t seed[32], uint8_t *mask,
                        size_t mask_len)
{
    uint32_t counter = 0;
    size_t offset = 0;
    while (offset < mask_len)
    {
        uint8_t counter_bytes[4] = {
            (uint8_t)(counter >> 24), (uint8_t)(counter >> 16),
            (uint8_t)(counter >> 8), (uint8_t)counter
        };
        uint8_t digest[32];
        struct sha256_ctx ctx;
        sha256_init(&ctx);
        sha256_update(&ctx, seed, 32);
        sha256_update(&ctx, counter_bytes, sizeof(counter_bytes));
        sha256_final(&ctx, digest);
        size_t copy_len = mask_len - offset;
        if (copy_len > sizeof(digest))
        {
            copy_len = sizeof(digest);
        }
        memcpy(mask + offset, digest, copy_len);
        offset += copy_len;
        counter++;
        memset(digest, 0, sizeof(digest));
    }
}

static void mgf1_sha384(const uint8_t seed[48], uint8_t *mask,
                        size_t mask_len)
{
    uint32_t counter = 0;
    size_t offset = 0;
    while (offset < mask_len)
    {
        uint8_t counter_bytes[4] = {
            (uint8_t)(counter >> 24), (uint8_t)(counter >> 16),
            (uint8_t)(counter >> 8), (uint8_t)counter
        };
        uint8_t digest[48];
        struct sha384_ctx ctx;
        sha384_init(&ctx);
        sha384_update(&ctx, seed, 48);
        sha384_update(&ctx, counter_bytes, sizeof(counter_bytes));
        sha384_final(&ctx, digest);
        size_t copy_len = mask_len - offset;
        if (copy_len > sizeof(digest))
        {
            copy_len = sizeof(digest);
        }
        memcpy(mask + offset, digest, copy_len);
        offset += copy_len;
        counter++;
        memset(digest, 0, sizeof(digest));
    }
}

static int constant_time_equal(const uint8_t *a, const uint8_t *b,
                               size_t len)
{
    uint8_t difference = 0;
    for (size_t i = 0; i < len; i++)
    {
        difference |= (uint8_t)(a[i] ^ b[i]);
    }
    return difference == 0;
}

int rsa_pss_sha256_verify(const uint8_t *modulus, size_t modulus_bytes,
                          uint32_t public_exponent,
                          const uint8_t *signature,
                          const uint8_t digest[32])
{
    if (!modulus || !signature || !digest || modulus_bytes < 128 ||
        modulus_bytes > RSA_MAX_MODULUS_BYTES || modulus[0] == 0)
    {
        return 0;
    }

    uint8_t encoded[RSA_MAX_MODULUS_BYTES];
    if (!rsa_public_operation(modulus, modulus_bytes, public_exponent,
                              signature, encoded))
    {
        return 0;
    }

    size_t leading_bits = 0;
    uint8_t first = modulus[0];
    while (first)
    {
        leading_bits++;
        first >>= 1;
    }
    size_t modulus_bits = (modulus_bytes - 1) * 8 + leading_bits;
    size_t encoded_bits = modulus_bits - 1;
    size_t encoded_len = (encoded_bits + 7) / 8;
    if (encoded_len < 34 || encoded_len > modulus_bytes)
    {
        memset(encoded, 0, sizeof(encoded));
        return 0;
    }
    size_t offset = modulus_bytes - encoded_len;
    size_t db_len = encoded_len - 33;
    uint8_t *em = encoded + offset;
    uint8_t leading_difference = 0;
    for (size_t i = 0; i < offset; i++)
    {
        leading_difference |= encoded[i];
    }
    if (em[encoded_len - 1] != 0xbc)
    {
        memset(encoded, 0, sizeof(encoded));
        return 0;
    }

    uint8_t mask[RSA_MAX_MODULUS_BYTES];
    mgf1_sha256(em + db_len, mask, db_len);
    uint8_t unused_bits = (uint8_t)(8 * encoded_len - encoded_bits);
    uint8_t allowed_mask = (uint8_t)(0xffu >> unused_bits);
    if ((em[0] & (uint8_t)~allowed_mask) != 0)
    {
        memset(mask, 0, sizeof(mask));
        memset(encoded, 0, sizeof(encoded));
        return 0;
    }
    for (size_t i = 0; i < db_len; i++)
    {
        em[i] ^= mask[i];
    }
    em[0] &= allowed_mask;

    size_t padding_len = db_len - 33;
    uint8_t bad = em[padding_len] ^ 0x01;
    for (size_t i = 0; i < padding_len; i++)
    {
        bad |= em[i];
    }
    uint8_t m_prime[8 + 32 + 32] = {0};
    memcpy(m_prime + 8, digest, 32);
    memcpy(m_prime + 40, em + padding_len + 1, 32);
    uint8_t expected_h[32];
    sha256(m_prime, sizeof(m_prime), expected_h);
    int valid = leading_difference == 0 && bad == 0 &&
                constant_time_equal(expected_h, em + db_len, 32);
    memset(mask, 0, sizeof(mask));
    memset(m_prime, 0, sizeof(m_prime));
    memset(expected_h, 0, sizeof(expected_h));
    memset(encoded, 0, sizeof(encoded));
    return valid;
}

int rsa_pss_sha384_verify(const uint8_t *modulus, size_t modulus_bytes,
                          uint32_t public_exponent,
                          const uint8_t *signature,
                          const uint8_t digest[48])
{
    if (!modulus || !signature || !digest || modulus_bytes < 98 ||
        modulus_bytes > RSA_MAX_MODULUS_BYTES || modulus[0] == 0)
    {
        return 0;
    }

    uint8_t encoded[RSA_MAX_MODULUS_BYTES];
    if (!rsa_public_operation(modulus, modulus_bytes, public_exponent,
                              signature, encoded))
    {
        return 0;
    }

    size_t leading_bits = 0;
    uint8_t first = modulus[0];
    while (first)
    {
        leading_bits++;
        first >>= 1;
    }
    size_t modulus_bits = (modulus_bytes - 1) * 8 + leading_bits;
    size_t encoded_bits = modulus_bits - 1;
    size_t encoded_len = (encoded_bits + 7) / 8;
    if (encoded_len < 98 || encoded_len > modulus_bytes)
    {
        memset(encoded, 0, sizeof(encoded));
        return 0;
    }
    size_t offset = modulus_bytes - encoded_len;
    size_t db_len = encoded_len - 49;
    uint8_t *em = encoded + offset;
    uint8_t leading_difference = 0;
    for (size_t i = 0; i < offset; i++)
    {
        leading_difference |= encoded[i];
    }
    if (em[encoded_len - 1] != 0xbc)
    {
        memset(encoded, 0, sizeof(encoded));
        return 0;
    }

    uint8_t mask[RSA_MAX_MODULUS_BYTES];
    mgf1_sha384(em + db_len, mask, db_len);
    uint8_t unused_bits = (uint8_t)(8 * encoded_len - encoded_bits);
    uint8_t allowed_mask = (uint8_t)(0xffu >> unused_bits);
    if ((em[0] & (uint8_t)~allowed_mask) != 0)
    {
        memset(mask, 0, sizeof(mask));
        memset(encoded, 0, sizeof(encoded));
        return 0;
    }
    for (size_t i = 0; i < db_len; i++)
    {
        em[i] ^= mask[i];
    }
    em[0] &= allowed_mask;

    size_t padding_len = db_len - 49;
    uint8_t bad = em[padding_len] ^ 0x01;
    for (size_t i = 0; i < padding_len; i++)
    {
        bad |= em[i];
    }
    uint8_t m_prime[8 + 48 + 48] = {0};
    memcpy(m_prime + 8, digest, 48);
    memcpy(m_prime + 56, em + padding_len + 1, 48);
    uint8_t expected_h[48];
    sha384(m_prime, sizeof(m_prime), expected_h);
    int valid = leading_difference == 0 && bad == 0 &&
                constant_time_equal(expected_h, em + db_len, 48);
    memset(mask, 0, sizeof(mask));
    memset(m_prime, 0, sizeof(m_prime));
    memset(expected_h, 0, sizeof(expected_h));
    memset(encoded, 0, sizeof(encoded));
    return valid;
}

int rsa_pkcs1_v15_sha256_verify(const uint8_t *modulus,
                                size_t modulus_bytes,
                                uint32_t public_exponent,
                                const uint8_t *signature,
                                const uint8_t digest[32])
{
    static const uint8_t digest_info_prefix[] = {
        0x30, 0x31, 0x30, 0x0d, 0x06, 0x09, 0x60, 0x86, 0x48,
        0x01, 0x65, 0x03, 0x04, 0x02, 0x01, 0x05, 0x00, 0x04, 0x20
    };
    if (!modulus || !signature || !digest || modulus_bytes < 62 ||
        modulus_bytes > RSA_MAX_MODULUS_BYTES)
    {
        return 0;
    }

    uint8_t encoded[RSA_MAX_MODULUS_BYTES];
    if (!rsa_public_operation(modulus, modulus_bytes, public_exponent,
                              signature, encoded))
    {
        return 0;
    }

    uint8_t expected[RSA_MAX_MODULUS_BYTES];
    size_t digest_info_len = sizeof(digest_info_prefix) + 32;
    size_t padding_len = modulus_bytes - digest_info_len - 3;
    expected[0] = 0;
    expected[1] = 1;
    memset(expected + 2, 0xff, padding_len);
    expected[2 + padding_len] = 0;
    memcpy(expected + 3 + padding_len, digest_info_prefix,
           sizeof(digest_info_prefix));
    memcpy(expected + 3 + padding_len + sizeof(digest_info_prefix),
           digest, 32);
    int valid = constant_time_equal(encoded, expected, modulus_bytes);
    memset(encoded, 0, sizeof(encoded));
    memset(expected, 0, sizeof(expected));
    return valid;
}

int rsa_pkcs1_v15_sha384_verify(const uint8_t *modulus,
                                size_t modulus_bytes,
                                uint32_t public_exponent,
                                const uint8_t *signature,
                                const uint8_t digest[48])
{
    static const uint8_t digest_info_prefix[] = {
        0x30, 0x41, 0x30, 0x0d, 0x06, 0x09, 0x60, 0x86, 0x48,
        0x01, 0x65, 0x03, 0x04, 0x02, 0x02, 0x05, 0x00, 0x04, 0x30
    };
    if (!modulus || !signature || !digest || modulus_bytes < 78 ||
        modulus_bytes > RSA_MAX_MODULUS_BYTES)
    {
        return 0;
    }

    uint8_t encoded[RSA_MAX_MODULUS_BYTES];
    if (!rsa_public_operation(modulus, modulus_bytes, public_exponent,
                              signature, encoded))
    {
        return 0;
    }

    uint8_t expected[RSA_MAX_MODULUS_BYTES];
    size_t digest_info_len = sizeof(digest_info_prefix) + 48;
    size_t padding_len = modulus_bytes - digest_info_len - 3;
    expected[0] = 0;
    expected[1] = 1;
    memset(expected + 2, 0xff, padding_len);
    expected[2 + padding_len] = 0;
    memcpy(expected + 3 + padding_len, digest_info_prefix,
           sizeof(digest_info_prefix));
    memcpy(expected + 3 + padding_len + sizeof(digest_info_prefix),
           digest, 48);
    int valid = constant_time_equal(encoded, expected, modulus_bytes);
    memset(encoded, 0, sizeof(encoded));
    memset(expected, 0, sizeof(expected));
    return valid;
}
