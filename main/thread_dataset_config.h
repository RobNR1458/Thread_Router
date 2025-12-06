/*
 * Thread Network Dataset Configuration
 *
 * INSTRUCTIONS:
 * 1. Get the dataset from your Thread Border Router using:
 *    > dataset active -x
 * 2. Copy the HEX string and paste it in THREAD_DATASET_HEX below
 * 3. Set THREAD_AUTO_PROVISION_ENABLED to 1 to enable auto-provisioning
 * 4. Build and flash - router will auto-join network without CLI commands
 *
 * IMPORTANT:
 * - Dataset MUST match your Thread Border Router exactly
 * - If dataset changes on BR, update this file and reflash
 * - If THREAD_AUTO_PROVISION_ENABLED is 0, use manual CLI provisioning
 */

#ifndef THREAD_DATASET_CONFIG_H
#define THREAD_DATASET_CONFIG_H

// ========================================
// AUTO-PROVISIONING CONFIGURATION
// ========================================

/**
 * Enable/Disable automatic network provisioning
 *
 * 0 = Disabled - Use manual CLI provisioning (dataset set active ...)
 * 1 = Enabled  - Auto-provision using THREAD_DATASET_HEX on first boot
 */
#define THREAD_AUTO_PROVISION_ENABLED   1

/**
 * Thread Network Dataset (Hexadecimal string)
 *
 * Example dataset from Thread Border Router:
 * "0e080000000000010000000300001035060004001fffe00208dead00beef00cafe0708fddead00beef00000510445f2b5ca6f2a93a55ce570a70efdcb00030a4f70656e5468726561640102123404103fc7bf76ae7d99dc9c050b39a7e3d7fd0c0402a0f7f8"
 *
 * To get this from your Border Router:
 *   > dataset active -x
 */
#define THREAD_DATASET_HEX  "0e080000000000010000000300000f4a0300001735060004001fffe00208dead00beef00cafe0708fd000db800a00000051000112233445566778899aabbccddeeff030e4f70656e5468726561642d455350010212340410104810e2315100afd6bc9215a6bfac530c0402a0f7f8"

// ========================================
// LED CONFIGURATION (Optional)
// ========================================

/**
 * LED indicator patterns for Thread roles:
 *
 * - DISABLED (Red):     Not connected to any network
 * - DETACHED (Yellow):  Network credentials set, trying to attach
 * - CHILD (Blue):       Connected as child (not router yet)
 * - ROUTER (Green):     Connected as router (can accept children)
 * - LEADER (Cyan):      Network leader (shouldn't happen for this device)
 *
 * These are automatically controlled by CONFIG_OPENTHREAD_STATE_INDICATOR_ENABLE
 */

// LED strip configuration (if using WS2812B RGB LED)
// Configure in menuconfig: Component config → OpenThread → State indicator
// Default GPIO: Check your board's LED pin

#endif // THREAD_DATASET_CONFIG_H
