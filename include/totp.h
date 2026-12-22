#pragma once

#include <Arduino.h>
#include <stddef.h>
#include <stdint.h>

int totpCode(const uint8_t *key, size_t keyLen, uint32_t unixTime, uint32_t step = 30);
bool totpMatches(const uint8_t *key, size_t keyLen, uint32_t unixTime, int code, uint8_t window = 1);
int base32Decode(const char *in, uint8_t *out, size_t outMax);
bool totpSelfTest();
