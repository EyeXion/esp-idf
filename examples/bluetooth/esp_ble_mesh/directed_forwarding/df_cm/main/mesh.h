#ifndef _MESH_DF_H
#define _MESH_DF_H

#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>

#include "esp_bt.h"
#include "esp_log.h"
#include "nvs_flash.h"

#include "mesh/adapter.h"

#include "esp_ble_mesh_common_api.h"
#include "esp_ble_mesh_config_model_api.h"
#include "esp_ble_mesh_defs.h"
#include "esp_ble_mesh_df_model_api.h"
#include "esp_ble_mesh_generic_model_api.h"
#include "esp_ble_mesh_local_data_operation_api.h"
#include "esp_ble_mesh_networking_api.h"
#include "esp_ble_mesh_provisioning_api.h"
#include "net.h"
#include "test.h"
#include "beacon.h"
#include "adv.h"
#include "foundation.h"
#include "mesh/cfg_cli.h"

#include "ble_mesh_example_init.h"
#include "board.h"
#include "freertos/FreeRTOS.h"

#define TAG "EXAMPLE"

#define CID_ESP 0x02E5
#define APP_KEY_IDX 0x0000
#define APP_KEY_OCTET 0x12

#define MSG_SEND_TTL 127
#define MSG_TIMEOUT 0

#define ESP_BLE_MESH_VND_MODEL_ID_CLIENT 0x0000
#define ESP_BLE_MESH_VND_MODEL_ID_SERVER 0x0001

#define ESP_BLE_MESH_VND_MODEL_OP_SEND ESP_BLE_MESH_MODEL_OP_3(0x00, CID_ESP)
#define ESP_BLE_MESH_VND_MODEL_OP_STATUS ESP_BLE_MESH_MODEL_OP_3(0x01, CID_ESP)

typedef struct {
  esp_ble_mesh_uar_t
      path_origin; /*!< Primary element address of the Path Origin */
  esp_ble_mesh_uar_t
      path_target; /*!< Primary element address of the Path Target */

  uint8_t bw_path_validate; /*!< Indicates whether or not the backward path has
                           been validated */

  uint8_t forward_number; /*!< Forwarding number of the Path Origin; If the
                    entry is associated with a fixed path, the value is 0 */

  uint8_t lane_counter; /*!< Number of lanes discovered; if the entry is
                           associated with a fixed path, the value is 1.*/

  esp_ble_mesh_uar_t
      *dep_origin_data;    /*!< List of the primary element addresses of the
                              dependent nodes of the Path Origin */
  uint32_t dep_origin_num; /*!< Number of entries in the Dependent_Origin_List
                              field of the message */
  esp_ble_mesh_uar_t
      *dep_target_data;    /*!< List of the primary element addresses of the
                              dependent nodes of the Path Target */
  uint32_t dep_target_num; /*!< Number of entries in the Dependent_Target_List
                              field of the message */
} fw_table_entry_t;        /*!< Structure of directed forwarding table add and
                                       remove */

typedef struct forwarding_table_t {
  fw_table_entry_t entry;
  struct forwarding_table_t *next;
} forwarding_table_t;

typedef enum topology_t { LINEAR, GRID } topology_t;

typedef struct {
  uint16_t address;
  bool reachable;
} address_entry_t;

typedef struct {
  address_entry_t *entries;
  size_t size;
  size_t capacity;
} address_table_t;

extern uint8_t dev_uuid[16];
extern char bd_addr[18];
extern uint16_t unicast_addr;
extern forwarding_table_t *fw_table;

extern char bda_whitelist[15][18];
extern int bda_whitelist_len;

extern char *onoff_msgs[20];
extern int onoff_msgs_len;

extern address_table_t *table;

#if defined(CONFIG_BLE_MESH_ESP32C6_DEV)
extern int r_esp_ble_ll_set_public_addr(const uint8_t *addr);
#define set_bd_addr(...) r_esp_ble_ll_set_public_addr(__VA_ARGS__)
#else
extern int r_llm_util_set_public_addr(const uint8_t *p_bd_addr);
#define set_bd_addr(...) r_llm_util_set_public_addr(__VA_ARGS__)
#endif

esp_err_t ble_mesh_init(void);

void example_ble_mesh_send_gen_onoff_set(uint8_t by_df, uint16_t unicast,
                                         uint8_t onoff);

void example_ble_send_config_net_key_update(uint8_t by_df,
                                                   uint16_t unicast);

void update_whitelist(char remote_bda[18]);

void reset_whitelist(void);

void remove_whitelist(uint16_t index);

int ble_mesh_provision(uint16_t addr);

void bt_mesh_set_seq(uint32_t seq);

void ble_mesh_set_topology(topology_t type);

void reset_address_table();

void send_to_surrounding_nodes();

void disable_df();

void enable_df();

void auto_test_task(void *arg);

void send_secure_net_beacon();

#endif /* _MESH_DF_H */
