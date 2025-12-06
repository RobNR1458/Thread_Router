/*
 * SPDX-FileCopyrightText: 2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Thread Router - Child and Network Monitoring
 */

#pragma once

#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Router monitoring task
 *
 * Periodically logs:
 * - Number of connected children
 * - Child link quality
 * - Router role and network state
 * - Relay statistics
 * - Memory usage
 *
 * @param pvParameters Task parameters (unused)
 */
void router_monitor_task(void *pvParameters);

#ifdef __cplusplus
}
#endif
