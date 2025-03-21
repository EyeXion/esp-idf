/* board.h - Board-specific hooks */

/*
 * SPDX-FileCopyrightText: 2017 Intel Corporation
 * SPDX-FileContributor: 2018-2021 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef _BOARD_H_
#define _BOARD_H_

#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif /**< __cplusplus */

#include "driver/gpio.h"
#include "esp_ble_mesh_defs.h"
#include "iot_button.h"
#include "mesh.h"

#define RGB_COLOR(r, g, b)                                                     \
  ((uint32_t)((((r) & 0xFF) << 16) | (((g) & 0xFF) << 8) | ((b) & 0xFF)))
#define GET_RED(color) (((color) >> 16) & 0xFF)
#define GET_GREEN(color) (((color) >> 8) & 0xFF)
#define GET_BLUE(color) ((color) & 0xFF)

#define GPIO_BIT_MASK  ((1ULL<<GPIO_NUM_2) | (1ULL<<GPIO_NUM_1) | (1ULL<<GPIO_NUM_6)  | (1ULL<<GPIO_NUM_4) | (1ULL<<GPIO_NUM_5) | (1ULL<<GPIO_NUM_11) | (1ULL<<GPIO_NUM_7) | (1ULL<<GPIO_NUM_20) | (1ULL<<GPIO_NUM_15) | (1ULL<<GPIO_NUM_12) | (1ULL<<GPIO_NUM_10) | (1ULL<<GPIO_NUM_3))

#define RED RGB_COLOR(255, 0, 0)
#define GREEN RGB_COLOR(0, 255, 0)
#define BLUE RGB_COLOR(0, 0, 255)
#define TURQUOISE RGB_COLOR(0, 255, 120)
#define WHITE RGB_COLOR(255, 255, 255)
#define GREY RGB_COLOR(50, 50, 50)
#define PINK RGB_COLOR(200, 0, 200)
#define YELLOW RGB_COLOR(255, 255, 0)
#define BLACK RGB_COLOR(0, 0, 0)

#if defined(CONFIG_BLE_MESH_ESP_WROOM_32)
#define LED_R GPIO_NUM_25
#define LED_G GPIO_NUM_26
#define LED_B GPIO_NUM_27
#elif defined(CONFIG_BLE_MESH_ESP_WROVER)
#define LED_R GPIO_NUM_0
#define LED_G GPIO_NUM_2
#define LED_B GPIO_NUM_4
#elif defined(CONFIG_BLE_MESH_ESP32C3_DEV)
#define LED_R GPIO_NUM_8
#define LED_G GPIO_NUM_8
#define LED_B GPIO_NUM_8
#elif defined(CONFIG_BLE_MESH_ESP32S3_DEV)
#define LED_R GPIO_NUM_47
#define LED_G GPIO_NUM_47
#define LED_B GPIO_NUM_47
#elif defined(CONFIG_BLE_MESH_ESP32C6_DEV)
#define LED_R GPIO_NUM_8
#define LED_G GPIO_NUM_8
#define LED_B GPIO_NUM_8
#elif defined(CONFIG_BLE_MESH_ESP32H2_DEV)
#define LED_R GPIO_NUM_8
#define LED_G GPIO_NUM_8
#define LED_B GPIO_NUM_8
#elif defined(CONFIG_BLE_MESH_ESP32C5_DEV)
#define LED_R GPIO_NUM_8
#define LED_G GPIO_NUM_8
#define LED_B GPIO_NUM_8
#endif

void board_init(void);
void blink(uint32_t color);
void set_color(uint32_t color);
void set_number_displayed(uint32_t number);

#ifdef __cplusplus
}
#endif /**< __cplusplus */

#endif /* _BOARD_H_ */
