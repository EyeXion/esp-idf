/* board.c - Board-specific hooks */

/*
 * SPDX-FileCopyrightText: 2017 Intel Corporation
 * SPDX-FileContributor: 2018-2021 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "board.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "iot_button.h"
#include "led_strip.h"
#include "sdkconfig.h"
#include <stdint.h>
#include <stdio.h>
#include <sys/types.h>

#define BUTTON_IO_NUM GPIO_NUM_9
#define BUTTON_ACTIVE_LEVEL 0

/* Use project configuration menu (idf.py menuconfig) to choose the GPIO to
   blink, or you can edit the following line and set a number here.
*/

static uint32_t current_color = BLACK;

static uint8_t s_led_state = 1;

static uint8_t mutex = 0;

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

static void clear_led() {
  s_led_state = 0;
  gpio_set_level(BLINK_GPIO, s_led_state);
}

static void set_led() {
  s_led_state = 1;
  gpio_set_level(BLINK_GPIO, s_led_state);
}

#elif defined(CONFIG_BLE_MESH_ESP32C6_DEV)
#define BLINK_GPIO GPIO_NUM_8

static led_strip_handle_t led_strip;

static void blink_led(void) {
  /* If the addressable LED is enabled */
  if (s_led_state) {
    /* Set the LED pixel using RGB from 0 (0%) to 255 (100%) for each color */
    led_strip_set_pixel(led_strip, 0, GET_RED(current_color),
                        GET_GREEN(current_color), GET_BLUE(current_color));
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

static void clear_led(void) {
  if (!mutex) {
    mutex = 1;
  } else {
    return;
  }
  led_strip_clear(led_strip);
  led_strip_refresh(led_strip);
  mutex = 0;
}

static void set_led(void) {
  if (!mutex) {
    mutex = 1;
  } else {
    return;
  }
  led_strip_set_pixel(led_strip, 0, GET_RED(current_color),
                      GET_GREEN(current_color), GET_BLUE(current_color));
  led_strip_refresh(led_strip);
  mutex = 0;
}

#endif

static void button_tap_cb(void *arg) {
  if (current_color == BLACK) {
    ESP_LOGE(TAG, "BLACK");
    current_color = RED;
    enable_df();
  } else {
    ESP_LOGE(TAG, "RED or GREEN");
    current_color = BLACK;
    disable_df();
  }
  clear_led();
  set_led();
}

static void button_press_test_reach_cb(void *arg) {
  blink(BLUE);
  send_to_surrounding_nodes();
}

static void button_press_linear_topology(void *arg) {
  set_led();
  ble_mesh_set_topology(LINEAR);
}

static void board_button_init(void) {
  button_handle_t btn_handle =
      iot_button_create(BUTTON_IO_NUM, BUTTON_ACTIVE_LEVEL);
  if (btn_handle) {
    iot_button_set_evt_cb(btn_handle, BUTTON_CB_TAP, button_tap_cb, NULL);
    iot_button_add_custom_cb(btn_handle, 2, button_press_test_reach_cb, NULL);
    iot_button_add_custom_cb(btn_handle, 3, button_press_linear_topology, NULL);
  }
}

void board_init(void) {
  configure_led();
  board_button_init();
  set_led();
}

void blink_task(void *arg) {
  if (!mutex) {
    mutex = 1;
  } else {
    free(arg);
    vTaskDelete(NULL);
  }
  uint32_t saved_color = current_color;
  current_color = *((uint32_t *)arg);
  free(arg);
  clear_led();

  for (int i = 0; i < 10; i++) {
    blink_led();
    s_led_state = !s_led_state;
    vTaskDelay(600 / portTICK_PERIOD_MS);
  }
  s_led_state = 1;
  mutex = 0;

  clear_led();
  current_color = saved_color;
  set_led();

  vTaskDelete(NULL);
}

void blink(uint32_t color) {
  uint32_t *c = (uint32_t *)malloc(sizeof(uint32_t));
  *c = color;
  xTaskCreate(blink_task, "blink", 2048, (void *)c, 10, NULL);
}

void set_color(uint32_t color) {
  current_color = color;
  clear_led();
  set_led();
}
