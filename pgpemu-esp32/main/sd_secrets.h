#ifndef SD_SECRETS_H
#define SD_SECRETS_H

#include <stdbool.h>
#include <stdint.h>

// Mount the micro SD card, read /sdcard/secrets.csv and load the device in the
// given slot (0 = first data row, 1 = second, ...) into name/mac/key/blob.
// The card is unmounted again before returning.
// Returns false if there is no card, no file, or no valid row for that slot.
//
// File format, one device per line:
//   name,mac,key,blob
// - name: up to 15 characters
// - mac:  6 bytes as hex, e.g. 7C:BB:8A:01:02:03
// - key:  16 bytes as hex (32 hex digits)
// - blob: 256 bytes as hex (512 hex digits)
// Hex may contain ':', '-', spaces or 0x prefixes. Lines starting with '#' and a
// header line starting with "name" are ignored.
bool read_sd_secrets(uint8_t slot, char *name, uint8_t *mac, uint8_t *key, uint8_t *blob);

#endif /* SD_SECRETS_H */
