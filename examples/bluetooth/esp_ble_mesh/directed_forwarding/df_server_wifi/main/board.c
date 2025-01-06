/* board.c - Board-specific hooks */

/*
 * SPDX-FileCopyrightText: 2017 Intel Corporation
 * SPDX-FileContributor: 2018-2021 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "iot_button.h"
#include "led_strip.h"
#include "sdkconfig.h"
#include <stdio.h>

#define BUTTON_IO_NUM 0
#define BUTTON_ACTIVE_LEVEL 0

static const char *TAG = "example";

/* Use project configuration menu (idf.py menuconfig) to choose the GPIO to
   blink, or you can edit the following line and set a number here.
*/

static uint8_t s_led_state = 0;

#if defined(CONFIG_BLE_MESH_ESP_WROOM_32) || defined(CONFIG_BLE_MESH_ESP_WROVER)

#define BLINK_GPIO GPIO_NUM_12

static void blink_led(void) {
  /* Set the GPIO level according to the state (LOW or HIGH)*/
  gpio_set_level(BLINK_GPIO, s_led_state);
}

static void configure_led(void) {
  ESP_LOGI(TAG, "Example configured to blink GPIO LED!");
  gpio_reset_pin(BLINK_GPIO);
  /* Set the GPIO as a push/pull output */
  gpio_set_direction(BLINK_GPIO, GPIO_MODE_OUTPUT);
}

#elif defined(CONFIG_BLE_MESH_ESP32C6_DEV)
#define BLINK_GPIO GPIO_NUM_8

static led_strip_handle_t led_strip;

static void blink_led(void) {
  /* If the addressable LED is enabled */
  if (s_led_state) {
    /* Set the LED pixel using RGB from 0 (0%) to 255 (100%) for each color */
    led_strip_set_pixel(led_strip, 0, 150, 150, 150);
    /* Refresh the strip to send data */
    led_strip_refresh(led_strip);
  } else {
    /* Set all LED off to clear all pixels */
    led_strip_clear(led_strip);
  }
}

static void configure_led(void) {
  /* LED strip initialization with the GPIO and pixels number*/
  led_strip_config_t strip_config = {
      .strip_gpio_num = BLINK_GPIO,
      .max_leds = 1, // at least one LED on board
  };
  led_strip_rmt_config_t rmt_config = {
      .resolution_hz = 10 * 1000 * 1000, // 10MHz
      .flags.with_dma = false,
  };
  ESP_ERROR_CHECK(
      led_strip_new_rmt_device(&strip_config, &rmt_config, &led_strip));
  /* Set all LED off to clear all pixels */
  led_strip_clear(led_strip);
  led_strip_refresh(led_strip);
}

#endif

static void button_tap_cb(void *arg) {
  ESP_LOGI(TAG, "tap cb (%s)", (char *)arg);

  // example_ble_mesh_send_gen_onoff_set();
}

static void board_button_init(void) {
  button_handle_t btn_handle =
      iot_button_create(BUTTON_IO_NUM, BUTTON_ACTIVE_LEVEL);
  if (btn_handle) {
    iot_button_set_evt_cb(btn_handle, BUTTON_CB_RELEASE, button_tap_cb,
                          "RELEASE");
  }
}

void board_init(void) {
  configure_led();
  board_button_init();
}

void blink_task(void *arg) {
  for (int i = 0; i < 26; i++) {
    blink_led();
    s_led_state = !s_led_state;
    vTaskDelay(300 / portTICK_PERIOD_MS);
  }
  s_led_state = 0;
  blink_led();
  vTaskDelete(NULL);
}

void blink() { xTaskCreate(blink_task, "blink", 2048, NULL, 10, NULL); }
