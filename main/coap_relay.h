/*
 * SPDX-FileCopyrightText: 2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Thread Router - CoAP Relay Task
 */

#pragma once

#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief CoAP relay task entry point
 *
 * This task performs the following operations:
 * 1. Start CoAP server listening on /sensor/data
 * 2. Receive sensor_data_t from child SEDs
 * 3. Parse and validate binary payloads
 * 4. Forward to Border Router via CoAP POST (relay mode)
 * 5. Log relay statistics (messages relayed, success rate)
 * 6. Handle errors and retransmissions
 *
 * Task configuration:
 * - Priority: 6 (high - network timing sensitive)
 * - Stack size: 8192 bytes (larger for CoAP server + client)
 * - Listens on port 5683 (standard CoAP)
 *
 * Relay behavior:
 * - Receives from children: CoAP POST /sensor/data (binary payload)
 * - Sends to BR: CoAP POST /sensor/data (same binary payload)
 * - Preserves device_id from child SED
 * - Adds relay metadata in logs (child address, relay hop count)
 *
 * @param pvParameters Task parameters (unused, pass NULL)
 */
void coap_relay_task(void *pvParameters);

#ifdef __cplusplus
}
#endif
