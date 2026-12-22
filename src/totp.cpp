#include "totp.h"

#include "config.h"

#include <string.h>

extern "C" {
#include <bearssl/bearssl_hmac.h>
}

static void hmacSha1(const uint8_t *key, size_t keyLen, const uint8_t *msg, size_t msgLen, uint8_t out[20]) {
  br_hmac_key_context keyCtx;
  br_hmac_context ctx;
  br_hmac_key_init(&keyCtx, &br_sha1_vtable, key, keyLen);
  br_hmac_init(&ctx, &keyCtx, 0);
  br_hmac_update(&ctx, msg, msgLen);
  br_hmac_out(&ctx, out);
}

int totpCode(const uint8_t *key, size_t keyLen, uint32_t unixTime, uint32_t step) {
  uint64_t counter = unixTime / step;
  uint8_t msg[8];
  for (int i = 7; i >= 0; --i) {
    msg[i] = counter & 0xff;
    counter >>= 8;
  }

  uint8_t hash[20];
  hmacSha1(key, keyLen, msg, sizeof(msg), hash);

  uint8_t offset = hash[19] & 0x0f;
  uint32_t bin = (uint32_t)(hash[offset] & 0x7f) << 24;
  bin |= (uint32_t)hash[offset + 1] << 16;
  bin |= (uint32_t)hash[offset + 2] << 8;
  bin |= hash[offset + 3];
  return bin % 1000000;
}

bool totpMatches(const uint8_t *key, size_t keyLen, uint32_t unixTime, int code, uint8_t window) {
  if (code < 0 || code > 999999) {
    return false;
  }
  for (int delta = -(int)window; delta <= (int)window; ++delta) {
    int32_t shift = delta * (int32_t)TOTP_STEP;
    if (delta < 0 && unixTime < (uint32_t)(-shift)) {
      continue;
    }
    uint32_t t = unixTime + shift;
    if (totpCode(key, keyLen, t, TOTP_STEP) == code) {
      return true;
    }
  }
  return false;
}

int base32Decode(const char *in, uint8_t *out, size_t outMax) {
  uint32_t buffer = 0;
  int bits = 0;
  int count = 0;
  for (const char *p = in; *p; ++p) {
    char c = *p;
    if (c == ' ' || c == '\t' || c == '=' || c == '-') {
      continue;
    }
    if (c >= 'a' && c <= 'z') {
      c = c - 'a' + 'A';
    }
    int val;
    if (c >= 'A' && c <= 'Z') {
      val = c - 'A';
    } else if (c >= '2' && c <= '7') {
      val = c - '2' + 26;
    } else {
      return -1;
    }
    buffer = (buffer << 5) | val;
    bits += 5;
    if (bits >= 8) {
      bits -= 8;
      if ((size_t)count >= outMax) {
        return -1;
      }
      out[count++] = (buffer >> bits) & 0xff;
    }
  }
  return count;
}

bool totpSelfTest() {
  static const uint8_t key[] = "12345678901234567890";
  if (totpCode(key, 20, 59) != 287082) {
    return false;
  }
  uint8_t decoded[32];
  int n = base32Decode("GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ", decoded, sizeof(decoded));
  if (n != 20 || memcmp(decoded, key, 20) != 0) {
    return false;
  }
  return totpMatches(decoded, 20, 59, 287082, 0);
}
