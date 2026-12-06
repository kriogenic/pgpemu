#include "esp_system.h"
#include "esp_log.h"

#include "config_secrets.h"
#include "config_storage.h"
#include "log_tags.h"
#include "pgp_autobutton.h"
#include "pgp_bluetooth.h"
#include "pgp_gap.h"
#include "pgp_gatts.h"
#include "powerbank.h"
#include "sd_secrets.h"
#include "secrets.h"
#include "settings.h"
#include "stats.h"
#include "uart.h"

void app_main(void)
{
    // uart menu. put it first because it purges all logs
    init_uart();

    // set log levels which let init msgs through
    log_levels_init();

    // check reset reason
    esp_reset_reason_t reset_reason = esp_reset_reason();
    ESP_LOGI(PGPEMU_TAG, "reset reason: %d", reset_reason);
    if (reset_reason == ESP_RST_BROWNOUT)
    {
        // keep it from bootlooping too quick when powering from low battery
        vTaskDelay(60000 / portTICK_PERIOD_MS);
    }

    // init nvs storage
    init_config_storage();

    // init settings mutex
    init_settings();
    // restore saved settings from nvs
    read_stored_settings(false);

    // restore log levels
    if (settings.verbose)
    {
        ESP_LOGI(PGPEMU_TAG, "log levels verbose");
        log_levels_max();
    }
    else
    {
        ESP_LOGI(PGPEMU_TAG, "log levels default");
        log_levels_min();
    }

    // make sure we're not turned off
    init_powerbank();

    // read secrets (settings are safe to use because mutex is still locked).
    // secrets.csv on the micro SD card wins; NVS (secrets_upload.py) is the fallback.
    if (read_sd_secrets(settings.chosen_device, PGP_CLONE_NAME, PGP_MAC, PGP_DEVICE_KEY, PGP_BLOB))
    {
        ESP_LOGI(PGPEMU_TAG, "using secrets from SD card, device %d", settings.chosen_device);
    }
    else
    {
        ESP_LOGI(PGPEMU_TAG, "no usable secrets.csv on SD card, trying NVS slot %d", settings.chosen_device);
        read_secrets_id(settings.chosen_device, PGP_CLONE_NAME, PGP_MAC, PGP_DEVICE_KEY, PGP_BLOB);
    }

    if (!PGP_VALID())
    {
        // release mutex
        settings_ready();
        ESP_LOGE(PGPEMU_TAG, "NO PGP SECRETS FOR DEVICE %d! Put secrets.csv on the SD card (row %d) or choose another device using the 'X' menu!", settings.chosen_device, settings.chosen_device + 1);
        return;
    }

    // runtime counter
    init_stats();

    // start autobutton task
    if (!init_autobutton())
    {
        ESP_LOGI(PGPEMU_TAG, "creating button task failed");
        return;
    }

    // set clone mac and start bluetooth
    if (!init_bluetooth())
    {
        ESP_LOGI(PGPEMU_TAG, "bluetooth init failed");
        return;
    }

    // done
    ESP_LOGI(PGPEMU_TAG, "Device: %s", PGP_CLONE_NAME);
    ESP_LOGI(PGPEMU_TAG, "MAC: %02x:%02x:%02x:%02x:%02x:%02x",
             PGP_MAC[0], PGP_MAC[1], PGP_MAC[2],
             PGP_MAC[3], PGP_MAC[4], PGP_MAC[5]);
    ESP_LOGI(PGPEMU_TAG, "Ready.");

    // make settings available
    settings_ready();

}
