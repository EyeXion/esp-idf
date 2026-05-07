#include "mesh.h"
#include "board.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/types.h>
#include "soc/gpio_struct.h" // provides the GPIO global symbol and type.

#define MSG_ROLE ROLE_NODE

// Private headers (depuis ext.c)
extern void *bt_mesh_ext_sub_get_fwd_table_entries(void *sub);
extern void *bt_mesh_ext_sub_get_fwd_table_mutex(void *sub);
extern void bt_mesh_ext_sub_set_directed_forwarding(void *sub, uint8_t directed_forwarding);

uint8_t dev_uuid[16] = {0xaa,
                        0x55};
char bd_addr[18] = "00:00:00:00:00:00";
uint16_t unicast_addr = 5;
static uint8_t net_key[16] = {0xf7, 0xa2, 0xa4, 0x4f, 0x8e, 0x8a, 0x80, 0x29,
                              0x06, 0x4f, 0x17, 0x3d, 0xdc, 0x1e, 0x2b, 0x00};
static uint8_t app_key[16] = {0x63, 0x96, 0x47, 0x71, 0x73, 0x4f, 0xbd, 0x76,
                              0xe3, 0xb4, 0x05, 0x19, 0xd1, 0xd9, 0x4a, 0x48};
static uint8_t tid = 0;

char bda_whitelist[15][18];
int bda_whitelist_len = 0;

bool is_df_activated = true;

// List of addresses reachable by the device (launch test in web view)
// int *reachable_addresses = NULL;
// int reachable_count = 0;

// Last 20 messages received/sent in the generic onoff model
// char *onoff_msgs[20];
// int onoff_msgs_len = 0;

// address_table_t *table;

// Configure GEN_ONOFF Client
static esp_ble_mesh_client_t onoff_client;

static esp_ble_mesh_client_t directed_forwarding_client;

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
    .directed_node_paths = 60,
    .directed_relay_paths = 60,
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
#if CONFIG_BLE_MESH_DF_SRV
    ESP_BLE_MESH_MODEL_DF_SRV(&directed_forwarding_server),
    ESP_BLE_MESH_MODEL_DF_CLI(&directed_forwarding_client),
#endif
    ESP_BLE_MESH_MODEL_GEN_ONOFF_SRV(&onoff_pub_0, &onoff_server_0),
    ESP_BLE_MESH_MODEL_GEN_ONOFF_CLI(NULL, &onoff_client),
};

#define VND_SRV_MODEL (&vendor_patch_models[0])
#define VND_CLI_MODEL (&vendor_patch_models[1])

static esp_ble_mesh_elem_t elements[] = {
    ESP_BLE_MESH_ELEMENT(0, root_models, vendor_patch_models),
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

static inline uint16_t uar_end(uint16_t addr, uint8_t length)
{
  return addr + (length ? length - 1 : 0);
}

// UAR A fully included in UAR  B ?
static bool uar_contains(uint16_t a_addr, uint8_t a_len,
                         uint16_t b_addr, uint8_t b_len)
{
  return a_addr <= b_addr && uar_end(b_addr, b_len) <= uar_end(a_addr, a_len);
}

// overlap (one address adress is enough)
static bool uar_overlaps(uint16_t a_addr, uint8_t a_len,
                         uint16_t b_addr, uint8_t b_len)
{
  uint16_t a_end = uar_end(a_addr, a_len);
  uint16_t b_end = uar_end(b_addr, b_len);
  return a_addr <= b_end && b_addr <= a_end;
}

// to get our UAR
static void get_self_uar(uint16_t *addr, uint8_t *length)
{
  *addr = esp_ble_mesh_get_primary_element_address();
  *length = composition.element_count; 
}

// dump en hexa tout joli, merci google encore
static void hexdump(const void *p, size_t n)
{
  const uint8_t *b = p;
  char line[3 * 32 + 1];
  for (size_t i = 0; i < n; i += 32)
  {
    size_t chunk = (n - i < 32) ? (n - i) : 32;
    char *w = line;
    for (size_t j = 0; j < chunk; j++)
    {
      w += sprintf(w, "%02x ", b[i + j]);
    }
    *w = 0;
    ESP_LOGI(TAG, "  +%04zu: %s", i, line);
  }
}

// merci google pour celui là o_o
static bool looks_like_heap_ptr(uint32_t v)
{
  return (v >= 0x3FC00000u && v < 0x50000000u);
}

// parcours des pointers qui apparaissent dans la table de routage pour savoir ce qu'il y a dedans.
// j'évite les doubles comme y'en a qui apparaissent... edit : c'était des listes doublement chainées mdr
static void probe_pointed_data(const uint8_t *base, size_t span)
{
  uint32_t seen[16] = {0};
  int seen_n = 0;

  for (size_t off = 0; off + 4 <= span; off += 4)
  {
    uint32_t v;
    memcpy(&v, base + off, 4);
    if (!looks_like_heap_ptr(v))
      continue;

    bool dup = false;
    for (int k = 0; k < seen_n; k++)
      if (seen[k] == v)
      {
        dup = true;
        break;
      }
    if (dup)
      continue;
    if (seen_n < (int)(sizeof(seen) / sizeof(seen[0])))
      seen[seen_n++] = v;

    ESP_LOGI(TAG, "  ptr@+0x%02x -> 0x%08" PRIx32 ":",
             (unsigned)off, v);
    hexdump((const void *)(uintptr_t)v, 32);
  }
}

// on probe la table de DF que j'ai trouvée dans net.h, utilisé dans ext.c mais aucun sens
// y'a une histoire de mutex que l'on peut prendre donc je l'utilise hein
void fw_table_probe(void)
{
  struct bt_mesh_subnet *sub = bt_mesh_subnet_get(0);
  if (!sub)
  {
    ESP_LOGW(TAG, "fw_table_probe: no subnet, t'as foutu quoi Elies ?");
    return;
  }

  sys_slist_t *entries = bt_mesh_ext_sub_get_fwd_table_entries(sub);
  bt_mesh_mutex_t *mtx = bt_mesh_ext_sub_get_fwd_table_mutex(sub);

  bt_mesh_mutex_lock(mtx);

  sys_snode_t *node;
  int i = 0;
  // merci la macro du for trouvée au pif
  SYS_SLIST_FOR_EACH_NODE(entries, node)
  {
    ESP_LOGI(TAG, "entry[%d] node_ptr=%p", i, (void *)node);
    hexdump(node, 96);
    probe_pointed_data((const uint8_t *)node, 96);
    i++;
  }
  ESP_LOGI(TAG, "total entries: %d", i);

  bt_mesh_mutex_unlock(mtx);
}

// pour décoder les addreses des listes dep po et dep pt (car format différent for some weird reason)
uint16_t fw_dep_addr(const fw_dep_node_t *d) { return d->uar_enc >> 1; }
uint8_t fw_dep_len(const fw_dep_node_t *d)
{
  return (d->uar_enc & 1) ? d->range_length : 1;
}
// j'ai pleuré du sang le soir pour ce truc rappelle toi Elies du futur hhahahahahahaafjddjfnlefnzen
void fw_table_dump(void)
{
  struct bt_mesh_subnet *sub = bt_mesh_subnet_get(0);
  if (!sub)
    return;

  sys_slist_t *entries = bt_mesh_ext_sub_get_fwd_table_entries(sub);
  bt_mesh_mutex_t *mtx = bt_mesh_ext_sub_get_fwd_table_mutex(sub);

  bt_mesh_mutex_lock(mtx);

  sys_snode_t *node;
  int i = 0;
  SYS_SLIST_FOR_EACH_NODE(entries, node)
  {
    const fw_entry_t *e = (const fw_entry_t *)node;

    ESP_LOGI(TAG,
             "[%d] PO=0x%04x(+%u) PT=0x%04x(+%u) fwd#=%u bw_valid=%u",
             i, e->po_addr, e->po_range_length,
             e->pt_addr, e->pt_range_length,
             e->forward_number, e->bw_path_validated);

    // parcours des DEP PO
    for (fw_dep_node_t *d = e->po_dep_head; d; d = d->next)
    {
      ESP_LOGI(TAG, "    PO dep: 0x%04x(+%u)",
               fw_dep_addr(d), fw_dep_len(d));
    }

    // parcours des DEP PT
    for (fw_dep_node_t *d = e->pt_dep_head; d; d = d->next)
    {
      ESP_LOGI(TAG, "    PT dep: 0x%04x(+%u)",
               fw_dep_addr(d), fw_dep_len(d));
    }

    i++;
  }

  bt_mesh_mutex_unlock(mtx);
}

static TaskHandle_t fw_probe_task_handle = NULL;
static TimerHandle_t fw_probe_timer = NULL;

// la fonction appelée par notre timer
// j'avais des stack error au début quand je faisais normal for some reason
// bon je pense que j'avais juste mal codé le bouzin, mais bon je maybe la mem dans un handler est pas assez grande
// 100% si je refais comme j'avais fais ça marche j'avais juste mal fait un truc mais osef ça marche ici
static void fw_probe_worker(void *arg)
{
  (void)arg;
  ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
  // fw_table_probe();
  fw_table_dump();
  // fw_table_check();

  fw_probe_task_handle = NULL;
  vTaskDelete(NULL);
}

static void fw_probe_timer_cb(TimerHandle_t t)
{
  (void)t;
  if (fw_probe_task_handle)
  {
    xTaskNotifyGive(fw_probe_task_handle);
  }

  // askip faut free les timers
  xTimerDelete(fw_probe_timer, 0);
  fw_probe_timer = NULL;
}

void fw_table_probe_once(uint32_t delay_ms)
{
  if (fw_probe_task_handle)
  {
    return;
  }

  xTaskCreate(fw_probe_worker, "fw_probe",
              4096,
              NULL,
              tskIDLE_PRIORITY + 2,
              &fw_probe_task_handle);

  fw_probe_timer = xTimerCreate("fw_probe",
                                pdMS_TO_TICKS(delay_ms),
                                pdFALSE, // en one shot le time hein, osef de le faire plusieurs fois ?
                                NULL,
                                fw_probe_timer_cb);
  xTimerStart(fw_probe_timer, 0);
}

void update_whitelist(char remote_bda[18])
{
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
  wl.addr_type = BLE_MESH_ADDR_RANDOM;
  bt_mesh_test_update_white_list(&wl);
  if (bda_whitelist_len < 15)
  {
    memcpy(bda_whitelist[bda_whitelist_len], remote_bda, 18);
    bda_whitelist_len += 1;
  }
  bt_mesh_test_start_scanning(true);
}

void update_whitelist_int(uint8_t remote_bda[6])
{
  struct bt_mesh_white_list wl;
  wl.add_remove = BLE_MESH_WHITELIST_ADD;
  wl.addr_type = BLE_MESH_ADDR_PUBLIC;
  wl.update_wl_comp_cb = NULL;

  bt_mesh_test_stop_scanning();
  memcpy(wl.remote_bda, remote_bda, 6);
  bt_mesh_test_update_white_list(&wl);
  wl.addr_type = BLE_MESH_ADDR_RANDOM;
  bt_mesh_test_update_white_list(&wl);
  if (bda_whitelist_len < 15)
  {
    snprintf(bda_whitelist[bda_whitelist_len], 18,
             "%02X:%02X:%02X:%02X:%02X:%02X", remote_bda[0], remote_bda[1],
             remote_bda[2], remote_bda[3], remote_bda[4], remote_bda[5]);
    bda_whitelist_len += 1;
  }
  bt_mesh_test_start_scanning(true);
}

void reset_whitelist(void)
{
  struct bt_mesh_white_list wl;
  wl.add_remove = BLE_MESH_WHITELIST_REMOVE;
  wl.addr_type = BLE_MESH_ADDR_PUBLIC;
  wl.update_wl_comp_cb = NULL;
  uint8_t addr[6];

  bt_mesh_test_stop_scanning();
  for (int i = 0; i < bda_whitelist_len; i++)
  {
    sscanf(bda_whitelist[i], "%hhx:%hhx:%hhx:%hhx:%hhx:%hhx", &addr[0],
           &addr[1], &addr[2], &addr[3], &addr[4], &addr[5]);
    memcpy(wl.remote_bda, addr, 6);
    bt_mesh_test_update_white_list(&wl);
    wl.addr_type = BLE_MESH_ADDR_RANDOM;
    bt_mesh_test_update_white_list(&wl);
    wl.addr_type = BLE_MESH_ADDR_PUBLIC;
  }

  bda_whitelist_len = 0;
  bt_mesh_test_start_scanning(false);
}

void remove_whitelist(uint16_t index)
{
  struct bt_mesh_white_list wl;
  wl.add_remove = BLE_MESH_WHITELIST_REMOVE;
  wl.addr_type = BLE_MESH_ADDR_PUBLIC;
  wl.update_wl_comp_cb = NULL;
  uint8_t addr[6];

  bt_mesh_test_stop_scanning();
  if (index < bda_whitelist_len)
  {
    sscanf(bda_whitelist[index], "%hhx:%hhx:%hhx:%hhx:%hhx:%hhx", &addr[0],
           &addr[1], &addr[2], &addr[3], &addr[4], &addr[5]);
    memcpy(wl.remote_bda, addr, 6);
    bt_mesh_test_update_white_list(&wl);
    wl.addr_type = BLE_MESH_ADDR_RANDOM;
    bt_mesh_test_update_white_list(&wl);
    if (index < 14)
    {
      memmove(&bda_whitelist[index], &bda_whitelist[index + 1],
              (bda_whitelist_len - index - 1) * sizeof(bda_whitelist[0]));
    }

    bda_whitelist_len--;
  }

  if (bda_whitelist_len == 0)
  {
    bt_mesh_test_start_scanning(false);
  }
  else
  {
    bt_mesh_test_start_scanning(true);
  }
}


// COUNTERMEASURE STUFF FOR TESTING OVERHEAD
static TaskHandle_t g_countermeasure_task_handle = NULL;
static TimerHandle_t g_countermeasure_timer = NULL;

void test_countermeasure_sequence(void)
{
  ESP_LOGI(TAG, "Countermeasure sequence: sending DF OnOff to all addrs < 0x%04x",
           unicast_addr);

  for (uint16_t addr = 2; addr < unicast_addr; addr++)
  {
    ESP_LOGI(TAG, "  -> sending to 0x%04x", addr);
    example_ble_mesh_send_gen_onoff_set(1, addr, 1);
    vTaskDelay(pdMS_TO_TICKS(9000));
  }

  ESP_LOGI(TAG, "Countermeasure sequence done");
}

static void countermeasure_worker(void *arg)
{
  (void)arg;
  ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
  test_countermeasure_sequence();

  g_countermeasure_task_handle = NULL;
  vTaskDelete(NULL);
}

static void countermeasure_timer_cb(TimerHandle_t t)
{
  (void)t;
  if (g_countermeasure_task_handle)
  {
    xTaskNotifyGive(g_countermeasure_task_handle);
  }
  xTimerDelete(g_countermeasure_timer, 0);
  g_countermeasure_timer = NULL;
}

// what to call to start test session !!!!
void run_countermeasure_once(uint32_t delay_ms)
{
  if (g_countermeasure_task_handle)
  {
    ESP_LOGW(TAG, "countermeasure already pending");
    return;
  }

  xTaskCreate(countermeasure_worker, "cm_run",
              4096, NULL, tskIDLE_PRIORITY + 2, &g_countermeasure_task_handle);

  g_countermeasure_timer = xTimerCreate("cm_timer",
                                        pdMS_TO_TICKS(delay_ms),
                                        pdFALSE,
                                        NULL,
                                        countermeasure_timer_cb);
  xTimerStart(g_countermeasure_timer, 0);
}

static esp_err_t
example_ble_mesh_set_msg_common(esp_ble_mesh_client_common_param_t *common,
                                uint16_t unicast, esp_ble_mesh_model_t *model,
                                uint32_t opcode)
{
  if (!common || !unicast || !model)
  {
    return ESP_ERR_INVALID_ARG;
  }

  common->opcode = opcode;
  common->model = model;
  common->ctx.net_idx = 0;
  common->ctx.app_idx = 0;
  common->ctx.addr = unicast;
  common->ctx.send_ttl = 2;
  common->msg_timeout = MSG_TIMEOUT;

  return ESP_OK;
}

static esp_err_t client_broadcast(uint32_t opcode, const void *payload, size_t len)
{
  esp_ble_mesh_msg_ctx_t ctx = {
      .net_idx = 0,
      .app_idx = 0,
      .addr = 0xFFFF,
      .send_ttl = 50,
  };
  return esp_ble_mesh_client_model_send_msg(
      VND_CLI_MODEL, &ctx, opcode,
      len, (uint8_t *)payload,
      MSG_TIMEOUT,
      false, // pas de need_resp, pour pas qu'on attende pour rien
      ROLE_NODE);
}

static esp_err_t client_to_node(uint32_t opcode, const void *payload, size_t len, uint16_t dest)
{
  esp_ble_mesh_msg_ctx_t ctx = {
      .net_idx = 0,
      .app_idx = 0,
      .addr = dest,
      .send_ttl = 90,
  };
  return esp_ble_mesh_client_model_send_msg(
      VND_CLI_MODEL, &ctx, opcode,
      len, (uint8_t *)payload,
      MSG_TIMEOUT,
      false, // pas de need_resp, pour pas qu'on attende pour rien
      ROLE_NODE);
}

esp_err_t send_path_alert(uint16_t dest, uint16_t po, uint8_t fwn)
{
  path_alert_msg_t a = {.po = po, .fwn = fwn};
  ESP_LOGI(TAG, "Sending PathAlert PO=0x%04x, FWN=%u to 0x%04x", po, fwn, dest);
  return client_to_node(ESP_BLE_MESH_VND_MODEL_OP_PATH_ALERT, &a, sizeof(a), dest);
}

static void prov_complete(uint16_t net_idx, uint16_t addr, uint8_t flags,
                          uint32_t iv_index)
{
  ESP_LOGI(TAG, "net_idx: 0x%04x, addr: 0x%04x", net_idx, addr);
  ESP_LOGI(TAG, "flags: 0x%02x, iv_index: 0x%08" PRIx32, flags, iv_index);
  // esp_ble_mesh_node_add_local_app_key(app_key, net_idx, APP_KEY_IDX);

  // Save the unicast addr for web page
  unicast_addr = addr;
}

static void example_change_led_state(esp_ble_mesh_model_t *model,
                                     esp_ble_mesh_msg_ctx_t *ctx,
                                     uint8_t onoff)
{
  uint16_t primary_addr = esp_ble_mesh_get_primary_element_address();
  uint8_t elem_count = esp_ble_mesh_get_element_count();
  uint8_t i;

  if (ESP_BLE_MESH_ADDR_IS_UNICAST(ctx->recv_dst))
  {
    for (i = 0; i < elem_count; i++)
    {
      if (ctx->recv_dst == (primary_addr + i))
      {
        if (ctx->recv_op == ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_SET ||
            ctx->recv_op == ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_SET_UNACK)
        {
          if (ctx->recv_cred == ESP_BLE_MESH_DIRECTED_CRED)
          {
            // Receive a message send by directed forwarding.
            ESP_LOGI(TAG, "RECEIVED DIRECTED FORWARDING MESSAGE");
            set_color(GREEN);
          }
          else
          {
            // Receive a message send by flooding.
            ESP_LOGI(TAG, "RECEIVED MANAGED FLOODING MESSAGE");
            if (onoff && ctx->addr == 0xff)
            {
              run_countermeasure_once(1000);
            }
            else if (ctx->addr == 0xff)
            {
              blink(WHITE);
            }
          }
        }
      }
    }
  }
  else if (ESP_BLE_MESH_ADDR_IS_GROUP(ctx->recv_dst))
  {
    if (esp_ble_mesh_is_model_subscribed_to_group(model, ctx->recv_dst))
    {
      if (ctx->recv_op == ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_SET)
      {
        if (ctx->recv_cred == ESP_BLE_MESH_DIRECTED_CRED)
        {
          /* Receive a message send by directed forwarding. */
          ESP_LOGI(TAG, "RECEIVED DIRECTED FORWARDING MESSAGE");
        }
        else
        {
          /* Receive a message send by flooding. */
          ESP_LOGI(TAG, "RECEIVED MANAGED FLOODING MESSAGE");
        }
      }
    }
  }
  else if (ctx->recv_dst == 0xFFFF && ctx->addr != unicast_addr)
  {
    blink(BLUE);
    if (ctx->recv_op == ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_SET)
    {
      if (ctx->recv_cred == ESP_BLE_MESH_DIRECTED_CRED)
      {
        /* Receive a message send by directed forwarding. */
        ESP_LOGI(TAG, "RECEIVED DIRECTED FORWARDING MESSAGE");
      }
      else
      {
        /* Receive a message send by flooding. */
        ESP_LOGI(TAG, "RECEIVED MANAGED FLOODING MESSAGE");
      }
    }
  }
}

void example_ble_mesh_send_directed_forwarding_srv_control_set_enable(
    void *arg)
{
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
  if (err != ESP_OK)
  {
    ESP_LOGE(TAG, "Failed to send Directed Forwarding Control Set");
  }
  vTaskDelay(1000 / portTICK_PERIOD_MS);
  // example_ble_mesh_send_gen_onoff_set(true, 0x7E01, 0);
  // vTaskDelay(1000 / portTICK_PERIOD_MS);

  ble_mesh_set_topology(GRID);

  vTaskDelete(NULL);

  return;
}

void example_ble_mesh_send_directed_forwarding_srv_control_set_disable(
    void *arg)
{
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
  if (err != ESP_OK)
  {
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
                             esp_ble_mesh_server_recv_gen_onoff_set_t *set)
{
  esp_ble_mesh_gen_onoff_srv_t *srv =
      (esp_ble_mesh_gen_onoff_srv_t *)model->user_data;

  switch (ctx->recv_op)
  {
  case ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_GET:
    esp_ble_mesh_server_model_send_msg(
        model, ctx, ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_STATUS,
        sizeof(srv->state.onoff), &srv->state.onoff);
    break;
  case ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_SET:
  case ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_SET_UNACK:
    if (set->op_en == false)
    {
      srv->state.onoff = set->onoff;
    }
    else
    {
      /* TODO: Delay and state transition */
      srv->state.onoff = set->onoff;
    }
    if (ctx->recv_op == ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_SET)
    {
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
example_ble_mesh_provisioning_cb(esp_ble_mesh_prov_cb_event_t event,
                                 esp_ble_mesh_prov_cb_param_t *param)
{
  switch (event)
  {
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
  case ESP_BLE_MESH_NODE_ADD_LOCAL_APP_KEY_COMP_EVT:
  {
    ESP_LOGI(TAG,
             "ESP_BLE_MESH_PROVISIONER_ADD_LOCAL_APP_KEY_COMP_EVT, err_code %d",
             param->node_add_app_key_comp.err_code);
    if (param->node_add_app_key_comp.err_code == ESP_OK)
    {
      esp_err_t err = 0;
      uint8_t app_idx = param->node_add_app_key_comp.app_idx;
      if (app_idx == APP_KEY_IDX)
      {
        err = esp_ble_mesh_node_bind_app_key_to_local_model(
            esp_ble_mesh_get_primary_element_address(), ESP_BLE_MESH_CID_NVAL,
            ESP_BLE_MESH_MODEL_ID_GEN_ONOFF_SRV, APP_KEY_IDX);
        if (err != ESP_OK)
        {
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
    esp_ble_mesh_generic_client_cb_param_t *param)
{
  ESP_LOGI(TAG,
           "Generic client, event %u, error code %d, opcode is 0x%04" PRIx32,
           event, param->error_code, param->params->opcode);

  switch (event)
  {
  case ESP_BLE_MESH_GENERIC_CLIENT_GET_STATE_EVT:
    ESP_LOGI(TAG, "ESP_BLE_MESH_GENERIC_CLIENT_GET_STATE_EVT");
    if (param->params->opcode == ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_GET)
    {
      ESP_LOGI(TAG, "ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_GET, onoff %d",
               param->status_cb.onoff_status.present_onoff);
    }
    break;
  case ESP_BLE_MESH_GENERIC_CLIENT_SET_STATE_EVT:
    ESP_LOGI(TAG, "ESP_BLE_MESH_GENERIC_CLIENT_SET_STATE_EVT");
    if (param->params->opcode == ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_SET)
    {
      ESP_LOGI(TAG, "ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_SET, onoff %d",
               param->status_cb.onoff_status.present_onoff);
      uint16_t src_addr = param->params->ctx.addr;
      ESP_LOGW(TAG, "NODE 0x%x IS REACHABLE", src_addr);
      // update_address_table(src_addr, true);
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
    esp_ble_mesh_generic_server_cb_param_t *param)
{
  esp_ble_mesh_gen_onoff_srv_t *srv;
  ESP_LOGI(TAG,
           "event server 0x%02x, opcode 0x%04" PRIx32
           ", src 0x%04x, dst 0x%04x",
           event, param->ctx.recv_op, param->ctx.addr, param->ctx.recv_dst);

  switch (event)
  {
  case ESP_BLE_MESH_GENERIC_SERVER_STATE_CHANGE_EVT:
    ESP_LOGI(TAG, "ESP_BLE_MESH_GENERIC_SERVER_STATE_CHANGE_EVT");
    if (param->ctx.recv_op == ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_SET ||
        param->ctx.recv_op == ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_SET_UNACK)
    {
      ESP_LOGI(TAG, "onoff 0x%02x", param->value.state_change.onoff_set.onoff);
      example_handle_gen_onoff_msg(param->model, &param->ctx,
                                   &param->value.set.onoff);

      example_change_led_state(param->model, &param->ctx,
                               param->value.state_change.onoff_set.onoff);
    }

    break;
  case ESP_BLE_MESH_GENERIC_SERVER_RECV_GET_MSG_EVT:
    ESP_LOGI(TAG, "ESP_BLE_MESH_GENERIC_SERVER_RECV_GET_MSG_EVT");
    if (param->ctx.recv_op == ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_GET)
    {
      srv = (esp_ble_mesh_gen_onoff_srv_t *)param->model->user_data;
      ESP_LOGI(TAG, "onoff 0x%02x", srv->state.onoff);
      example_handle_gen_onoff_msg(param->model, &param->ctx, NULL);
    }
    break;
  case ESP_BLE_MESH_GENERIC_SERVER_RECV_SET_MSG_EVT:
    ESP_LOGI(TAG, "ESP_BLE_MESH_GENERIC_SERVER_RECV_SET_MSG_EVT");
    if (param->ctx.recv_op == ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_SET ||
        param->ctx.recv_op == ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_SET_UNACK)
    {
      ESP_LOGI(TAG, "onoff 0x%02x, tid 0x%02x", param->value.set.onoff.onoff,
               param->value.set.onoff.tid);
      if (param->value.set.onoff.op_en)
      {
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
                                  esp_ble_mesh_cfg_server_cb_param_t *param)
{
  if (event == ESP_BLE_MESH_CFG_SERVER_STATE_CHANGE_EVT)
  {
    switch (param->ctx.recv_op)
    {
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
    case ESP_BLE_MESH_MODEL_OP_NET_KEY_UPDATE:
      ESP_LOGI(TAG, "ESP_BLE_MESH_MODEL_OP_NET_KEY_UPDATE");
      ESP_LOGI(TAG, "net_idx 0x%04x",
               param->value.state_change.netkey_update.net_idx);
      ESP_LOG_BUFFER_HEX("NetKey",
                         param->value.state_change.netkey_update.net_key, 16);
      blink(GREEN);
    default:
      break;
    }
  }
}

void example_ble_mesh_send_gen_onoff_set(uint8_t by_df, uint16_t unicast,
                                         uint8_t onoff)
{
  esp_ble_mesh_generic_client_set_state_t set = {0};
  esp_ble_mesh_client_common_param_t common = {0};
  esp_err_t err = ESP_OK;

  example_ble_mesh_set_msg_common(&common, unicast, onoff_client.model,
                                  ESP_BLE_MESH_MODEL_OP_GEN_ONOFF_SET_UNACK);

  if (by_df)
  {
    common.ctx.send_tag |= ESP_BLE_MESH_TAG_USE_DIRECTED;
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
  if (by_df && unicast != 0xFFFF)
  {
    iterations = 1;
  }

  for (int i = 0; i < iterations; i++)
  {
    err = esp_ble_mesh_generic_client_set_state(&common, &set);
    if (err)
    {
      ESP_LOGE(TAG, "Send Generic OnOff Set failed");
      return;
    }
    if (i != iterations - 1)
    {
      vTaskDelay(500 / portTICK_PERIOD_MS);
    }
  }
}

void send_to_surrounding_nodes()
{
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
  if (err)
  {
    ESP_LOGE(TAG, "Send Generic OnOff Set failed");
    return;
  }
}

static inline bool uar_equals(uint16_t a_addr, uint8_t a_len,
                              uint16_t b_addr, uint8_t b_len)
{
  return a_addr == b_addr && a_len == b_len;
}

/* Does any node in the fw dep list match (addr,length) exactly? */
static bool dep_list_contains(const fw_dep_node_t *head,
                              uint16_t addr, uint8_t length)
{
  for (const fw_dep_node_t *d = head; d; d = d->next)
  {
    if (fw_dep_addr(d) == addr && fw_dep_len(d) == length)
      return true;
  }
  return false;
}

// match path if : PO==PO, PT==PT, dep_po range overlap in po, same for dep pt
// mutux should be free locked by caller here  !!!
static bool fw_entry_satisfies_announce(
    const fw_entry_t *e,
    const path_announce_hdr_t *hdr,
    const pa_uar_t *dep_po, const pa_uar_t *dep_pt,
    uint16_t self_addr, uint8_t self_len)
{
  // PO == PO, PT==PT
  if (!uar_equals(e->po_addr, e->po_range_length, hdr->po.addr, hdr->po.length))
    return false;
  if (!uar_equals(e->pt_addr, e->pt_range_length, hdr->pt.addr, hdr->pt.length))
    return false;

  // BOth bidir or not ?
  if ((hdr->bw_validated != 0) != (e->bw_path_validated != 0))
    return false;

  // for all dep we overlap, check if we are in path
  for (uint8_t i = 0; i < hdr->dep_pt_count; i++)
  {
    if (!uar_overlaps(self_addr, self_len,
                      dep_pt[i].addr, dep_pt[i].length))
      continue;
    if (!dep_list_contains(e->pt_dep_head,
                           dep_pt[i].addr, dep_pt[i].length))
      return false;
  }

  // same as above, but if bidir with PO
  if (hdr->bw_validated)
  {
    for (uint8_t i = 0; i < hdr->dep_po_count; i++)
    {
      if (!uar_overlaps(self_addr, self_len,
                        dep_po[i].addr, dep_po[i].length))
        continue;
      if (!dep_list_contains(e->po_dep_head,
                             dep_po[i].addr, dep_po[i].length))
        return false;
    }
  }

  return true;
}

// True if in PT/depPT, otr PO/DepPO and bidir path
static bool announce_concerns_us(const path_announce_hdr_t *hdr,
                                 const pa_uar_t *dep_po,
                                 const pa_uar_t *dep_pt,
                                 uint16_t self_addr, uint8_t self_len)
{
  if (uar_overlaps(self_addr, self_len, hdr->pt.addr, hdr->pt.length))
    return true;
  for (uint8_t i = 0; i < hdr->dep_pt_count; i++)
  {
    if (uar_overlaps(self_addr, self_len,
                     dep_pt[i].addr, dep_pt[i].length))
      return true;
  }
  if (hdr->bw_validated)
  {
    if (uar_overlaps(self_addr, self_len, hdr->po.addr, hdr->po.length))
      return true;
    for (uint8_t i = 0; i < hdr->dep_po_count; i++)
    {
      if (uar_overlaps(self_addr, self_len,
                       dep_po[i].addr, dep_po[i].length))
        return true;
    }
  }
  return false;
}

static void on_path_announce_server(esp_ble_mesh_model_t *model,
                                    esp_ble_mesh_msg_ctx_t *ctx,
                                    uint16_t length, const uint8_t *msg)
{
  if (length < PATH_ANNOUNCE_HDR_LEN)
  {
    ESP_LOGW(TAG, "PathAnnounce too short (%u)", length);
    return;
  }

  if (ctx->addr == unicast_addr)
  {
    return;
  }

  path_announce_hdr_t hdr;
  memcpy(&hdr, msg, PATH_ANNOUNCE_HDR_LEN);

  uint16_t expected = PATH_ANNOUNCE_HDR_LEN +
                      3 * (hdr.dep_po_count + hdr.dep_pt_count);
  if (length < expected)
  {
    ESP_LOGW(TAG, "PathAnnounce truncated (%u < %u)", length, expected);
    return;
  }

  const pa_uar_t *dep_po = (const pa_uar_t *)(msg + PATH_ANNOUNCE_HDR_LEN);
  const pa_uar_t *dep_pt = dep_po + hdr.dep_po_count;

  uint16_t self_addr;
  uint8_t self_len;
  get_self_uar(&self_addr, &self_len);

  if (!announce_concerns_us(&hdr, dep_po, dep_pt, self_addr, self_len))
  {
    ESP_LOGE(TAG, "PathAnnounce from 0x%04x: doesn't concern us, ignored",
             ctx->addr);
    return;
  }

  ESP_LOGI(TAG,
           "PathAnnounce from 0x%04x: PO=0x%04x+%u PT=0x%04x+%u bw=%u fwn=%u"
           "(po_deps=%u pt_deps=%u) — searching local table",
           ctx->addr, hdr.po.addr, hdr.po.length, hdr.pt.addr, hdr.pt.length,
           hdr.bw_validated, hdr.fwn, hdr.dep_po_count, hdr.dep_pt_count);

  struct bt_mesh_subnet *sub = bt_mesh_subnet_get(0);
  if (!sub)
    return;

  sys_slist_t *entries = bt_mesh_ext_sub_get_fwd_table_entries(sub);
  bt_mesh_mutex_t *mtx = bt_mesh_ext_sub_get_fwd_table_mutex(sub);

  bool matched = false;
  bt_mesh_mutex_lock(mtx);

  sys_snode_t *node;
  SYS_SLIST_FOR_EACH_NODE(entries, node)
  {
    if (fw_entry_satisfies_announce((const fw_entry_t *)node,
                                    &hdr, dep_po, dep_pt,
                                    self_addr, self_len))
    {
      matched = true;
      break;
    }
  }

  bt_mesh_mutex_unlock(mtx);

  if (matched)
  {
    ESP_LOGI(TAG, "  -> matching local fw entry found");
  }
  else
  {
    ESP_LOGE(TAG, "  -> NO matching local fw entry");
    if (is_df_activated)
    {
      send_path_alert(0xffff, hdr.po.addr, hdr.fwn);
    }
  }
}

static int path_announce_build(const fw_entry_t *e, path_announce_buf_t *out)
{
  uint8_t po_n = 0, pt_n = 0;
  for (const fw_dep_node_t *d = e->po_dep_head; d; d = d->next)
    po_n++;
  for (const fw_dep_node_t *d = e->pt_dep_head; d; d = d->next)
    pt_n++;

  if (po_n > PATH_ANNOUNCE_MAX_DEPS || pt_n > PATH_ANNOUNCE_MAX_DEPS)
  {
    return -1;
  }

  path_announce_hdr_t *hdr = (path_announce_hdr_t *)out->bytes;
  hdr->po.addr = e->po_addr;
  hdr->po.length = e->po_range_length;
  hdr->pt.addr = e->pt_addr;
  hdr->pt.length = e->pt_range_length;
  hdr->bw_validated = (e->bw_path_validated != 0) ? 1 : 0;
  hdr->dep_po_count = po_n;
  hdr->dep_pt_count = pt_n;
  hdr->fwn = e->forward_number;

  uint8_t *w = out->bytes + PATH_ANNOUNCE_HDR_LEN;

  for (const fw_dep_node_t *d = e->po_dep_head; d; d = d->next)
  {
    pa_uar_t u = {.addr = fw_dep_addr(d), .length = fw_dep_len(d)};
    memcpy(w, &u, sizeof u);
    w += sizeof u;
  }
  for (const fw_dep_node_t *d = e->pt_dep_head; d; d = d->next)
  {
    pa_uar_t u = {.addr = fw_dep_addr(d), .length = fw_dep_len(d)};
    memcpy(w, &u, sizeof u);
    w += sizeof u;
  }

  out->len = (uint16_t)(w - out->bytes);
  return 0;
}

static announce_slot_t g_announce_slots[MAX_PENDING_ANNOUNCES];
static SemaphoreHandle_t g_announce_slots_mtx = NULL;

static void announce_slots_init_once(void)
{
  if (!g_announce_slots_mtx)
  {
    g_announce_slots_mtx = xSemaphoreCreateMutex();
  }
}

static void do_announce_now(uint16_t po_addr, uint8_t forward_number)
{
  struct bt_mesh_subnet *sub = bt_mesh_subnet_get(0);
  if (!sub)
    return;

  sys_slist_t *entries = bt_mesh_ext_sub_get_fwd_table_entries(sub);
  bt_mesh_mutex_t *mtx = bt_mesh_ext_sub_get_fwd_table_mutex(sub);

  path_announce_buf_t buf;
  bool built = false;
  bool gated_out = false;

  uint16_t self_addr;
  uint8_t self_len;
  get_self_uar(&self_addr, &self_len);

  bt_mesh_mutex_lock(mtx);
  sys_snode_t *node;
  SYS_SLIST_FOR_EACH_NODE(entries, node)
  {
    const fw_entry_t *e = (const fw_entry_t *)node;
    if (e->po_addr == po_addr && e->forward_number == forward_number)
    {
      // announce only if we are PO, or PT and bidir
      bool in_po = uar_overlaps(self_addr, self_len,
                                e->po_addr, e->po_range_length);
      bool in_pt = uar_overlaps(self_addr, self_len,
                                e->pt_addr, e->pt_range_length);

      if (!(in_po || (e->bw_path_validated && in_pt)))
      {
        gated_out = true;
        ESP_LOGI(TAG,
                 "announce: gated out (PO=0x%04x+%u PT=0x%04x+%u bw=%u, "
                 "self=0x%04x+%u)",
                 e->po_addr, e->po_range_length,
                 e->pt_addr, e->pt_range_length,
                 e->bw_path_validated, self_addr, self_len);
        break;
      }

      built = (path_announce_build(e, &buf) == 0);
      break;
    }
  }
  bt_mesh_mutex_unlock(mtx);

  if (gated_out)
    return;

  if (!built)
  {
    ESP_LOGW(TAG, "announce: entry (PO=0x%04x fwd#=%u) not found or build failed",
             po_addr, forward_number);
    return;
  }

  esp_err_t err = client_broadcast(
      ESP_BLE_MESH_VND_MODEL_OP_PATH_ANNOUNCE, buf.bytes, buf.len);

  if (err)
  {
    ESP_LOGE(TAG, "PathAnnounce send failed: %d", err);
  }
  else
  {
    ESP_LOGE(TAG, "PathAnnounce sent for PO=0x%04x fwd#=%u (%u bytes)",
             po_addr, forward_number, buf.len);
  }
}

/* Each worker is paired with a slot index passed via task arg. */
static void announce_worker(void *arg)
{
  int idx = (int)(intptr_t)arg;
  ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

  /* Snapshot the parameters under the mutex so the timer cb can't race us. */
  uint16_t po;
  uint8_t fwd;
  xSemaphoreTake(g_announce_slots_mtx, portMAX_DELAY);
  po = g_announce_slots[idx].po;
  fwd = g_announce_slots[idx].fwd;
  xSemaphoreGive(g_announce_slots_mtx);

  do_announce_now(po, fwd);

  /* Free the slot. */
  xSemaphoreTake(g_announce_slots_mtx, portMAX_DELAY);
  g_announce_slots[idx].task_handle = NULL;
  xSemaphoreGive(g_announce_slots_mtx);

  vTaskDelete(NULL);
}

static void announce_timer_cb(TimerHandle_t t)
{
  int idx = (int)(intptr_t)pvTimerGetTimerID(t);

  TaskHandle_t th = NULL;
  xSemaphoreTake(g_announce_slots_mtx, portMAX_DELAY);
  th = g_announce_slots[idx].task_handle;
  g_announce_slots[idx].timer = NULL;
  xSemaphoreGive(g_announce_slots_mtx);

  if (th)
  {
    xTaskNotifyGive(th);
  }
  xTimerDelete(t, 0);
}

/* Schedule a PathAnnounce for the given (PO, fwd#), delay_ms later. */
void send_path_announce_once(uint16_t po_addr, uint8_t forward_number,
                             uint32_t delay_ms)
{
  announce_slots_init_once();

  int idx = -1;
  xSemaphoreTake(g_announce_slots_mtx, portMAX_DELAY);
  for (int i = 0; i < MAX_PENDING_ANNOUNCES; i++)
  {
    if (g_announce_slots[i].task_handle == NULL)
    {
      idx = i;
      g_announce_slots[i].po = po_addr;
      g_announce_slots[i].fwd = forward_number;
      break;
    }
  }
  xSemaphoreGive(g_announce_slots_mtx);

  if (idx < 0)
  {
    ESP_LOGW(TAG, "announce: all %d slots busy, dropping (PO=0x%04x fwd#=%u)",
             MAX_PENDING_ANNOUNCES, po_addr, forward_number);
    return;
  }

  TaskHandle_t th = NULL;
  char name[8];
  snprintf(name, sizeof(name), "pa_w%d", idx);
  xTaskCreate(announce_worker, name,
              4096, (void *)(intptr_t)idx,
              tskIDLE_PRIORITY + 2, &th);

  TimerHandle_t tm = xTimerCreate("pa_timer",
                                  pdMS_TO_TICKS(delay_ms),
                                  pdFALSE,
                                  (void *)(intptr_t)idx,
                                  announce_timer_cb);

  xSemaphoreTake(g_announce_slots_mtx, portMAX_DELAY);
  g_announce_slots[idx].task_handle = th;
  g_announce_slots[idx].timer = tm;
  xSemaphoreGive(g_announce_slots_mtx);

  xTimerStart(tm, 0);

  ESP_LOGI(TAG, "scheduled PathAnnounce[slot=%d] PO=0x%04x fwd#=%u in %" PRIu32 " ms",
           idx, po_addr, forward_number, delay_ms);
}

static void example_ble_mesh_directed_forwarding_server_cb(
    esp_ble_mesh_df_server_cb_event_t event,
    esp_ble_mesh_df_server_cb_param_t *param)
{
  esp_ble_mesh_df_server_table_change_t change;
  esp_ble_mesh_uar_t path_origin;
  esp_ble_mesh_uar_t path_target;
  memset(&change, 0, sizeof(esp_ble_mesh_df_server_table_change_t));

  if (event == ESP_BLE_MESH_DF_SERVER_TABLE_CHANGE_EVT)
  {
    memcpy(&change, &param->value.table_change,
           sizeof(esp_ble_mesh_df_server_table_change_t));

    switch (change.action)
    {
    case ESP_BLE_MESH_DF_TABLE_ADD:
    {
      memcpy(&path_origin,
             &change.df_table_info.df_table_entry_add_remove.path_origin,
             sizeof(path_origin));
      memcpy(&path_target,
             &change.df_table_info.df_table_entry_add_remove.path_target,
             sizeof(path_target));
      ESP_LOGI(TAG, "Established a path from 0x%04x to 0x%04x",
               path_origin.range_start, path_target.range_start);

      if (path_target.range_start == unicast_addr)
      {
        blink(YELLOW);
      }
      else
      {
        blink(PINK);
      }

      // sending path announce (patch model)
      // send_path_announce(path_origin.range_start, path_target.range_start);
      //  fw_table_probe();
      fw_table_probe_once(1000);

      // UNCOMMENT FOR COUNTERMEASURE
      uint8_t fwn = change.df_table_info.df_table_entry_add_remove.forward_number;
      send_path_announce_once(path_origin.range_start, fwn, 3000);
    }
    break;
    case ESP_BLE_MESH_DF_TABLE_REMOVE:
    {
      memcpy(&path_origin,
             &change.df_table_info.df_table_entry_add_remove.path_origin,
             sizeof(path_origin));
      memcpy(&path_target,
             &change.df_table_info.df_table_entry_add_remove.path_target,
             sizeof(path_target));
      ESP_LOGI(TAG, "Remove a path from 0x%04x to 0x%04x",
               path_origin.range_start, path_target.range_start);

      /*remove_fw_table_entry(
          change.df_table_info.df_table_entry_add_remove.forward_number,
          path_origin);
          */
    }
    break;
    default:
      ESP_LOGW(TAG, "Unknown action in DF CB %d", change.action);
    }
  }

  return;
}

static void on_path_alert_server(esp_ble_mesh_msg_ctx_t *ctx,
                                 uint16_t length, const uint8_t *msg)
{
  if (length < PATH_ALERT_MSG_LEN)
  {
    return;
  }
  path_alert_msg_t a;
  memcpy(&a, msg, PATH_ALERT_MSG_LEN);
  ESP_LOGI(TAG, "PathAlert from 0x%04x:, PO=0x%04x, FWN=%u", ctx->addr, a.po, a.fwn);
  if (is_df_activated)
  {
    blink(BLUE);
    disable_df();
  }
}

// callback pour patch model server
static void app_vendor_model_cb(esp_ble_mesh_model_cb_event_t event,
                                esp_ble_mesh_model_cb_param_t *param)
{
  switch (event)
  {
  case ESP_BLE_MESH_MODEL_OPERATION_EVT:
    esp_ble_mesh_model_t *m = param->model_operation.model;

    switch (param->model_operation.opcode)
    {
    case ESP_BLE_MESH_VND_MODEL_OP_PATH_ANNOUNCE:
      on_path_announce_server(m, param->model_operation.ctx,
                              param->model_operation.length,
                              param->model_operation.msg);
      break;
    case ESP_BLE_MESH_VND_MODEL_OP_PATH_ALERT:
      on_path_alert_server(param->model_operation.ctx,
                           param->model_operation.length,
                           param->model_operation.msg);
      break;
    default:
      ESP_LOGW(TAG, "Unhandled vendor opcode 0x%06" PRIx32,
               param->model_operation.opcode);
      break;
    }
    break;

  case ESP_BLE_MESH_MODEL_SEND_COMP_EVT:
    if (param->model_send_comp.err_code)
    {
      ESP_LOGE(TAG, "Send failed, opcode 0x%06" PRIx32,
               param->model_send_comp.opcode);
    }
    break;

  case ESP_BLE_MESH_MODEL_PUBLISH_COMP_EVT:
    if (param->model_publish_comp.err_code)
    {
      ESP_LOGE(TAG, "Publish failed");
    }
    break;

  default:
    break;
  }
}

void bt_mesh_set_seq(uint32_t seq) { bt_mesh_test_set_seq(seq); }

// Provision button clicked on the web page
int ble_mesh_provision(uint16_t addr)
{
  int err;

  /* Deinit BLE mesh Subsystem */

  /*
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

  */

  // if unicast addr is 0, normal provisioning
  if (addr == 0)
  {
    err = esp_ble_mesh_node_prov_enable(
        (esp_ble_mesh_prov_bearer_t)(ESP_BLE_MESH_PROV_ADV |
                                     ESP_BLE_MESH_PROV_GATT));
  }

  else
  {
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

  if (err != ESP_OK)
  {
    ESP_LOGE(TAG, "Failed to enable mesh node (err %d)", err);
    return err;
  }
  // Set the BD addr to AA:AA:AA:AA:AA:UNICAST_ADDR
  uint8_t address[] = {addr, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA};
  set_bd_addr(address);
  ESP_LOGI(TAG, "BLE Mesh Node initialized");

  struct bt_mesh_subnet *sub = bt_mesh_subnet_get(0);
  err = bt_mesh_directed_forwarding_sub_init(sub);
  if (err != ESP_OK)
  {
    ESP_LOGE(TAG, "Failed to init DF (err %d)", err);
    return err;
  }

  err = esp_ble_mesh_node_bind_app_key_to_local_model(
      esp_ble_mesh_get_primary_element_address(), ESP_BLE_MESH_CID_NVAL,
      ESP_BLE_MESH_MODEL_ID_CONFIG_SRV, 0);
  if (err != ESP_OK)
  {
    ESP_LOGE(TAG, "Provisioner bind local model appkey failed %d", err);
    return 0;
  }
  err = esp_ble_mesh_node_bind_app_key_to_local_model(
      esp_ble_mesh_get_primary_element_address(), CID_ESP,
      ESP_BLE_MESH_VND_MODEL_ID_PATCH_SRV, 0);
  if (err != ESP_OK)
  {
    ESP_LOGE(TAG, "Provisioner bind local model appkey failed %d", err);
    return 0;
  }
  err = esp_ble_mesh_node_bind_app_key_to_local_model(
      esp_ble_mesh_get_primary_element_address(), CID_ESP,
      ESP_BLE_MESH_VND_MODEL_ID_PATCH_CLI, 0);
  if (err != ESP_OK)
  {
    ESP_LOGE(TAG, "Provisioner bind local model appkey failed %d", err);
    return 0;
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
void ble_mesh_set_topology(topology_t type)
{
  if (type == GRID)
  {
    reset_whitelist();
    // const int GRID_SIZE = 5;
    const int GRID_SIZE = 4;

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
    for (int i = 0; i < 8; i++)
    {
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

    uint8_t addressx[] = {0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xFF}; // for testing, all nodes have it
    update_whitelist_int(addressx);
  }
  else
  {
    reset_whitelist();
    uint8_t address1[] = {0xAA, 0xAA, 0xAA, 0xAA, 0xAA, unicast_addr - 1};
    uint8_t address2[] = {0xAA, 0xAA, 0xAA, 0xAA, 0xAA, unicast_addr + 1};
    ESP_LOGI(TAG, "SET TOPOLOGY TO LINEAR");
    update_whitelist_int(address1);
    update_whitelist_int(address2);
  }
}

void enable_df()
{
  xTaskCreate(example_ble_mesh_send_directed_forwarding_srv_control_set_enable,
              "df_set", 2048, NULL, 10, NULL);
  // struct bt_mesh_subnet *sub = bt_mesh_subnet_get(0);
  // if (!sub)
  //{
  // ESP_LOGW(TAG, "disable_df: no subnet, t'as foutu quoi Elies ?");
  // return;
  //}
  // bt_mesh_ext_sub_set_directed_forwarding(sub, 1);
  is_df_activated = true;
}

void disable_df()
{
  // xTaskCreate(example_ble_mesh_send_directed_forwarding_srv_control_set_disable,
  //"df_set", 2048, NULL, 10, NULL);
  struct bt_mesh_subnet *sub = bt_mesh_subnet_get(0);
  if (!sub)
  {
    ESP_LOGW(TAG, "disable_df: no subnet, t'as foutu quoi Elies ?");
    return;
  }
  bt_mesh_ext_sub_set_directed_forwarding(sub, 0);
  is_df_activated = false;
}

esp_err_t ble_mesh_init(void)
{
  esp_err_t err = ESP_OK;

  esp_ble_mesh_register_prov_callback(example_ble_mesh_provisioning_cb);
  esp_ble_mesh_register_config_server_callback(
      example_ble_mesh_config_server_cb);
  esp_ble_mesh_register_generic_server_callback(
      example_ble_mesh_generic_server_cb);
  esp_ble_mesh_register_generic_client_callback(
      example_ble_mesh_generic_client_cb);
  esp_ble_mesh_register_df_server_callback(
      example_ble_mesh_directed_forwarding_server_cb);
  esp_ble_mesh_register_custom_model_callback(app_vendor_model_cb);

  err = esp_ble_mesh_init(&provision, &composition);
  if (err != ESP_OK)
  {
    ESP_LOGE(TAG, "Failed to initialize mesh stack (err %d)", err);
    return err;
  }

  err = esp_ble_mesh_client_model_init(&vendor_patch_models[1]);
  if (err != ESP_OK)
  {
    ESP_LOGE(TAG, "Failed to init vendor patch client (err %d)", err);
    return err;
  }
  ble_mesh_provision(unicast_addr);

  ble_mesh_set_topology(GRID);
  // send_path_announce(0x0001, 0x0002);
  return err;
}
