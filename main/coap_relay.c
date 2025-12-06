/*
 * SPDX-FileCopyrightText: 2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Thread Router - CoAP Relay Implementation
 */

#include <string.h>
#include "coap_relay.h"
#include "sensor_data.h"
#include "esp_log.h"
#include "esp_openthread.h"
#include "esp_openthread_lock.h"
#include "openthread/coap.h"
#include "openthread/thread.h"
#include "openthread/instance.h"
#include "openthread/ip6.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "COAP_RELAY";

// CoAP configuration
#define COAP_URI_PATH           "sensordata"
#define COAP_DEFAULT_PORT       5683
#define COAP_CONTENT_FORMAT_OCTET_STREAM  42

// Relay statistics
static uint32_t s_messages_received = 0;
static uint32_t s_messages_relayed = 0;
static uint32_t s_relay_failures = 0;

/**
 * @brief Get Border Router IPv6 address (Thread leader)
 */
static esp_err_t get_border_router_address(otIp6Address *br_address)
{
    otInstance *instance = esp_openthread_get_instance();

    esp_openthread_lock_acquire(portMAX_DELAY);

    // Get Thread leader data
    otLeaderData leader_data;
    otError error = otThreadGetLeaderData(instance, &leader_data);

    if (error != OT_ERROR_NONE) {
        esp_openthread_lock_release();
        ESP_LOGE(TAG, "Failed to get leader data: %d", error);
        return ESP_FAIL;
    }

    // Get leader RLOC16
    uint16_t leader_rloc16 = (leader_data.mLeaderRouterId << 10);

    // Get mesh-local prefix
    const otMeshLocalPrefix *ml_prefix = otThreadGetMeshLocalPrefix(instance);

    // Construct leader's mesh-local EID
    memcpy(br_address->mFields.m8, ml_prefix->m8, 8);
    br_address->mFields.m8[8] = 0x00;
    br_address->mFields.m8[9] = 0x00;
    br_address->mFields.m8[10] = 0x00;
    br_address->mFields.m8[11] = 0xff;
    br_address->mFields.m8[12] = 0xfe;
    br_address->mFields.m8[13] = 0x00;
    br_address->mFields.m8[14] = (leader_rloc16 >> 8) & 0xff;
    br_address->mFields.m8[15] = leader_rloc16 & 0xff;

    esp_openthread_lock_release();

    ESP_LOGD(TAG, "Border Router: %02x%02x:%02x%02x:%02x%02x:%02x%02x:%02x%02x:%02x%02x:%02x%02x:%02x%02x",
             br_address->mFields.m8[0], br_address->mFields.m8[1],
             br_address->mFields.m8[2], br_address->mFields.m8[3],
             br_address->mFields.m8[4], br_address->mFields.m8[5],
             br_address->mFields.m8[6], br_address->mFields.m8[7],
             br_address->mFields.m8[8], br_address->mFields.m8[9],
             br_address->mFields.m8[10], br_address->mFields.m8[11],
             br_address->mFields.m8[12], br_address->mFields.m8[13],
             br_address->mFields.m8[14], br_address->mFields.m8[15]);

    return ESP_OK;
}

/**
 * @brief Relay sensor data to Border Router
 */
static esp_err_t relay_to_border_router(const sensor_data_t *data, const otIp6Address *child_addr)
{
    otInstance *instance = esp_openthread_get_instance();
    otIp6Address br_address;

    // Get BR address
    if (get_border_router_address(&br_address) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to get Border Router address");
        return ESP_FAIL;
    }

    esp_openthread_lock_acquire(portMAX_DELAY);

    // Create CoAP request
    otMessage *request = otCoapNewMessage(instance, NULL);
    if (request == NULL) {
        esp_openthread_lock_release();
        ESP_LOGE(TAG, "Failed to allocate CoAP message for relay");
        return ESP_FAIL;
    }

    // Initialize as CON POST
    otCoapMessageInit(request, OT_COAP_TYPE_CONFIRMABLE, OT_COAP_CODE_POST);
    otCoapMessageGenerateToken(request, 2);

    // Add URI-Path options
    otError error = otCoapMessageAppendUriPathOptions(request, COAP_URI_PATH);
    error |= otCoapMessageAppendContentFormatOption(request, COAP_CONTENT_FORMAT_OCTET_STREAM);
    error |= otCoapMessageSetPayloadMarker(request);

    if (error != OT_ERROR_NONE) {
        ESP_LOGE(TAG, "Failed to build CoAP relay request: %d", error);
        otMessageFree(request);
        esp_openthread_lock_release();
        return ESP_FAIL;
    }

    // Append original sensor data (preserve child's device_id)
    error = otMessageAppend(request, data, sizeof(sensor_data_t));
    if (error != OT_ERROR_NONE) {
        ESP_LOGE(TAG, "Failed to append relay payload: %d", error);
        otMessageFree(request);
        esp_openthread_lock_release();
        return ESP_FAIL;
    }

    // Prepare message info
    otMessageInfo message_info;
    memset(&message_info, 0, sizeof(message_info));
    memcpy(&message_info.mPeerAddr, &br_address, sizeof(otIp6Address));
    message_info.mPeerPort = COAP_DEFAULT_PORT;

    // Send relay request (no response handler needed for relay)
    error = otCoapSendRequest(instance, request, &message_info, NULL, NULL);

    esp_openthread_lock_release();

    if (error != OT_ERROR_NONE) {
        ESP_LOGE(TAG, "Failed to send relay request: %d", error);
        s_relay_failures++;
        return ESP_FAIL;
    }

    s_messages_relayed++;

    ESP_LOGI(TAG, "Relayed from child [%02x%02x:...:%02x%02x] - Device: %s, T: %.2f°C, H: %.2f%%, P: %.2f hPa, G: %.0f Ω",
             child_addr->mFields.m8[0], child_addr->mFields.m8[1],
             child_addr->mFields.m8[14], child_addr->mFields.m8[15],
             data->device_id, data->temperature, data->humidity,
             data->pressure, data->gas_concentration);

    return ESP_OK;
}

/**
 * @brief CoAP server request handler
 *
 * Receives sensor data from child SEDs and relays to Border Router
 */
static void coap_request_handler(void *context, otMessage *message,
                                  const otMessageInfo *message_info)
{
    (void)context;
    otError error = OT_ERROR_NONE;

    s_messages_received++;

    // Verify this is a POST request
    if (otCoapMessageGetCode(message) != OT_COAP_CODE_POST) {
        ESP_LOGW(TAG, "Received non-POST request, ignoring");
        return;
    }

    // Get payload
    uint16_t offset = otMessageGetOffset(message);
    uint16_t payload_length = otMessageGetLength(message) - offset;

    if (payload_length != sizeof(sensor_data_t)) {
        ESP_LOGW(TAG, "Invalid payload size: %d (expected %d)", payload_length, sizeof(sensor_data_t));
        return;
    }

    // Read sensor data from message
    sensor_data_t data;
    uint16_t bytes_read = otMessageRead(message, offset, &data, sizeof(sensor_data_t));

    if (bytes_read != sizeof(sensor_data_t)) {
        ESP_LOGE(TAG, "Failed to read sensor data from CoAP message");
        return;
    }

    // Log received data
    ESP_LOGI(TAG, "Received from child - Device: %s, T: %.2f°C, H: %.2f%%, P: %.2f hPa, G: %.0f Ω",
             data.device_id, data.temperature, data.humidity,
             data.pressure, data.gas_concentration);

    // Relay to Border Router
    esp_err_t ret = relay_to_border_router(&data, &message_info->mPeerAddr);

    // Send CoAP response to child SED
    otInstance *instance = esp_openthread_get_instance();
    otMessage *response = otCoapNewMessage(instance, NULL);

    if (response != NULL) {
        otCoapMessageInitResponse(response, message,
                                   (ret == ESP_OK) ? OT_COAP_TYPE_ACKNOWLEDGMENT : OT_COAP_TYPE_RESET,
                                   (ret == ESP_OK) ? OT_COAP_CODE_CHANGED : OT_COAP_CODE_INTERNAL_ERROR);

        error = otCoapSendResponse(instance, response, message_info);

        if (error != OT_ERROR_NONE && response != NULL) {
            ESP_LOGW(TAG, "Failed to send CoAP response to child: %d", error);
            otMessageFree(response);
        }
    }

    // Periodically log statistics
    if (s_messages_received % 10 == 0) {
        ESP_LOGI(TAG, "Relay Statistics: Received=%lu, Relayed=%lu, Failed=%lu (%.1f%% success)",
                 s_messages_received, s_messages_relayed, s_relay_failures,
                 (float)s_messages_relayed * 100.0f / (s_messages_received > 0 ? s_messages_received : 1));
    }
}

/**
 * @brief CoAP relay task main loop
 */
void coap_relay_task(void *pvParameters)
{
    ESP_LOGI(TAG, "CoAP relay task started");

    // Wait for Thread network to become Router
    otInstance *instance = esp_openthread_get_instance();
    otDeviceRole role;

    while (1) {
        esp_openthread_lock_acquire(portMAX_DELAY);
        role = otThreadGetDeviceRole(instance);
        esp_openthread_lock_release();

        if (role >= OT_DEVICE_ROLE_ROUTER) {
            ESP_LOGI(TAG, "Thread network operational as Router - Starting CoAP server");
            break;
        }

        ESP_LOGD(TAG, "Waiting for Router role (current: %d)", role);
        vTaskDelay(pdMS_TO_TICKS(1000));
    }

    // Start CoAP server
    esp_openthread_lock_acquire(portMAX_DELAY);

    otError error = otCoapStart(instance, COAP_DEFAULT_PORT);
    if (error != OT_ERROR_NONE) {
        ESP_LOGE(TAG, "Failed to start CoAP server: %d", error);
        esp_openthread_lock_release();
        vTaskDelete(NULL);
        return;
    }

    // Register CoAP resource
    otCoapResource resource;
    memset(&resource, 0, sizeof(resource));
    resource.mUriPath = COAP_URI_PATH;
    resource.mHandler = coap_request_handler;
    resource.mContext = NULL;

    otCoapAddResource(instance, &resource);
    ESP_LOGI(TAG, "CoAP resource registered at: %s", COAP_URI_PATH);

    esp_openthread_lock_release();

    ESP_LOGI(TAG, "CoAP server listening on /sensordata - Ready to relay from children");

    // Main loop - keep task alive
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(10000));

        // Periodic health check
        ESP_LOGD(TAG, "CoAP relay active - Messages: RX=%lu, Relayed=%lu, Failed=%lu",
                 s_messages_received, s_messages_relayed, s_relay_failures);
    }

    // Cleanup (never reached)
    vTaskDelete(NULL);
}
