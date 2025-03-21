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
#include "mesh.h"
#include "sdkconfig.h"
#include <stdint.h>
#include <stdio.h>
#include <sys/types.h>

#define BUTTON_ACTIVE_LEVEL 0

/* Use project configuration menu (idf.py menuconfig) to choose the GPIO to
   blink, or you can edit the following line and set a number here.
*/

static uint32_t current_color = RED;

static uint32_t saved_color = RED;

static uint8_t s_led_state = 1;

typedef struct {
  TaskHandle_t handle;
  bool delete_requested;
} task_control_t;

static task_control_t my_task_control = {NULL, false};

#if defined(CONFIG_BLE_MESH_ESP_WROOM_32) || defined(CONFIG_BLE_MESH_ESP_WROVER)

#define BLINK_GPIO GPIO_NUM_12
#define BUTTON_IO_NUM GPIO_NUM_0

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
#define BUTTON_IO_NUM GPIO_NUM_9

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
  led_strip_clear(led_strip);
  led_strip_refresh(led_strip);
}

static void set_led(void) {
  led_strip_set_pixel(led_strip, 0, GET_RED(current_color),
                      GET_GREEN(current_color), GET_BLUE(current_color));
  led_strip_refresh(led_strip);
}

#endif

// LED RED : ACTIVATED, GRID
// LED SALMON : ACTIVATED, LINEAR
// LED BLACK : DEACTIVATED
// LED GREEN : RECEIVED VIA DF TO NODE ONOFF
// BLINK BLUE : TEST REACH
// BLINK TURQUOISE : INIT TEST REACH
// BLINK YELLOW : PATH CREATED, TARGET
// BLINK PINK : PATH CREATED, RELAY

static void button_tap_cb(void *arg) {
  if (current_color == RED) {
    ESP_LOGE(TAG, "FROM RED, TO LINEAR");
    set_color(SALMON);
    ble_mesh_set_topology(LINEAR);
  } else {
    ESP_LOGE(TAG, "FROM SALMON, TO GRID");
    if (current_color == BLACK) {
      enable_df();
    }
    set_color(RED);
    ble_mesh_set_topology(GRID);
  }
}

static void button_press_test_reach_cb(void *arg) {
  blink(TURQUOISE);
  send_to_surrounding_nodes();
}

static void button_press_df_cb(void *arg) {
  if (current_color == BLACK) {
    set_color(RED);
    enable_df();
  } else {
    set_color(BLACK);
    disable_df();
  }
}

static void board_button_init(void) {
  button_handle_t btn_handle =
      iot_button_create(BUTTON_IO_NUM, BUTTON_ACTIVE_LEVEL);
  if (btn_handle) {
    iot_button_set_evt_cb(btn_handle, BUTTON_CB_TAP, button_tap_cb, NULL);
    iot_button_add_custom_cb(btn_handle, 1, button_press_test_reach_cb, NULL);
    iot_button_add_custom_cb(btn_handle, 2, button_press_df_cb, NULL);
  }
}

void board_init(void) {
  configure_led();
  board_button_init();
  set_led();
}

void blink_task(void *arg) {
  clear_led();
  saved_color = current_color;
  current_color = *((uint32_t *)arg);
  free(arg);

  for (int i = 0; i < 10; i++) {
    // Check for deletion request
    if (my_task_control.delete_requested) {
      break;
    }
    blink_led();
    s_led_state = !s_led_state;
    vTaskDelay(290 / portTICK_PERIOD_MS);
    taskYIELD();
  }
  s_led_state = 1;

  clear_led();
  current_color = saved_color;
  set_led();

  my_task_control.handle = NULL;
  my_task_control.delete_requested = false;

  vTaskDelete(NULL);
}

esp_err_t delete_my_task() {
  if (my_task_control.handle == NULL) {
    ESP_LOGW(TAG, "No task to delete.");
    return ESP_OK;
  }

  my_task_control.delete_requested = true;

  TickType_t start_time = xTaskGetTickCount();
  TickType_t timeout_ticks = pdMS_TO_TICKS(5000); // 5-second timeout.

  while (my_task_control.handle != NULL) {
    vTaskDelay(pdMS_TO_TICKS(100));
    if ((xTaskGetTickCount() - start_time) > timeout_ticks) {
      ESP_LOGE(TAG, "Timeout waiting for task to delete.");
      // Force delete if timeout is reached, but log a warning.  This is a last
      // resort.
      vTaskDelete(my_task_control.handle);
      my_task_control.handle = NULL;
      my_task_control.delete_requested = false;
      return ESP_ERR_TIMEOUT;
    }
  }

  ESP_LOGI(TAG, "Task deleted successfully.");
  return ESP_OK;
}

void blink(uint32_t color) {
  uint32_t *c = (uint32_t *)malloc(sizeof(uint32_t));
  *c = color;

  if (my_task_control.handle != NULL) {
    if (delete_my_task() != ESP_OK) {
      ESP_LOGE(TAG, "Failed to delete existing task.");
      return;
    }
  }
  BaseType_t res =
      xTaskCreate(blink_task, "blink", 2048, (void *)c, 10, &my_task_control.handle);
  if (res != pdPASS) {
    ESP_LOGE(TAG, "Failed to create task.");
    my_task_control.handle = NULL; // Ensure handle is NULL on failure
    return;
  }
}

void set_color(uint32_t color) {
  if (my_task_control.handle != NULL) {
    if (delete_my_task() != ESP_OK) {
      ESP_LOGE(TAG, "Failed to delete existing task.");
      return;
    }
  }
  current_color = color;
  clear_led();
  set_led();
}
