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

#include "mesh/slist.h"

#include "ble_mesh_example_init.h"
#include "board.h"
#include "vendor_patch_model.h"
#include "freertos/FreeRTOS.h"

#define TAG "EXAMPLE"

#define CID_ESP 0x02E5
#define APP_KEY_IDX 0x0000
#define APP_KEY_OCTET 0x12

#define MSG_SEND_TTL 30
#define MSG_TIMEOUT 0

#define MAX_PENDING_ANNOUNCES 3

typedef struct {
  TaskHandle_t  task_handle;   
  TimerHandle_t timer;
  uint16_t      po;
  uint8_t       fwd;
} announce_slot_t;

typedef enum topology_t
{
  LINEAR,
  GRID
} topology_t;

typedef struct
{
  uint16_t address;
  bool reachable;
} address_entry_t;

typedef struct
{
  address_entry_t *entries;
  size_t size;
  size_t capacity;
} address_table_t;

// Reverse du es fw table (j'ai mal au crane help, mais j'ai réussi héhé)
typedef struct __attribute__((packed)) fw_dep_node
{
  struct fw_dep_node *next;
  uint16_t uar_enc;
  uint8_t range_length;
  uint8_t _pad;
} fw_dep_node_t;

typedef struct __attribute__((packed)) fw_entry
{
  struct fw_entry *next;
  uint8_t pad1[0x10 - 0x04];

  uint8_t bw_path_validated;
  uint8_t pad2[0x18 - 0x11];

  uint16_t po_addr;
  uint8_t po_range_length;
  uint8_t pad3;
  fw_dep_node_t *po_dep_head;
  fw_dep_node_t *po_dep_tail;

  uint16_t pt_addr;
  uint8_t pt_range_length;
  uint8_t pad4;
  fw_dep_node_t *pt_dep_head;
  fw_dep_node_t *pt_dep_tail;

  uint8_t forward_number;
} fw_entry_t;

typedef struct
{
  uint8_t bytes[PATH_ANNOUNCE_MAX_LEN];
  uint16_t len;
} path_announce_buf_t;

extern uint8_t dev_uuid[16];
extern char bd_addr[18];
extern uint16_t unicast_addr;

extern char bda_whitelist[15][18];
extern int bda_whitelist_len;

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

void update_whitelist(char remote_bda[18]);

void reset_whitelist(void);

void remove_whitelist(uint16_t index);

int ble_mesh_provision(uint16_t addr);

void bt_mesh_set_seq(uint32_t seq);

void ble_mesh_set_topology(topology_t type);

void send_to_surrounding_nodes();

void disable_df();

void enable_df();

void run_countermeasure_once(uint32_t delay_ms);

#endif /* _MESH_DF_H */
