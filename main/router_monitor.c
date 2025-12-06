/*
 * SPDX-FileCopyrightText: 2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Thread Router - Monitoring Implementation
 */

#include "router_monitor.h"
#include "esp_log.h"
#include "esp_openthread.h"
#include "esp_openthread_lock.h"
#include "openthread/thread.h"
#include "openthread/thread_ftd.h"
#include "openthread/instance.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_heap_caps.h"

static const char *TAG = "ROUTER_MONITOR";

#define MONITOR_INTERVAL_MS  30000  // Log every 30 seconds

/**
 * @brief Get device role as string
 */
static const char *role_to_string(otDeviceRole role)
{
    switch (role) {
        case OT_DEVICE_ROLE_DISABLED: return "Disabled";
        case OT_DEVICE_ROLE_DETACHED: return "Detached";
        case OT_DEVICE_ROLE_CHILD:    return "Child";
        case OT_DEVICE_ROLE_ROUTER:   return "Router";
        case OT_DEVICE_ROLE_LEADER:   return "Leader";
        default:                      return "Unknown";
    }
}

/**
 * @brief Log network status
 */
static void log_network_status(void)
{
    otInstance *instance = esp_openthread_get_instance();

    esp_openthread_lock_acquire(portMAX_DELAY);

    otDeviceRole role = otThreadGetDeviceRole(instance);
    uint8_t channel = otLinkGetChannel(instance);
    uint16_t panid = otLinkGetPanId(instance);

    ESP_LOGI(TAG, "Network Status: Role=%s, Channel=%d, PAN ID=0x%04x",
             role_to_string(role), channel, panid);

    esp_openthread_lock_release();
}

/**
 * @brief Log child table
 */
static void log_child_table(void)
{
    otInstance *instance = esp_openthread_get_instance();

    esp_openthread_lock_acquire(portMAX_DELAY);

    uint16_t child_index = 0;
    otChildInfo child_info;
    uint16_t child_count = 0;

    while (otThreadGetChildInfoByIndex(instance, child_index, &child_info) == OT_ERROR_NONE) {
        child_count++;
        child_index++;

        ESP_LOGI(TAG, "Child %d: RLOC16=0x%04x, Age=%lu, Timeout=%lu, LinkQuality=%d, RxOnWhenIdle=%d",
                 child_count,
                 child_info.mRloc16,
                 (unsigned long)child_info.mAge,
                 (unsigned long)child_info.mTimeout,
                 child_info.mLinkQualityIn,
                 child_info.mRxOnWhenIdle ? 1 : 0);
    }

    if (child_count == 0) {
        ESP_LOGI(TAG, "No children connected");
    } else {
        ESP_LOGI(TAG, "Total children: %d", child_count);
    }

    esp_openthread_lock_release();
}

/**
 * @brief Log memory usage
 */
static void log_memory_usage(void)
{
    size_t free_heap = heap_caps_get_free_size(MALLOC_CAP_DEFAULT);
    size_t min_free_heap = heap_caps_get_minimum_free_size(MALLOC_CAP_DEFAULT);

    ESP_LOGI(TAG, "Memory: Free=%u bytes, Min Free Ever=%u bytes",
             free_heap, min_free_heap);
}

/**
 * @brief Router monitoring task main loop
 */
void router_monitor_task(void *pvParameters)
{
    ESP_LOGI(TAG, "Router monitoring task started");

    while (1) {
        vTaskDelay(pdMS_TO_TICKS(MONITOR_INTERVAL_MS));

        ESP_LOGI(TAG, "========== Router Health Report ==========");
        log_network_status();
        log_child_table();
        log_memory_usage();
        ESP_LOGI(TAG, "==========================================");
    }

    vTaskDelete(NULL);
}
