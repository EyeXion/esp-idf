#include "mesh.h"
#include "board.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/types.h>

uint8_t dev_uuid[16] = {0xaa, 0x55};
char bd_addr[18] = "00:00:00:00:00:00";
uint16_t unicast_addr = 0;
static uint8_t net_key[16] = {0xf7, 0xa2, 0xa4, 0x4f, 0x8e, 0x8a, 0x80, 0x29,
                              0x06, 0x4f, 0x17, 0x3d, 0xdc, 0x1e, 0x2b, 0x00};
static uint8_t app_key[16] = {0x63, 0x96, 0x47, 0x71, 0x73, 0x4f, 0xbd, 0x76,
                              0xe3, 0xb4, 0x05, 0x19, 0xd1, 0xd9, 0x4a, 0x48};
static uint8_t tid = 0;

char bda_whitelist[15][18];
int bda_whitelist_len = 0;

// List of addresses reachable by the device (launch test in web view)
int *reachable_addresses = NULL;
int reachable_count = 0;

// Last 20 messages received/sent in the generic onoff model
char *onoff_msgs[20];
int onoff_msgs_len = 0;

// Our forwarding table for the web server, since we cant access the real one
forwarding_table_t *fw_table = NULL;

address_table_t *table;

// New key for net key refresh
const uint8_t new_net_key[16] = {0xef, 0xb2, 0x25, 0x5e, 0x64, 0x22,
                                 0xd3, 0x30, 0x08, 0x8e, 0x09, 0xbb,
                                 0x01, 0x5e, 0xd7, 0x07};

// Configure GEN_ONOFF Client
static esp_ble_mesh_client_t onoff_client;

static esp_ble_mesh_client_t directed_forwarding_client;

static esp_ble_mesh_client_t config_client;

static esp_ble_mesh_cfg_srv_t config_server = {
    /* 3 transmissions with 20ms interval */
    .net_transmit = ESP_BLE_MESH_TRANSMIT(3, 20),
    .relay = ESP_BLE_MESH_RELAY_ENABLED,
    .relay_retransmit = ESP_BLE_MESH_TRANSMIT(3, 20),
    .beacon = ESP_BLE_MESH_BEACON_ENABLED,
#if defined(CONFIG_BLE_MESH_GATT_PROXY_SERVER)
    .gatt_proxy = ESP_BLE_MESH_GATT_PROXY_ENABLED,
#else
    .gatt_proxy = ESP_BLE_MESH_GATT_PROXY_NOT_SUPPORTED,
#endif
#if defined(CONFIG_BLE_MESH_FRIEND)
    .friend_state = ESP_BLE_MESH_FRIEND_ENABLED,
#else
    .friend_state = ESP_BLE_MESH_FRIEND_NOT_SUPPORTED,
#endif
    .default_ttl = 127,
};

#if CONFIG_BLE_MESH_DF_SRV
static esp_ble_mesh_df_srv_t directed_forwarding_server = {
    .directed_net_transmit = ESP_BLE_MESH_TRANSMIT(2, 100),
    .directed_relay_retransmit = ESP_BLE_MESH_TRANSMIT(3, 100),
    .default_rssi_threshold = (-89),
    .rssi_margin = 1,
    .directed_node_paths = 20,
    .directed_relay_paths = 20,
#if defined(CONFIG_BLE_MESH_GATT_PROXY_SERVER)
    .directed_proxy_paths = 20,
#else
    .directed_proxy_paths = 0,
#endif
#if defined(CONFIG_BLE_MESH_FRIEND)
    .directed_friend_paths = 20,
#else
    .directed_friend_paths = 0,
#endif
    .path_monitor_interval = 120,
    .path_disc_retry_interval = 10,
    .path_disc_interval = ESP_BLE_MESH_PATH_DISC_INTERVAL_5_SEC,
    .lane_disc_guard_interval = ESP_BLE_MESH_LANE_DISC_GUARD_INTERVAL_2_SEC,
    .directed_ctl_net_transmit = ESP_BLE_MESH_TRANSMIT(2, 100),
    .directed_ctl_relay_retransmit = ESP_BLE_MESH_TRANSMIT(3, 100),
};
#endif

ESP_BLE_MESH_MODEL_PUB_DEFINE(onoff_pub_0, 2 + 3, ROLE_NODE);
static esp_ble_mesh_gen_onoff_srv_t onoff_server_0 = {
    .rsp_ctrl =
        {
            .get_auto_rsp = ESP_BLE_MESH_SERVER_AUTO_RSP,
            .set_auto_rsp = ESP_BLE_MESH_SERVER_AUTO_RSP,
        },
};

static esp_ble_mesh_model_t root_models[] = {
    ESP_BLE_MESH_MODEL_CFG_SRV(&config_server),
    ESP_BLE_MESH_MODEL_CFG_CLI(&config_client),
#if CONFIG_BLE_MESH_DF_SRV
    ESP_BLE_MESH_MODEL_DF_SRV(&directed_forwarding_server),
    ESP_BLE_MESH_MODEL_DF_CLI(&directed_forwarding_client),
#endif
    ESP_BLE_MESH_MODEL_GEN_ONOFF_SRV(&onoff_pub_0, &onoff_server_0),
    ESP_BLE_MESH_MODEL_GEN_ONOFF_CLI(NULL, &onoff_client),
};

static esp_ble_mesh_model_op_t vnd_op[] = {
    ESP_BLE_MESH_MODEL_OP(ESP_BLE_MESH_VND_MODEL_OP_SEND, 2),
    ESP_BLE_MESH_MODEL_OP_END,
};

static esp_ble_mesh_model_t vnd_models[] = {
    ESP_BLE_MESH_VENDOR_MODEL(CID_ESP, ESP_BLE_MESH_VND_MODEL_ID_SERVER, vnd_op,
                              NULL, NULL),
};

static esp_ble_mesh_elem_t elements[] = {
    ESP_BLE_MESH_ELEMENT(0, root_models, vnd_models),
};

static esp_ble_mesh_comp_t composition = {
    .cid = CID_ESP,
    .element_count = ARRAY_SIZE(elements),
    .elements = elements,
};

/* Disable OOB security for SILabs Android app */
static esp_ble_mesh_prov_t provision = {
    .uuid = dev_uuid,
#if 0
    .output_size = 4,
    .output_actions = ESP_BLE_MESH_DISPLAY_NUMBER,
    .input_size = 4,
    .input_actions = ESP_BLE_MESH_PUSH,
#else
    .output_size = 0,
    .output_actions = 0,
#endif
};

// Reachable addresses test functions

// Function to initialize the address table
void init_addr_table() {
  table->size = 0;
  table->capacity = 4;
  table->entries = malloc(table->capacity * sizeof(address_entry_t));
}

// Function to resize the address table if it's full
void resize_addr_table() {
  table->capacity *= 2;
  table->entries =
      realloc(table->entries, table->capacity * sizeof(address_entry_t));
}

// Function to add a new address or update its reachable status
void update_address_table(uint16_t address, bool reachable) {
  // Check if the address already exists
  for (int i = 0; i < table->size; i++) {
    if (table->entries[i].address == address) {
      // Update the reachable field
      table->entries[i].reachable = reachable;
      return;
    }
  }

  // If the address is not found, add a new entry
  if (table->size == table->capacity) {
    resize_addr_table();
  }

  table->entries[table->size].address = address;
  table->entries[table->size].reachable = reachable;
  table->size++;
}

// Function to list all reachable addresses
void list_reachable_addresses() {
  for (int i = 0; i < table->size; i++) {
    if (table->entries[i].reachable) {
      ESP_LOGI(TAG, "0x%04X\n", table->entries[i].address);
    }
  }
}

void reset_address_table() {
  free(table->entries);
  table->entries = NULL;
  table->size = 0;
  table->capacity = 0;
  init_addr_table();
}

// Forwarding table list functions

static void push_fw_entry(esp_ble_mesh_df_server_table_change_t entry) {
  forwarding_table_t *new_entry =
      (forwarding_table_t *)malloc(sizeof(forwarding_table_t));

  memcpy(&new_entry->entry, &entry, sizeof(fw_table_entry_t));
  new_entry->entry.path_origin =
      entry.df_table_info.df_table_entry_add_remove.path_origin;
  new_entry->entry.path_target =
      entry.df_table_info.df_table_entry_add_remove.path_target;
  new_entry->entry.bw_path_validate =
      entry.df_table_info.df_table_entry_add_remove.bw_path_validate;
  new_entry->entry.forward_number =
      entry.df_table_info.df_table_entry_add_remove.forward_number;
  new_entry->entry.lane_counter =
      entry.df_table_info.df_table_entry_add_remove.lane_counter;
  new_entry->entry.dep_origin_num =
      entry.df_table_info.df_table_entry_add_remove.dep_origin_num;
  new_entry->entry.dep_target_num =
      entry.df_table_info.df_table_entry_add_remove.dep_target_num;

  // adding depedent nodes
  ESP_LOGE(TAG, "DEP ORIGIN NUM : %lu DEP TARGET NUM : %lu",
           new_entry->entry.dep_origin_num, new_entry->entry.dep_target_num);
  new_entry->entry.dep_origin_data = (esp_ble_mesh_uar_t *)malloc(
      new_entry->entry.dep_origin_num * sizeof(esp_ble_mesh_uar_t));
  for (int i = 0; i < new_entry->entry.dep_origin_num; i++) {
    new_entry->entry.dep_origin_data[i] =
        entry.df_table_info.df_table_entry_add_remove.dep_origin_data[i];
  }

  new_entry->entry.dep_target_data = (esp_ble_mesh_uar_t *)malloc(
      new_entry->entry.dep_target_num * sizeof(esp_ble_mesh_uar_t));
  for (int i = 0; i < new_entry->entry.dep_target_num; i++) {
    ESP_LOGE(TAG, "Adding Dependent Target");
    new_entry->entry.dep_target_data[i] =
        entry.df_table_info.df_table_entry_add_remove.dep_target_data[i];
  }

  new_entry->next = NULL;

  if (fw_table == NULL) {
    fw_table = new_entry;
  } else {
    forwarding_table_t *head = fw_table;
    while (head->next != NULL) {
      head = head->next;
    }
    head->next = new_entry;
  }
}

// doesnt return anything specific, we never need the values removed
static int pop_fw_entry() {
  forwarding_table_t *next_entry = NULL;

  if (fw_table == NULL) {
    return -1;
  }

  next_entry = fw_table->next;
  free(fw_table);
  fw_table = next_entry;

  return 0;
}

// remove the entry
static int remove_fw_table_entry(uint8_t forward_number,
                                 esp_ble_mesh_uar_t path_origin) {
  forwarding_table_t *current;
  forwarding_table_t *temp_entry = NULL;

  if (fw_table == NULL) {
    return -1;
  }
  current = fw_table;

  if (fw_table->entry.forward_number == forward_number &&
      fw_table->entry.path_origin.range_start == path_origin.range_start) {
    pop_fw_entry();
    return 0;
  }

  while (current->next != NULL) {
    if (current->next->entry.forward_number == forward_number &&
        current->next->entry.path_origin.range_start ==
            path_origin.range_start) {
      break;
    }
    current = current->next;
  }

  if (current->next == NULL) {
    return -1;
  }

  temp_entry = current->next;
  current->next = temp_entry->next;
  free(temp_entry);

  return 0;
}

void update_whitelist(char remote_bda[18]) {
  struct bt_mesh_white_list wl;
  wl.add_remove = BLE_MESH_WHITELIST_ADD;
  wl.addr_type = BLE_MESH_ADDR_PUBLIC;
  wl.update_wl_comp_cb = NULL;

  // convert AA:BB:CC:DD:EE:FF format to uint_8 list
  uint8_t addr[6];
  sscanf(remote_bda, "%hhx:%hhx:%hhx:%hhx:%hhx:%hhx", &addr[0], &addr[1],
         &addr[2], &addr[3], &addr[4], &addr[5]);

  bt_mesh_test_stop_scanning();
  memcpy(wl.remote_bda, addr, 6);
  bt_mesh_test_update_white_list(&wl);
  if (bda_whitelist_len < 15) {
    memcpy(bda_whitelist[bda_whitelist_len], remote_bda, 18);
    bda_whitelist_len += 1;
  }
  bt_mesh_test_start_scanning(true);
}

void update_whitelist_int(uint8_t remote_bda[6]) {
  struct bt_mesh_white_list wl;
  wl.add_remove = BLE_MESH_WHITELIST_ADD;
  wl.addr_type = BLE_MESH_ADDR_PUBLIC;
  wl.update_wl_comp_cb = NULL;

  bt_mesh_test_stop_scanning();
  memcpy(wl.remote_bda, remote_bda, 6);
  bt_mesh_test_update_white_list(&wl);
  if (bda_whitelist_len < 15) {
    snprintf(bda_whitelist[bda_whitelist_len], 18,
             "%02X:%02X:%02X:%02X:%02X:%02X", remote_bda[0], remote_bda[1],
             remote_bda[2], remote_bda[3], remote_bda[4], remote_bda[5]);
    bda_whitelist_len += 1;
  }
  bt_mesh_test_start_scanning(true);
}

void reset_whitelist(void) {
  struct bt_mesh_white_list wl;
  wl.add_remove = BLE_MESH_WHITELIST_REMOVE;
  wl.addr_type = BLE_MESH_ADDR_PUBLIC;
  wl.update_wl_comp_cb = NULL;
  uint8_t addr[6];

  bt_mesh_test_stop_scanning();
  for (int i = 0; i < bda_whitelist_len; i++) {
    sscanf(bda_whitelist[i], "%hhx:%hhx:%hhx:%hhx:%hhx:%hhx", &addr[0],
           &addr[1], &addr[2], &addr[3], &addr[4], &addr[5]);
    memcpy(wl.remote_bda, addr, 6);
    bt_mesh_test_update_white_list(&wl);
  }

  bda_whitelist_len = 0;
  bt_mesh_test_start_scanning(false);
}

void remove_whitelist(uint16_t index) {
  struct bt_mesh_white_list wl;
  wl.add_remove = BLE_MESH_WHITELIST_REMOVE;
  wl.addr_type = BLE_MESH_ADDR_PUBLIC;
  wl.update_wl_comp_cb = NULL;
  uint8_t addr[6];

  bt_mesh_test_stop_scanning();
  if (index < bda_whitelist_len) {
    sscanf(bda_whitelist[index], "%hhx:%hhx:%hhx:%hhx:%hhx:%hhx", &addr[0],
           &addr[1], &addr[2], &addr[3], &addr[4], &addr[5]);
    memcpy(wl.remote_bda, addr, 6);
    bt_mesh_test_update_white_list(&wl);
    if (index < 14) {
      memmove(&bda_whitelist[index], &bda_whitelist[index + 1],
              (bda_whitelist_len - index - 1) * sizeof(bda_whitelist[0]));
    }

    bda_whitelist_len--;
  }
  if (bda_whitelist_len == 0) {
    bt_mesh_test_start_scanning(false);
  } else {
    bt_mesh_test_start_scanning(true);
  }
}

static esp_err_t
example_ble_mesh_set_msg_common(esp_ble_mesh_client_common_param_t *common,
                                uint16_t unicast, esp_ble_mesh_model_t *model,
                                uint32_t opcode) {
  if (!common || !unicast || !model) {
    return ESP_ERR_INVALID_ARG;
  }

  common->opcode = opcode;
  common->model = model;
  common->ctx.net_idx = 0;
  common->ctx.app_idx = 0;
  common->ctx.addr = unicast;
  common->ctx.send_ttl = MSG_SEND_TTL;
  common->msg_timeout = MSG_TIMEOUT;

  return ESP_OK;
}

static esp_err_t example_ble_mesh_set_msg_common_bis(
    bt_mesh_client_common_param_t *common, uint16_t unicast,
    esp_ble_mesh_model_t *model, uint32_t opcode) {
  if (!common || !unicast || !model) {
    return ESP_ERR_INVALID_ARG;
  }

  common->opcode = opcode;
  common->model = (struct bt_mesh_model *)model;
  common->ctx.net_idx = 0;
  common->ctx.app_idx = 0;
  common->ctx.addr = unicast;
  common->ctx.send_ttl = MSG_SEND_TTL;
  common->msg_timeout = MSG_TIMEOUT;

  return ESP_OK;
}

static void prov_complete(uint16_t net_idx, uint16_t addr, uint8_t flags,
                          uint32_t iv_index) {
  ESP_LOGI(TAG, "net_idx: 0x%04x, addr: 0x%04x", net_idx, addr);
  ESP_LOGI(TAG, "flags: 0x%02x, iv_index: 0x%08" PRIx32, flags, iv_index);
  // esp_ble_mesh_node_add_local_app_key(app_key, net_idx, APP_KEY_IDX);

  // Save the unicast addr for web page
  unicast_addr = addr;
}

static void example_change_led_state(esp_ble_mesh_model_t *model,
                                     esp_ble_mesh_msg_ctx_t *ctx,
                                     uint8_t onoff) {
  uint16_t primary_addr = esp_ble_mesh_get_primary_element_address();
  uint8_t elem_count = esp_ble_mesh_get_element_count();
  uint8_t i;

  if (onoff_msgs_len >= 20) {
    onoff_msgs_len = 0;
  }

  if (onoff_msgs[onoff_msgs_len] == NULL) {
    onoff_msgs[onoff_msgs_len] = (char *)malloc(20);
  }

  if (ctx->recv_cred == ESP_BLE_MESH_DIRECTED_CRED) {
    snprintf(onoff_msgs[onoff_msgs_len], 20, "DF 0x%04X -> 0x%04X", ctx->addr,
             ctx->recv_dst);

  } else {
    snprintf(onoff_msgs[onoff_msgs_len], 20, "MF 0x%04X -> 0x%04X", ctx->addr,
             ctx->recv_dst);
  }

  onoff_msgs_len++;

  if (ESP_BLE_MESH_ADDR_IS_UNICAST(ctx->recv_dst)) {
    for (i = 0; i < elem_count; i++) {
      if (ctx->recv_dst == (primary_addr + i)) {
        if (ctx->recv_op == ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_SET ||
            ctx->recv_op == ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_SET_UNACK) {
          if (ctx->recv_cred == ESP_BLE_MESH_DIRECTED_CRED) {
            // Receive a message send by directed forwarding.
            ESP_LOGI(TAG, "RECEIVED DIRECTED FORWARDING MESSAGE");
            set_color(GREEN);
          } else {
            // Receive a message send by flooding.
            ESP_LOGI(TAG, "RECEIVED MANAGED FLOODING MESSAGE");
          }
        }
      }
    }
  } else if (ESP_BLE_MESH_ADDR_IS_GROUP(ctx->recv_dst)) {
    if (esp_ble_mesh_is_model_subscribed_to_group(model, ctx->recv_dst)) {
      if (ctx->recv_op == ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_SET) {
        if (ctx->recv_cred == ESP_BLE_MESH_DIRECTED_CRED) {
          /* Receive a message send by directed forwarding. */
          ESP_LOGI(TAG, "RECEIVED DIRECTED FORWARDING MESSAGE");
        } else {
          /* Receive a message send by flooding. */
          ESP_LOGI(TAG, "RECEIVED MANAGED FLOODING MESSAGE");
        }
      }
    }
  } else if (ctx->recv_dst == 0xFFFF && ctx->addr != unicast_addr) {
    blink(BLUE);
    if (ctx->recv_op == ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_SET) {
      if (ctx->recv_cred == ESP_BLE_MESH_DIRECTED_CRED) {
        /* Receive a message send by directed forwarding. */
        ESP_LOGI(TAG, "RECEIVED DIRECTED FORWARDING MESSAGE");
      } else {
        /* Receive a message send by flooding. */
        ESP_LOGI(TAG, "RECEIVED MANAGED FLOODING MESSAGE");
      }
    }
  }
}

void example_ble_mesh_send_directed_forwarding_srv_control_set_enable(
    void *arg) {
  esp_ble_mesh_df_client_set_t set = {0};
  esp_ble_mesh_client_common_param_t param = {0};
  esp_err_t err = ESP_OK;

  example_ble_mesh_set_msg_common(&param, unicast_addr,
                                  directed_forwarding_client.model,
                                  ESP_BLE_MESH_MODEL_OP_DIRECTED_CONTROL_SET);

  set.directed_control_set.net_idx = 0;
  set.directed_control_set.directed_forwarding =
      ESP_BLE_MESH_DIRECTED_FORWARDING_ENABLED;
  set.directed_control_set.directed_relay = ESP_BLE_MESH_DIRECTED_RELAY_ENABLED;
  set.directed_control_set.directed_proxy = ESP_BLE_MESH_DIRECTED_PROXY_IGNORE;
  set.directed_control_set.directed_proxy_use_default =
      ESP_BLE_MESH_DIRECTED_PROXY_USE_DEFAULT_IGNORE;
  set.directed_control_set.directed_friend =
      ESP_BLE_MESH_DIRECTED_FRIEND_IGNORE;

  param.ctx.send_ttl = 0;
  reset_whitelist();

  err = esp_ble_mesh_df_client_set_state(&param, &set);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Failed to send Directed Forwarding Control Set");
  }
  vTaskDelay(1000 / portTICK_PERIOD_MS);

  // create path to 7e01 (whad) address for path solicitation attack test
  // example_ble_mesh_send_gen_onoff_set(true, 0x7f01, 0);
  // vTaskDelay(1000 / portTICK_PERIOD_MS);
  ble_mesh_set_topology(GRID);

  vTaskDelete(NULL);

  return;
}

void example_ble_mesh_send_directed_forwarding_srv_control_set_disable(
    void *arg) {
  esp_ble_mesh_df_client_set_t set = {0};
  esp_ble_mesh_client_common_param_t param = {0};
  esp_err_t err = ESP_OK;

  example_ble_mesh_set_msg_common(&param, unicast_addr,
                                  directed_forwarding_client.model,
                                  ESP_BLE_MESH_MODEL_OP_DIRECTED_CONTROL_SET);

  set.directed_control_set.net_idx = 0;
  set.directed_control_set.directed_forwarding =
      ESP_BLE_MESH_DIRECTED_FORWARDING_DISABLED;
  set.directed_control_set.directed_relay =
      ESP_BLE_MESH_DIRECTED_RELAY_DISABLED;
  set.directed_control_set.directed_proxy = ESP_BLE_MESH_DIRECTED_PROXY_IGNORE;
  set.directed_control_set.directed_proxy_use_default =
      ESP_BLE_MESH_DIRECTED_PROXY_USE_DEFAULT_IGNORE;
  set.directed_control_set.directed_friend =
      ESP_BLE_MESH_DIRECTED_FRIEND_IGNORE;

  param.ctx.send_ttl = 0;
  reset_whitelist();

  err = esp_ble_mesh_df_client_set_state(&param, &set);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Failed to send Directed Forwarding Control Set");
  }
  vTaskDelay(1000 / portTICK_PERIOD_MS);
  ble_mesh_set_topology(GRID);

  vTaskDelete(NULL);
  return;
}

static void
example_handle_gen_onoff_msg(esp_ble_mesh_model_t *model,
                             esp_ble_mesh_msg_ctx_t *ctx,
                             esp_ble_mesh_server_recv_gen_onoff_set_t *set) {
  esp_ble_mesh_gen_onoff_srv_t *srv =
      (esp_ble_mesh_gen_onoff_srv_t *)model->user_data;

  switch (ctx->recv_op) {
  case ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_GET:
    esp_ble_mesh_server_model_send_msg(
        model, ctx, ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_STATUS,
        sizeof(srv->state.onoff), &srv->state.onoff);
    break;
  case ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_SET:
  case ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_SET_UNACK:
    if (set->op_en == false) {
      srv->state.onoff = set->onoff;
    } else {
      /* TODO: Delay and state transition */
      srv->state.onoff = set->onoff;
    }
    if (ctx->recv_op == ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_SET) {
      esp_ble_mesh_server_model_send_msg(
          model, ctx, ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_STATUS,
          sizeof(srv->state.onoff), &srv->state.onoff);
    }
    esp_ble_mesh_model_publish(model, ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_STATUS,
                               sizeof(srv->state.onoff), &srv->state.onoff,
                               ROLE_NODE);
    example_change_led_state(model, ctx, srv->state.onoff);

    break;
  default:
    break;
  }
}

static void
example_ble_mesh_config_client_cb(esp_ble_mesh_cfg_client_cb_event_t event,
                                  esp_ble_mesh_cfg_client_cb_param_t *param) {
  uint32_t opcode;

  opcode = param->params->opcode;

  ESP_LOGI(TAG,
           "%s, error_code = 0x%02x, event = 0x%02x, addr: 0x%04x, opcode: "
           "0x%04" PRIx32,
           __func__, param->error_code, event, param->params->ctx.addr, opcode);

  if (param->error_code) {
    ESP_LOGE(TAG, "Send config client message failed, opcode 0x%04" PRIx32,
             opcode);
    return;
  }

  switch (event) {
  case ESP_BLE_MESH_CFG_CLIENT_PUBLISH_EVT:
    switch (opcode) {
    case ESP_BLE_MESH_MODEL_OP_NET_KEY_STATUS:
      ESP_LOGI(TAG, "NET KEY STATUS RECEIVED");
      break;
    case ESP_BLE_MESH_MODEL_OP_APP_KEY_STATUS:
      break;
    default:
      break;
    }
    break;
  default:
    ESP_LOGE(TAG, "Not a config client status message event");
    break;
  }
}

void example_ble_send_config_net_key_update(uint8_t by_df, uint16_t unicast) {

  // If unicast address is 0, key_refresh for all nodew betwwen 0x01 0x19
  // (except us)
  if (unicast == 0) {
    for (int addr = 1; addr < 0x1A; addr++) {
      if (addr != unicast_addr) {
        example_ble_send_config_net_key_update(by_df, addr);
        vTaskDelay(5000 / portTICK_PERIOD_MS);
      }
    }
  } else {


    set_number_displayed(unicast);
    bt_mesh_client_common_param_t param = {0};
    example_ble_mesh_set_msg_common_bis(&param, unicast, config_client.model,
                                        OP_NET_KEY_UPDATE);

    if (by_df) {
      param.ctx.send_tag |= ESP_BLE_MESH_TAG_USE_DIRECTED;
      // update_address_table(unicast, 0);
    }

    bt_mesh_cfg_net_key_update(&param, 0, new_net_key);
  }
}

static void
example_ble_mesh_provisioning_cb(esp_ble_mesh_prov_cb_event_t event,
                                 esp_ble_mesh_prov_cb_param_t *param) {
  switch (event) {
  case ESP_BLE_MESH_PROV_REGISTER_COMP_EVT:
    ESP_LOGI(TAG, "ESP_BLE_MESH_PROV_REGISTER_COMP_EVT, err_code %d",
             param->prov_register_comp.err_code);
    break;
  case ESP_BLE_MESH_NODE_PROV_ENABLE_COMP_EVT:
    ESP_LOGI(TAG, "ESP_BLE_MESH_NODE_PROV_ENABLE_COMP_EVT, err_code %d",
             param->node_prov_enable_comp.err_code);
    break;
  case ESP_BLE_MESH_NODE_PROV_LINK_OPEN_EVT:
    ESP_LOGI(TAG, "ESP_BLE_MESH_NODE_PROV_LINK_OPEN_EVT, bearer %s",
             param->node_prov_link_open.bearer == ESP_BLE_MESH_PROV_ADV
                 ? "PB-ADV"
                 : "PB-GATT");
    break;
  case ESP_BLE_MESH_NODE_PROV_LINK_CLOSE_EVT:
    ESP_LOGI(TAG, "ESP_BLE_MESH_NODE_PROV_LINK_CLOSE_EVT, bearer %s",
             param->node_prov_link_close.bearer == ESP_BLE_MESH_PROV_ADV
                 ? "PB-ADV"
                 : "PB-GATT");
    break;
  case ESP_BLE_MESH_NODE_PROV_COMPLETE_EVT:
    ESP_LOGI(TAG, "ESP_BLE_MESH_NODE_PROV_COMPLETE_EVT");
    prov_complete(
        param->node_prov_complete.net_idx, param->node_prov_complete.addr,
        param->node_prov_complete.flags, param->node_prov_complete.iv_index);
    break;
  case ESP_BLE_MESH_NODE_PROV_RESET_EVT:
    ESP_LOGI(TAG, "ESP_BLE_MESH_NODE_PROV_RESET_EVT");
    break;
  case ESP_BLE_MESH_NODE_SET_UNPROV_DEV_NAME_COMP_EVT:
    ESP_LOGI(TAG, "ESP_BLE_MESH_NODE_SET_UNPROV_DEV_NAME_COMP_EVT, err_code %d",
             param->node_set_unprov_dev_name_comp.err_code);
    break;
  case ESP_BLE_MESH_NODE_ADD_LOCAL_APP_KEY_COMP_EVT: {
    ESP_LOGI(TAG,
             "ESP_BLE_MESH_PROVISIONER_ADD_LOCAL_APP_KEY_COMP_EVT, err_code %d",
             param->node_add_app_key_comp.err_code);
    if (param->node_add_app_key_comp.err_code == ESP_OK) {
      esp_err_t err = 0;
      uint8_t app_idx = param->node_add_app_key_comp.app_idx;
      if (app_idx == APP_KEY_IDX) {
        err = esp_ble_mesh_node_bind_app_key_to_local_model(
            esp_ble_mesh_get_primary_element_address(), ESP_BLE_MESH_CID_NVAL,
            ESP_BLE_MESH_MODEL_ID_GEN_ONOFF_SRV, APP_KEY_IDX);
        if (err != ESP_OK) {
          ESP_LOGE(TAG, "Provisioner bind local model appkey failed %d", err);
          return;
        }
        err = esp_ble_mesh_node_bind_app_key_to_local_model(
            esp_ble_mesh_get_primary_element_address(), CID_ESP,
            ESP_BLE_MESH_VND_MODEL_ID_SERVER, APP_KEY_IDX);
        if (err != ESP_OK) {
          ESP_LOGE(TAG, "Provisioner bind local model appkey failed %d", err);
          return;
        }
      }
    }
    break;
  }

  default:
    break;
  }
}

static void example_ble_mesh_generic_client_cb(
    esp_ble_mesh_generic_client_cb_event_t event,
    esp_ble_mesh_generic_client_cb_param_t *param) {
  ESP_LOGI(TAG,
           "Generic client, event %u, error code %d, opcode is 0x%04" PRIx32,
           event, param->error_code, param->params->opcode);

  switch (event) {
  case ESP_BLE_MESH_GENERIC_CLIENT_GET_STATE_EVT:
    ESP_LOGI(TAG, "ESP_BLE_MESH_GENERIC_CLIENT_GET_STATE_EVT");
    if (param->params->opcode == ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_GET) {
      ESP_LOGI(TAG, "ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_GET, onoff %d",
               param->status_cb.onoff_status.present_onoff);
    }
    break;
  case ESP_BLE_MESH_GENERIC_CLIENT_SET_STATE_EVT:
    ESP_LOGI(TAG, "ESP_BLE_MESH_GENERIC_CLIENT_SET_STATE_EVT");
    if (param->params->opcode == ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_SET) {
      ESP_LOGI(TAG, "ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_SET, onoff %d",
               param->status_cb.onoff_status.present_onoff);
      uint16_t src_addr = param->params->ctx.addr;
      ESP_LOGW(TAG, "NODE 0x%x IS REACHABLE", src_addr);
      update_address_table(src_addr, true);
    }
    break;
  case ESP_BLE_MESH_GENERIC_CLIENT_PUBLISH_EVT:
    ESP_LOGI(TAG, "ESP_BLE_MESH_GENERIC_CLIENT_PUBLISH_EVT");
    break;
  case ESP_BLE_MESH_GENERIC_CLIENT_TIMEOUT_EVT:
    ESP_LOGI(TAG, "ESP_BLE_MESH_GENERIC_CLIENT_TIMEOUT_EVT");
    break;
  default:
    break;
  }
}

static void example_ble_mesh_generic_server_cb(
    esp_ble_mesh_generic_server_cb_event_t event,
    esp_ble_mesh_generic_server_cb_param_t *param) {
  esp_ble_mesh_gen_onoff_srv_t *srv;
  ESP_LOGI(TAG,
           "event server 0x%02x, opcode 0x%04" PRIx32
           ", src 0x%04x, dst 0x%04x",
           event, param->ctx.recv_op, param->ctx.addr, param->ctx.recv_dst);

  switch (event) {
  case ESP_BLE_MESH_GENERIC_SERVER_STATE_CHANGE_EVT:
    ESP_LOGI(TAG, "ESP_BLE_MESH_GENERIC_SERVER_STATE_CHANGE_EVT");
    if (param->ctx.recv_op == ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_SET ||
        param->ctx.recv_op == ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_SET_UNACK) {
      ESP_LOGI(TAG, "onoff 0x%02x", param->value.state_change.onoff_set.onoff);
      example_handle_gen_onoff_msg(param->model, &param->ctx,
                                   &param->value.set.onoff);

      example_change_led_state(param->model, &param->ctx,
                               param->value.state_change.onoff_set.onoff);
    }

    break;
  case ESP_BLE_MESH_GENERIC_SERVER_RECV_GET_MSG_EVT:
    ESP_LOGI(TAG, "ESP_BLE_MESH_GENERIC_SERVER_RECV_GET_MSG_EVT");
    if (param->ctx.recv_op == ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_GET) {
      srv = (esp_ble_mesh_gen_onoff_srv_t *)param->model->user_data;
      ESP_LOGI(TAG, "onoff 0x%02x", srv->state.onoff);
      example_handle_gen_onoff_msg(param->model, &param->ctx, NULL);
    }
    break;
  case ESP_BLE_MESH_GENERIC_SERVER_RECV_SET_MSG_EVT:
    ESP_LOGI(TAG, "ESP_BLE_MESH_GENERIC_SERVER_RECV_SET_MSG_EVT");
    if (param->ctx.recv_op == ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_SET ||
        param->ctx.recv_op == ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_SET_UNACK) {
      ESP_LOGI(TAG, "onoff 0x%02x, tid 0x%02x", param->value.set.onoff.onoff,
               param->value.set.onoff.tid);
      if (param->value.set.onoff.op_en) {
        ESP_LOGI(TAG, "trans_time 0x%02x, delay 0x%02x",
                 param->value.set.onoff.trans_time,
                 param->value.set.onoff.delay);
      }
      example_handle_gen_onoff_msg(param->model, &param->ctx,
                                   &param->value.set.onoff);
    }
    break;
  default:
    ESP_LOGE(TAG, "Unknown Generic Server event 0x%02x", event);
    break;
  }
}

static void
example_ble_mesh_config_server_cb(esp_ble_mesh_cfg_server_cb_event_t event,
                                  esp_ble_mesh_cfg_server_cb_param_t *param) {
  if (event == ESP_BLE_MESH_CFG_SERVER_STATE_CHANGE_EVT) {
    switch (param->ctx.recv_op) {
    case ESP_BLE_MESH_MODEL_OP_APP_KEY_ADD:
      ESP_LOGI(TAG, "ESP_BLE_MESH_MODEL_OP_APP_KEY_ADD");
      ESP_LOGI(TAG, "net_idx 0x%04x, app_idx 0x%04x",
               param->value.state_change.appkey_add.net_idx,
               param->value.state_change.appkey_add.app_idx);
      ESP_LOG_BUFFER_HEX("AppKey", param->value.state_change.appkey_add.app_key,
                         16);
      break;
    case ESP_BLE_MESH_MODEL_OP_MODEL_APP_BIND:
      ESP_LOGI(TAG, "ESP_BLE_MESH_MODEL_OP_MODEL_APP_BIND");
      ESP_LOGI(TAG,
               "elem_addr 0x%04x, app_idx 0x%04x, cid 0x%04x, mod_id 0x%04x",
               param->value.state_change.mod_app_bind.element_addr,
               param->value.state_change.mod_app_bind.app_idx,
               param->value.state_change.mod_app_bind.company_id,
               param->value.state_change.mod_app_bind.model_id);
      break;
    case ESP_BLE_MESH_MODEL_OP_MODEL_SUB_ADD:
      ESP_LOGI(TAG, "ESP_BLE_MESH_MODEL_OP_MODEL_SUB_ADD");
      ESP_LOGI(TAG,
               "elem_addr 0x%04x, sub_addr 0x%04x, cid 0x%04x, mod_id 0x%04x",
               param->value.state_change.mod_sub_add.element_addr,
               param->value.state_change.mod_sub_add.sub_addr,
               param->value.state_change.mod_sub_add.company_id,
               param->value.state_change.mod_sub_add.model_id);
      break;
    default:
      break;
    }
  }
}

static void example_ble_mesh_directed_forwarding_server_cb(
    esp_ble_mesh_df_server_cb_event_t event,
    esp_ble_mesh_df_server_cb_param_t *param) {
  esp_ble_mesh_df_server_table_change_t change;
  esp_ble_mesh_uar_t path_origin;
  esp_ble_mesh_uar_t path_target;
  memset(&change, 0, sizeof(esp_ble_mesh_df_server_table_change_t));

  if (event == ESP_BLE_MESH_DF_SERVER_TABLE_CHANGE_EVT) {
    memcpy(&change, &param->value.table_change,
           sizeof(esp_ble_mesh_df_server_table_change_t));

    switch (change.action) {
    case ESP_BLE_MESH_DF_TABLE_ADD: {
      memcpy(&path_origin,
             &change.df_table_info.df_table_entry_add_remove.path_origin,
             sizeof(path_origin));
      memcpy(&path_target,
             &change.df_table_info.df_table_entry_add_remove.path_target,
             sizeof(path_target));
      ESP_LOGI(TAG, "Established a path from 0x%04x to 0x%04x",
               path_origin.range_start, path_target.range_start);

      push_fw_entry(change);
      if (path_target.range_start == unicast_addr) {
        blink(YELLOW);
      } else {
        blink(PINK);
      }

    } break;
    case ESP_BLE_MESH_DF_TABLE_REMOVE: {
      memcpy(&path_origin,
             &change.df_table_info.df_table_entry_add_remove.path_origin,
             sizeof(path_origin));
      memcpy(&path_target,
             &change.df_table_info.df_table_entry_add_remove.path_target,
             sizeof(path_target));
      ESP_LOGI(TAG, "Remove a path from 0x%04x to 0x%04x",
               path_origin.range_start, path_target.range_start);

      remove_fw_table_entry(
          change.df_table_info.df_table_entry_add_remove.forward_number,
          path_origin);

    } break;
    default:
      ESP_LOGW(TAG, "Unknown action in DF CB %d", change.action);
    }
  }

  return;
}

void example_ble_mesh_send_gen_onoff_set(uint8_t by_df, uint16_t unicast,
                                         uint8_t onoff) {
  esp_ble_mesh_generic_client_set_state_t set = {0};
  esp_ble_mesh_client_common_param_t common = {0};
  esp_err_t err = ESP_OK;

  example_ble_mesh_set_msg_common(&common, unicast, onoff_client.model,
                                  ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_SET);

  if (by_df) {
    common.ctx.send_tag |= ESP_BLE_MESH_TAG_USE_DIRECTED;
    if (unicast != 0xFFFF) {
      update_address_table(unicast, 0);
    }
  }

  ESP_LOGI(TAG, "Will send a message to node(0x%04x) with %s", unicast,
           by_df ? "DF" : "Flooding");

  set.onoff_set.op_en = false;
  set.onoff_set.onoff = onoff;
  set.onoff_set.tid = tid;
  tid = (tid + 1) % 256;

  // If we test for reachability, we send the message 4 times to be sure we
  // dont face RF problems ...
  int iterations = 1;
  if (by_df && unicast != 0xFFFF) {
    iterations = 1;
  }

  for (int i = 0; i < iterations; i++) {
    err = esp_ble_mesh_generic_client_set_state(&common, &set);
    if (err) {
      ESP_LOGE(TAG, "Send Generic OnOff Set failed");
      return;
    }
    if (i != iterations - 1) {
      vTaskDelay(500 / portTICK_PERIOD_MS);
    }
  }
}

void send_to_surrounding_nodes() {
  esp_ble_mesh_generic_client_set_state_t set = {0};
  esp_ble_mesh_client_common_param_t common = {0};
  esp_err_t err = ESP_OK;

  example_ble_mesh_set_msg_common(&common, 0xFFFF, onoff_client.model,
                                  ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_SET_UNACK);

  common.ctx.send_ttl = 0;

  set.onoff_set.op_en = false;
  set.onoff_set.onoff = 1;
  set.onoff_set.tid = tid;
  tid = (tid + 1) % 256;

  err = esp_ble_mesh_generic_client_set_state(&common, &set);
  if (err) {
    ESP_LOGE(TAG, "Send Generic OnOff Set failed");
    return;
  }
}

static void secure_beacon_complete(int err, void *user_data) {}
void send_secure_net_beacon() {
  static const struct bt_mesh_send_cb send_cb = {
      .end = secure_beacon_complete,
  };
  struct net_buf *buf;
  struct bt_mesh_subnet *sub = bt_mesh_subnet_get(0);

  buf = bt_mesh_adv_create(BLE_MESH_ADV_BEACON, K_NO_WAIT);
  if (!buf) {
    BT_ERR("Out of secure beacon buffer");
    return;
  }

  bt_mesh_secure_beacon_create(sub, &buf->b);

  /* Care should be taken here. Previously the user_data is the
   * pointer of a subnet. When the device is a Provisioner, its
   * subnet is created dynamically. If the corresponding subnet
   * is removed right after the Secure Network Beacon is sent,
   * update its "snb_sent" timestamp in secure_beacon_complete()
   * will cause exception.
   * Here we use the "net_idx" of the subnet instead. And in the
   * secure_beacon_complete(), we will try to get the subnet before
   * updating its "snb_sent" timestamp.
   */
  bt_mesh_adv_send(buf, BLE_MESH_TRANSMIT(0, 20), &send_cb,
                   NET_IDX_SET(sub->net_idx));
  net_buf_unref(buf);
}

static void
example_ble_mesh_custom_model_cb(esp_ble_mesh_model_cb_event_t event,
                                 esp_ble_mesh_model_cb_param_t *param) {
  // ESP_LOGI(TAG, "event: %04x opcode %06x", event,
  // param->model_operation.opcode);
  switch (event) {
  case ESP_BLE_MESH_MODEL_OPERATION_EVT:
    // Whitelist messages
    if (param->model_operation.opcode == ESP_BLE_MESH_VND_MODEL_OP_SEND) {
      uint16_t len = param->model_operation.length;
      ESP_LOGI(TAG, "recv len %d", len);
      esp_err_t err = esp_ble_mesh_server_model_send_msg(
          &vnd_models[0], param->model_operation.ctx,
          ESP_BLE_MESH_VND_MODEL_OP_STATUS, sizeof(uint16_t), (uint8_t *)&len);
      if (err) {
        ESP_LOGE(TAG, "Failed to send message 0x%06x",
                 ESP_BLE_MESH_VND_MODEL_OP_STATUS);
      }
    }
    break;
  case ESP_BLE_MESH_MODEL_SEND_COMP_EVT:
    if (param->model_send_comp.err_code) {
      ESP_LOGE(TAG, "Failed to send message 0x%06" PRIx32,
               param->model_send_comp.opcode);
      break;
    }
    ESP_LOGI(TAG, "Send 0x%06" PRIx32, param->model_send_comp.opcode);
    break;

  default:
    break;
  }
}

void bt_mesh_set_seq(uint32_t seq) { bt_mesh_test_set_seq(seq); }

// Provision button clicked on the web page
int ble_mesh_provision(uint16_t addr) {
  int err;

  /* Deinit BLE mesh Subsystem */

  esp_ble_mesh_deinit_param_t deinit;
  deinit.erase_flash = 0;
  err = esp_ble_mesh_deinit(&deinit);
  if (err) {
    ESP_LOGE(TAG, "Bluetooth mesh deinit failed (err %d)", err);
  }

  // Initialize/Reinitialize the Bluetooth Mesh Subsystem
  err = ble_mesh_init();
  if (err) {
    ESP_LOGE(TAG, "Bluetooth mesh init failed (err %d)", err);
  }

  reset_whitelist();
  if (fw_table != NULL) {
    free(fw_table);
    fw_table = NULL;
  }

  // if unicast addr is 0, normal provisioning
  if (addr == 0) {
    err = esp_ble_mesh_node_prov_enable(
        (esp_ble_mesh_prov_bearer_t)(ESP_BLE_MESH_PROV_ADV));
  }

  else {
    struct bt_mesh_device_network_info *info =
        malloc(sizeof(struct bt_mesh_device_network_info));
    memcpy(info->net_key, net_key, 16);
    info->net_idx = 0;
    info->flags = 0;
    info->iv_index = 0;
    info->unicast_addr = addr;
    memcpy(info->app_key, app_key, 16);
    memcpy(info->dev_key, app_key, 16);
    info->app_idx = 0;
    info->group_addr = 0xC111;
    unicast_addr = addr;
    err = bt_mesh_device_auto_enter_network(info);
    free(info);
  }

  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Failed to enable mesh node (err %d)", err);
    return err;
  }
  // Set the BD addr to AA:AA:AA:AA:AA:UNICAST_ADDR
  uint8_t address[] = {addr, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA};
  set_bd_addr(address);
  ESP_LOGI(TAG, "BLE Mesh Node initialized");

  struct bt_mesh_subnet *sub = bt_mesh_subnet_get(0);
  err = bt_mesh_directed_forwarding_sub_init(sub);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Failed to init DF (err %d)", err);
    return err;
  }

  err = esp_ble_mesh_node_bind_app_key_to_local_model(
      esp_ble_mesh_get_primary_element_address(), ESP_BLE_MESH_CID_NVAL,
      ESP_BLE_MESH_MODEL_ID_CONFIG_CLI, 0);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Provisioner bind local model appkey failed %d", err);
    return err;
  }
  enable_df();

  return 0;
}

/*
void ble_mesh_set_topology(topology_t type) {
  // If topology is linear, address -1 and +1 are added to the whitelist
  if (type == LINEAR) {
    reset_whitelist();
    uint8_t address1[] = {0xAA, 0xAA, 0xAA, 0xAA, 0xAA, unicast_addr - 1};
    uint8_t address2[] = {0xAA, 0xAA, 0xAA, 0xAA, 0xAA, unicast_addr + 1};
    update_whitelist_int(address1);
    update_whitelist_int(address2);
  }


   Coordinate system
        2 3 4 5 6
     0  X X X X X
     1  X X X X X
     2  X X X X X


  else if (type == GRID) {
    reset_whitelist();
    // unicast addr 0xhigh.low (0x15 -> high = 1, low = 5)
    uint8_t high = unicast_addr >> 4;
    uint8_t low = unicast_addr & 0x0F;

    uint8_t address[] = {0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0};

    address[5] = (high << 4) + low - 1;
    update_whitelist_int(address);
    address[5] = (high << 4) + low + 1;
    update_whitelist_int(address);

    address[5] = ((high + 1) << 4) + low;
    update_whitelist_int(address);
    address[5] = ((high + 1) << 4) + low - 1;
    update_whitelist_int(address);
    address[5] = ((high + 1) << 4) + low + 1;
    update_whitelist_int(address);

    if (high != 0) {
      address[5] = ((high - 1) << 4) + low;
      update_whitelist_int(address);
      address[5] = ((high - 1) << 4) + low - 1;
      update_whitelist_int(address);
      address[5] = ((high - 1) << 4) + low + 1;
      update_whitelist_int(address);
    }
  }
}
*/

// test grid topology connectivity (25 nodes from 1 to 25). Task in thread
void auto_test_task(void *arg) {
  set_color(PINK);
  for (int i = 1; i <= 25; i++) {
    if (i != unicast_addr) {
      set_number_displayed(i);
      example_ble_mesh_send_gen_onoff_set(true, i, 1);
      vTaskDelay(2500 / portTICK_PERIOD_MS);
    }
  }
  set_color(WHITE);

  vTaskDelete(NULL);
}

void ble_mesh_set_topology(topology_t type) {
  if (type == GRID) {
    const int GRID_SIZE = 5;

    uint8_t address[] = {0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0};

    int possible_moves[] = {
        -GRID_SIZE - 1,
        -GRID_SIZE,
        -GRID_SIZE + 1, // Upper row
        -1,
        +1, // Same row
        +GRID_SIZE - 1,
        +GRID_SIZE,
        +GRID_SIZE + 1 // Lower row
    };
    reset_whitelist();
    for (int i = 0; i < 8; i++) {
      int new_pos = unicast_addr + possible_moves[i];

      if (new_pos < 1 || new_pos > GRID_SIZE * GRID_SIZE)
        continue;

      // Check for left edge wrap-around
      if (unicast_addr % GRID_SIZE == 1 &&
          (possible_moves[i] == -1 || possible_moves[i] == GRID_SIZE - 1 ||
           possible_moves[i] == -GRID_SIZE - 1))
        continue;

      // Check for right edge wrap-around
      if (unicast_addr % GRID_SIZE == 0 &&
          (possible_moves[i] == 1 || possible_moves[i] == -GRID_SIZE + 1 ||
           possible_moves[i] == GRID_SIZE + 1))
        continue;

      address[5] = new_pos;
      update_whitelist_int(address);
    }
  } else {
    reset_whitelist();
    uint8_t address1[] = {0xAA, 0xAA, 0xAA, 0xAA, 0xAA, unicast_addr - 1};
    uint8_t address2[] = {0xAA, 0xAA, 0xAA, 0xAA, 0xAA, unicast_addr + 1};
    update_whitelist_int(address1);
    update_whitelist_int(address2);
  }
}

void enable_df() {
  xTaskCreate(example_ble_mesh_send_directed_forwarding_srv_control_set_enable,
              "df_set", 2048, NULL, 10, NULL);
}

void disable_df() {
  xTaskCreate(example_ble_mesh_send_directed_forwarding_srv_control_set_disable,
              "df_set", 2048, NULL, 10, NULL);
}

esp_err_t ble_mesh_init(void) {
  esp_err_t err = ESP_OK;

  esp_ble_mesh_register_prov_callback(example_ble_mesh_provisioning_cb);
  esp_ble_mesh_register_config_server_callback(
      example_ble_mesh_config_server_cb);
  esp_ble_mesh_register_generic_server_callback(
      example_ble_mesh_generic_server_cb);
  esp_ble_mesh_register_generic_client_callback(
      example_ble_mesh_generic_client_cb);
  esp_ble_mesh_register_custom_model_callback(example_ble_mesh_custom_model_cb);
  esp_ble_mesh_register_df_server_callback(
      example_ble_mesh_directed_forwarding_server_cb);
  esp_ble_mesh_register_config_client_callback(
      example_ble_mesh_config_client_cb);

  err = esp_ble_mesh_init(&provision, &composition);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Failed to initialize mesh stack (err %d)", err);
    return err;
  }

  table = malloc(sizeof(address_table_t));
  init_addr_table();
  // ble_mesh_provision(unicast_addr);
  // ble_mesh_set_topology(GRID);

  return err;
}
