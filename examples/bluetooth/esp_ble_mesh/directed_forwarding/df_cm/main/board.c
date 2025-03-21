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

static uint32_t current_color = WHITE;

static uint32_t saved_color = WHITE;

static uint8_t s_led_state = 1;

static uint32_t displayed_number = 0x8888;

typedef struct {
  TaskHandle_t handle;
  bool delete_requested;
} task_control_t;

static task_control_t my_task_control = {NULL, false};

// Controls which segments are illuminated, in order {a,b,c,d,e,f,g,dp}
const int seven_seg_io[8] = {GPIO_NUM_2, GPIO_NUM_1,  GPIO_NUM_6, GPIO_NUM_12,
                             GPIO_NUM_5, GPIO_NUM_11, GPIO_NUM_7, GPIO_NUM_20};

// Which digit to select, in order {D4, D3, D2, D1}, or from high to low value
// (0xD1D2D3D4)
const int digit_select_io[4] = {GPIO_NUM_15, GPIO_NUM_4, GPIO_NUM_10,
                                GPIO_NUM_3};

const int digits[16][8] = {
    //       a
    //      ---
    //  f  |   | b
    //      ---  g
    //  e  |   | c
    //      ---  . dp
    //       d

    // Common Anode (Active Low - 0 is ON)
    {0, 0, 0, 0, 0, 0, 1, 1}, // 0
    {1, 0, 0, 1, 1, 1, 1, 1}, // 1
    {0, 0, 1, 0, 0, 1, 0, 1}, // 2
    {0, 0, 0, 0, 1, 1, 0, 1}, // 3
    {1, 0, 0, 1, 1, 0, 0, 1}, // 4
    {0, 1, 0, 0, 1, 0, 0, 1}, // 5
    {0, 1, 0, 0, 0, 0, 0, 1}, // 6
    {0, 0, 0, 1, 1, 1, 1, 1}, // 7
    {0, 0, 0, 0, 0, 0, 0, 1}, // 8
    {0, 0, 0, 0, 1, 0, 0, 1}, // 9
    {0, 0, 0, 1, 0, 0, 0, 1}, // A (10)
    {1, 1, 0, 0, 0, 0, 0, 1}, // B (11)
    {0, 1, 1, 0, 0, 0, 1, 1}, // C (12)
    {1, 0, 0, 0, 0, 1, 0, 1}, // D (13)
    {0, 1, 1, 0, 0, 0, 0, 1}, // E (14)
    {0, 1, 1, 1, 0, 0, 0, 1}  // F (15)
};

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

// LED WHITE : ACTIVATED, GRID
// LED GRAY : ACTIVATED, LINEAR
// LED BLACK : DEACTIVATED
// BLINK BLUE : TEST REACH, RECEIVED
// BLINK TURQUOISE : INIT TEST REACH
// BLINK YELLOW : PATH CREATED, TARGET
// BLINK PINK : PATH CREATED, RELAY
// LED PINK : AUTO TEST

static void button_tap_cb(void *arg) {
  if (current_color == WHITE) {
    ESP_LOGE(TAG, "WHITE");
    set_color(GREY);
    ble_mesh_set_topology(LINEAR);
  } else {
    if (current_color == BLACK) {
      enable_df();
    }
    ESP_LOGE(TAG, "ELSE");
    set_color(WHITE);
    ble_mesh_set_topology(GRID);
  }
}

static void button_press_test_reach_cb(void *arg) {
  blink(TURQUOISE);
  send_to_surrounding_nodes();
}

static void button_press_df_cb(void *arg) {
  if (current_color == BLACK) {
    set_color(WHITE);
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

void digit_display_init() {
  gpio_config_t io_conf;
  io_conf.intr_type = GPIO_INTR_DISABLE;
  io_conf.mode = GPIO_MODE_OUTPUT;
  io_conf.pin_bit_mask = GPIO_BIT_MASK;
  io_conf.pull_down_en = GPIO_PULLDOWN_DISABLE;
  io_conf.pull_up_en = GPIO_PULLUP_DISABLE;
  gpio_config(&io_conf);
}

void display_number_task(void *arg) {
  while (1) {
    uint32_t number = displayed_number;
    for (int i = 0; i < 4; i++) {
      uint8_t digit_value = number & 15;
      number >>= 4;
      for (int j = 0; j < 4; j++) {
        if (j == i) {
          gpio_set_level(digit_select_io[j], 1);
        } else {
          gpio_set_level(digit_select_io[j], 0);
        }
      }
      for (int k = 0; k < 8; k++) {
        gpio_set_level(seven_seg_io[k], digits[digit_value][k]);
      }
      vTaskDelay(1);
    }
    taskYIELD();
  }
  vTaskDelete(NULL);
}

void board_init(void) {
  configure_led();
  board_button_init();
  set_led();
  digit_display_init();
  xTaskCreate(display_number_task, "display", 2048, NULL, 5, NULL);
}

void blink_task(void *arg) {
  clear_led();
  saved_color = current_color;
  current_color = *((uint32_t *)arg);
  free(arg);

  for (int i = 0; i < 10; i++) {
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
  BaseType_t res = xTaskCreate(blink_task, "blink", 2048, (void *)c, 10,
                               &my_task_control.handle);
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

void set_number_displayed(uint32_t number) { displayed_number = number; }
