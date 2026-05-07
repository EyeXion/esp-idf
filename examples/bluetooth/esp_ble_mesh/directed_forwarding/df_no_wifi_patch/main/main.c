/* main.c - Application main entry point */

/*
 * SPDX-FileCopyrightText: 2017 Intel Corporation
 * SPDX-FileContributor: 2018-2021 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "board.h"
#include "mesh.h"
#include <stdio.h>

void app_main(void)
{
  esp_err_t err;
  ESP_LOGI(TAG, "Initializing...");

  board_init();
#if defined(CONFIG_BLE_MESH_DF_SRV)
  ESP_LOGI(TAG, "DF SRV HAS BEEN INIT");
#else
  ESP_LOGI(TAG, "DF SRV HAS NOT BEEN INIT");
#endif

  err = nvs_flash_init();
  if (err == ESP_ERR_NVS_NO_FREE_PAGES)
  {
    ESP_ERROR_CHECK(nvs_flash_erase());
    err = nvs_flash_init();
  }
  ESP_ERROR_CHECK(err);

  err = bluetooth_init();
  if (err)
  {
    ESP_LOGE(TAG, "esp32_bluetooth_init failed (err %d)", err);
    return;
  }
  nvs_handle_t handle;
  err = nvs_open("config", NVS_READONLY, &handle);
  if (err == ESP_OK)
  {
    err = nvs_get_u16(handle, "unicast_addr", &unicast_addr);
    if (err != ESP_OK)
    {
      // Key not found, keep default 0
    }
    nvs_close(handle);
  }
  ble_mesh_get_dev_uuid(dev_uuid);

  ESP_LOG_BUFFER_HEX(TAG ":bd address: ", dev_uuid + 2, BD_ADDR_LEN);

  // From dev_uuid get formated bd addr (for web page)
  sprintf(bd_addr, "%02X:%02X:%02X:%02X:%02X:%02X", dev_uuid[2], dev_uuid[3],
          dev_uuid[4], dev_uuid[5], dev_uuid[6], dev_uuid[7]);

  /* Initialize the Bluetooth Mesh Subsystem */
  err = ble_mesh_init();
  if (err)
  {
    ESP_LOGE(TAG, "Bluetooth mesh init failed (err %d)", err);
  }
}
