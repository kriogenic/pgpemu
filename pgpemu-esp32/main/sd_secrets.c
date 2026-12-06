#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "driver/sdmmc_host.h"
#include "sdmmc_cmd.h"

#include "log_tags.h"
#include "sd_secrets.h"

// Waveshare ESP32-S3-Touch-AMOLED-1.75 micro SD slot (SDMMC, 1-bit mode)
#define SD_PIN_CLK GPIO_NUM_2
#define SD_PIN_CMD GPIO_NUM_1
#define SD_PIN_D0 GPIO_NUM_3

#define SD_MOUNT_POINT "/sdcard"
#define SECRETS_PATH SD_MOUNT_POINT "/secrets.csv"

#define NAME_LEN 16  // incl. terminator, same as PGP_CLONE_NAME
#define MAC_LEN 6
#define KEY_LEN 16
#define BLOB_LEN 256

// longest sensible line: blob written as "0x00, " per byte plus the rest
#define LINE_MAX_LEN 2048

static int hex_val(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

// parse exactly `len` bytes of hex from str, ignoring separators and 0x prefixes
static bool parse_hex(const char *str, uint8_t *out, size_t len)
{
    size_t count = 0;
    int high = -1;

    for (const char *p = str; *p; p++)
    {
        if (*p == '0' && (p[1] == 'x' || p[1] == 'X') && high < 0)
        {
            p++;
            continue;
        }
        if (*p == ':' || *p == '-' || *p == ' ' || *p == '\t' || *p == '"')
        {
            continue;
        }

        int v = hex_val(*p);
        if (v < 0)
        {
            ESP_LOGE(SD_SECRETS_TAG, "bad hex character '%c'", *p);
            return false;
        }

        if (high < 0)
        {
            high = v;
        }
        else
        {
            if (count >= len)
            {
                ESP_LOGE(SD_SECRETS_TAG, "too many bytes, expected %u", (unsigned)len);
                return false;
            }
            out[count++] = (uint8_t)((high << 4) | v);
            high = -1;
        }
    }

    if (high >= 0 || count != len)
    {
        ESP_LOGE(SD_SECRETS_TAG, "got %u bytes, expected %u", (unsigned)count, (unsigned)len);
        return false;
    }
    return true;
}

static char *trim(char *s)
{
    while (isspace((unsigned char)*s))
        s++;
    char *end = s + strlen(s);
    while (end > s && isspace((unsigned char)end[-1]))
        *--end = '\0';
    return s;
}

// split line into exactly 4 fields: name,mac,key,blob
static bool parse_line(char *line, char *name, uint8_t *mac, uint8_t *key, uint8_t *blob)
{
    char *fields[4];
    char *p = line;
    for (int i = 0; i < 4; i++)
    {
        fields[i] = p;
        char *comma = (i < 3) ? strchr(p, ',') : NULL;
        if (i < 3)
        {
            if (!comma)
            {
                ESP_LOGE(SD_SECRETS_TAG, "need 4 columns: name,mac,key,blob");
                return false;
            }
            *comma = '\0';
            p = comma + 1;
        }
        fields[i] = trim(fields[i]);
    }

    // strip optional quotes around the name
    char *n = fields[0];
    size_t nlen = strlen(n);
    if (nlen >= 2 && n[0] == '"' && n[nlen - 1] == '"')
    {
        n[nlen - 1] = '\0';
        n++;
        nlen -= 2;
    }
    if (nlen == 0 || nlen >= NAME_LEN)
    {
        ESP_LOGE(SD_SECRETS_TAG, "name must be 1..%d characters", NAME_LEN - 1);
        return false;
    }

    uint8_t tmp_mac[MAC_LEN], tmp_key[KEY_LEN];
    uint8_t *tmp_blob = malloc(BLOB_LEN);
    if (!tmp_blob)
        return false;

    bool ok = true;
    if (!parse_hex(fields[1], tmp_mac, MAC_LEN))
    {
        ESP_LOGE(SD_SECRETS_TAG, "^ in mac column");
        ok = false;
    }
    else if (!parse_hex(fields[2], tmp_key, KEY_LEN))
    {
        ESP_LOGE(SD_SECRETS_TAG, "^ in key column");
        ok = false;
    }
    else if (!parse_hex(fields[3], tmp_blob, BLOB_LEN))
    {
        ESP_LOGE(SD_SECRETS_TAG, "^ in blob column");
        ok = false;
    }

    if (ok)
    {
        memset(name, 0, NAME_LEN);
        strncpy(name, n, NAME_LEN - 1);
        memcpy(mac, tmp_mac, MAC_LEN);
        memcpy(key, tmp_key, KEY_LEN);
        memcpy(blob, tmp_blob, BLOB_LEN);
    }
    free(tmp_blob);
    return ok;
}

static bool read_file(uint8_t slot, char *name, uint8_t *mac, uint8_t *key, uint8_t *blob)
{
    FILE *f = fopen(SECRETS_PATH, "r");
    if (!f)
    {
        ESP_LOGW(SD_SECRETS_TAG, "no %s on the SD card", SECRETS_PATH);
        return false;
    }

    char *line = malloc(LINE_MAX_LEN);
    if (!line)
    {
        fclose(f);
        return false;
    }

    bool found = false;
    bool reached = false; // got to the wanted row
    int row = 0;     // data rows seen
    int line_no = 0; // for error messages
    while (fgets(line, LINE_MAX_LEN, f))
    {
        line_no++;
        size_t len = strlen(line);
        if (len == LINE_MAX_LEN - 1 && line[len - 1] != '\n')
        {
            ESP_LOGE(SD_SECRETS_TAG, "line %d too long", line_no);
            if (row == slot)
            {
                reached = true;
                break;
            }
            // skip the rest of this line
            int c;
            while ((c = fgetc(f)) != EOF && c != '\n')
                ;
            row++;
            continue;
        }

        char *s = line;
        // UTF-8 BOM (Excel/Notepad)
        if (line_no == 1 && (uint8_t)s[0] == 0xEF && (uint8_t)s[1] == 0xBB && (uint8_t)s[2] == 0xBF)
            s += 3;
        s = trim(s);

        if (*s == '\0' || *s == '#')
            continue;
        if (row == 0 && strncasecmp(s, "name", 4) == 0 && (s[4] == ',' || isspace((unsigned char)s[4])))
            continue; // header

        if (row == slot)
        {
            reached = true;
            ESP_LOGI(SD_SECRETS_TAG, "loading device %d from line %d", slot, line_no);
            found = parse_line(s, name, mac, key, blob);
            if (!found)
                ESP_LOGE(SD_SECRETS_TAG, "line %d of secrets.csv is invalid", line_no);
            break;
        }
        row++;
    }

    if (!reached)
        ESP_LOGW(SD_SECRETS_TAG, "secrets.csv has %d device(s), slot %d is empty", row, slot);

    free(line);
    fclose(f);
    return found;
}

bool read_sd_secrets(uint8_t slot, char *name, uint8_t *mac, uint8_t *key, uint8_t *blob)
{
    if (!name || !mac || !key || !blob)
        return false;

    esp_vfs_fat_sdmmc_mount_config_t mount_config = {
        .format_if_mount_failed = false,
        .max_files = 2,
        .allocation_unit_size = 16 * 1024,
    };

    sdmmc_host_t host = SDMMC_HOST_DEFAULT();

    sdmmc_slot_config_t slot_config = SDMMC_SLOT_CONFIG_DEFAULT();
    slot_config.width = 1;
    slot_config.clk = SD_PIN_CLK;
    slot_config.cmd = SD_PIN_CMD;
    slot_config.d0 = SD_PIN_D0;
    slot_config.d1 = GPIO_NUM_NC;
    slot_config.d2 = GPIO_NUM_NC;
    slot_config.d3 = GPIO_NUM_NC;
    slot_config.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;

    sdmmc_card_t *card = NULL;
    esp_err_t err = esp_vfs_fat_sdmmc_mount(SD_MOUNT_POINT, &host, &slot_config, &mount_config, &card);
    if (err != ESP_OK)
    {
        ESP_LOGW(SD_SECRETS_TAG, "no SD card mounted (%s)", esp_err_to_name(err));
        return false;
    }
    ESP_LOGI(SD_SECRETS_TAG, "SD card mounted: %s, %llu MB", card->cid.name,
             ((uint64_t)card->csd.capacity) * card->csd.sector_size / (1024 * 1024));

    bool ok = read_file(slot, name, mac, key, blob);

    esp_vfs_fat_sdcard_unmount(SD_MOUNT_POINT, card);
    return ok;
}
