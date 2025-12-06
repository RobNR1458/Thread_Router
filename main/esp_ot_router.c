/*
 * SPDX-FileCopyrightText: 2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * OpenThread Router (FTD) Implementation
 */

#include <stdio.h>
#include <unistd.h>
#include <string.h>

#include "sdkconfig.h"
#include "esp_err.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_types.h"
#include "esp_openthread.h"
#include "esp_openthread_cli.h"
#include "esp_openthread_lock.h"
#include "esp_openthread_netif_glue.h"
#include "esp_openthread_types.h"
#include "esp_ot_config.h"
#include "esp_vfs_eventfd.h"
#include "driver/uart.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "openthread/cli.h"
#include "openthread/instance.h"
#include "openthread/logging.h"
#include "openthread/tasklet.h"
#include "openthread/thread.h"

// Optional: LED status indicator
#if CONFIG_OPENTHREAD_STATE_INDICATOR_ENABLE
#include "ot_led_strip.h"
#endif

// Optional: CLI extension commands
#if CONFIG_OPENTHREAD_CLI_ESP_EXTENSION
#include "esp_ot_cli_extension.h"
#endif

// CoAP relay functionality
#include "coap_relay.h"
#include "router_monitor.h"

// Thread network auto-provisioning
#include "thread_dataset_config.h"
#include "openthread/dataset.h"

#define TAG "ot_router"

static esp_netif_t *init_openthread_netif(const esp_openthread_platform_config_t *config)
{
    esp_netif_config_t cfg = ESP_NETIF_DEFAULT_OPENTHREAD();
    esp_netif_t *netif = esp_netif_new(&cfg);
    assert(netif != NULL);
    ESP_ERROR_CHECK(esp_netif_attach(netif, esp_openthread_netif_glue_init(config)));

    return netif;
}

/**
 * Convert hex string to byte array
 */
static size_t hex_string_to_bytes(const char *hex_str, uint8_t *bytes, size_t max_len)
{
    size_t hex_len = strlen(hex_str);
    if (hex_len % 2 != 0) {
        ESP_LOGE(TAG, "Invalid hex string length: %zu", hex_len);
        return 0;
    }

    size_t byte_len = hex_len / 2;
    if (byte_len > max_len) {
        ESP_LOGE(TAG, "Hex string too long: %zu bytes (max %zu)", byte_len, max_len);
        return 0;
    }

    for (size_t i = 0; i < byte_len; i++) {
        char byte_str[3] = {hex_str[i * 2], hex_str[i * 2 + 1], '\0'};
        bytes[i] = (uint8_t)strtol(byte_str, NULL, 16);
    }

    return byte_len;
}

/**
 * Auto-provision Thread network using hardcoded dataset
 * Returns true if provisioning was successful
 */
static bool auto_provision_network(otInstance *instance)
{
#if THREAD_AUTO_PROVISION_ENABLED

    // Check if dataset is configured
    if (strlen(THREAD_DATASET_HEX) == 0) {
        ESP_LOGW(TAG, "Auto-provisioning enabled but THREAD_DATASET_HEX is empty");
        ESP_LOGW(TAG, "Please configure dataset in thread_dataset_config.h");
        return false;
    }

    // Check if already provisioned (has active dataset in NVS)
    otOperationalDataset dataset;
    otError error = otDatasetGetActive(instance, &dataset);
    if (error == OT_ERROR_NONE) {
        ESP_LOGI(TAG, "Network already provisioned (dataset found in NVS)");
        ESP_LOGI(TAG, "Starting Thread with existing dataset...");

        // Bring up the network interface
        error = otIp6SetEnabled(instance, true);
        if (error != OT_ERROR_NONE) {
            ESP_LOGE(TAG, "Failed to enable IPv6: %d", error);
            return false;
        }

        // Start Thread protocol
        error = otThreadSetEnabled(instance, true);
        if (error != OT_ERROR_NONE) {
            ESP_LOGE(TAG, "Failed to start Thread: %d", error);
            return false;
        }

        ESP_LOGI(TAG, "Thread protocol started with existing dataset");
        return true;
    }

    ESP_LOGI(TAG, "========================================");
    ESP_LOGI(TAG, "AUTO-PROVISIONING THREAD NETWORK");
    ESP_LOGI(TAG, "========================================");

    // Convert hex string to bytes
    uint8_t dataset_bytes[256];
    size_t dataset_len = hex_string_to_bytes(THREAD_DATASET_HEX, dataset_bytes, sizeof(dataset_bytes));

    if (dataset_len == 0) {
        ESP_LOGE(TAG, "Failed to parse dataset hex string");
        return false;
    }

    ESP_LOGI(TAG, "Parsed dataset: %zu bytes", dataset_len);

    // Prepare the dataset TLVs structure
    otOperationalDatasetTlvs dataset_tlvs;
    if (dataset_len > sizeof(dataset_tlvs.mTlvs)) {
        ESP_LOGE(TAG, "Dataset too large: %zu bytes (max %zu)", dataset_len, sizeof(dataset_tlvs.mTlvs));
        return false;
    }

    memcpy(dataset_tlvs.mTlvs, dataset_bytes, dataset_len);
    dataset_tlvs.mLength = dataset_len;

    // Set the dataset
    error = otDatasetSetActiveTlvs(instance, &dataset_tlvs);
    if (error != OT_ERROR_NONE) {
        ESP_LOGE(TAG, "Failed to set active dataset: %d", error);
        return false;
    }

    ESP_LOGI(TAG, "Active dataset configured successfully");

    // Bring up the network interface
    error = otIp6SetEnabled(instance, true);
    if (error != OT_ERROR_NONE) {
        ESP_LOGE(TAG, "Failed to enable IPv6: %d", error);
        return false;
    }

    ESP_LOGI(TAG, "IPv6 interface enabled");

    // Start Thread protocol
    error = otThreadSetEnabled(instance, true);
    if (error != OT_ERROR_NONE) {
        ESP_LOGE(TAG, "Failed to start Thread: %d", error);
        return false;
    }

    ESP_LOGI(TAG, "Thread protocol started");
    ESP_LOGI(TAG, "Auto-provisioning completed successfully!");
    ESP_LOGI(TAG, "Router will auto-join network and become ROUTER");
    ESP_LOGI(TAG, "========================================");

    return true;

#else
    ESP_LOGI(TAG, "Auto-provisioning DISABLED");
    ESP_LOGI(TAG, "Use manual CLI provisioning:");
    ESP_LOGI(TAG, "  > dataset set active <HEX_FROM_BR>");
    ESP_LOGI(TAG, "  > ifconfig up");
    ESP_LOGI(TAG, "  > thread start");
    return false;
#endif
}

static void ot_task_worker(void *aContext)
{
    esp_openthread_platform_config_t config = {
        .radio_config = ESP_OPENTHREAD_DEFAULT_RADIO_CONFIG(),
        .host_config = ESP_OPENTHREAD_DEFAULT_HOST_CONFIG(),
        .port_config = ESP_OPENTHREAD_DEFAULT_PORT_CONFIG(),
    };

    // Initialize the OpenThread stack
    ESP_ERROR_CHECK(esp_openthread_init(&config));

#if CONFIG_OPENTHREAD_STATE_INDICATOR_ENABLE
    ESP_ERROR_CHECK(esp_openthread_state_indicator_init(esp_openthread_get_instance()));
#endif

#if CONFIG_OPENTHREAD_LOG_LEVEL_DYNAMIC
    // The OpenThread log level directly matches ESP log level
    (void)otLoggingSetLevel(CONFIG_LOG_DEFAULT_LEVEL);
#endif

    // Initialize the OpenThread CLI
#if CONFIG_OPENTHREAD_CLI
    esp_openthread_cli_init();
#endif

    esp_netif_t *openthread_netif;
    // Initialize the esp_netif bindings
    openthread_netif = init_openthread_netif(&config);
    esp_netif_set_default_netif(openthread_netif);

#if CONFIG_OPENTHREAD_CLI_ESP_EXTENSION
    esp_cli_custom_command_init();
#endif

    // Auto-provision network if enabled
    otInstance *instance = esp_openthread_get_instance();
    auto_provision_network(instance);

    // Run the main loop
#if CONFIG_OPENTHREAD_CLI
    esp_openthread_cli_create_task();
#endif

    // Start CoAP relay task
    ESP_LOGI(TAG, "Starting CoAP relay task...");
    xTaskCreate(coap_relay_task, "coap_relay", 8192, NULL, 6, NULL);

    // Start router monitoring task (optional)
    ESP_LOGI(TAG, "Starting router monitoring task...");
    xTaskCreate(router_monitor_task, "router_monitor", 4096, NULL, 3, NULL);

    ESP_LOGI(TAG, "OpenThread Router initialized - Ready to accept children and relay data");

    esp_openthread_launch_mainloop();

    // Clean up
    esp_openthread_netif_glue_deinit();
    esp_netif_destroy(openthread_netif);

    esp_vfs_eventfd_unregister();
    vTaskDelete(NULL);
}

void app_main(void)
{
    // Used eventfds:
    // * netif
    // * ot task queue
    // * radio driver
    esp_vfs_eventfd_config_t eventfd_config = {
        .max_fds = 3,
    };

    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_vfs_eventfd_register(&eventfd_config));

    ESP_LOGI(TAG, "========================================");
    ESP_LOGI(TAG, "OpenThread Router (FTD) Starting...");
    ESP_LOGI(TAG, "Target: ESP32-C6");
    ESP_LOGI(TAG, "Role: Network extender and parent for SEDs");
    ESP_LOGI(TAG, "========================================");

    // Start OpenThread router task
    xTaskCreate(ot_task_worker, "ot_router_main", 10240, xTaskGetCurrentTaskHandle(), 5, NULL);
}
