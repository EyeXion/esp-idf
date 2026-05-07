#include <string.h>
#include <inttypes.h>

#include "esp_log.h"
#include "esp_ble_mesh_defs.h"
#include "esp_ble_mesh_common_api.h"
#include "esp_ble_mesh_networking_api.h"

#include "vendor_patch_model.h"

// Server
//  voir code fast prov, me suis inspiré de ça, exemple vendor model est nul ?


// en gros instruction -> sa taille de payload
/*
static esp_ble_mesh_model_op_t vnd_patch_srv_op[] = {
    ESP_BLE_MESH_MODEL_OP(ESP_BLE_MESH_VND_MODEL_OP_PATH_ANNOUNCE,
                          PATH_ANNOUNCE_MSG_LEN),
    ESP_BLE_MESH_MODEL_OP(ESP_BLE_MESH_VND_MODEL_OP_PATH_ALERT,
                          PATH_ALERT_MSG_LEN),
    ESP_BLE_MESH_MODEL_OP_END,
};
*/

static esp_ble_mesh_model_op_t vnd_patch_srv_op[] = {
    ESP_BLE_MESH_MODEL_OP(ESP_BLE_MESH_VND_MODEL_OP_PATH_ANNOUNCE,
                          PATH_ANNOUNCE_MIN_LEN),
    ESP_BLE_MESH_MODEL_OP(ESP_BLE_MESH_VND_MODEL_OP_PATH_ALERT,
                          PATH_ALERT_MSG_LEN),
    ESP_BLE_MESH_MODEL_OP_END,
};

// instance du user data server
static vendor_patch_server_t vnd_patch_server = {
    .rx_count = 0,
    .last_po_address = 0,
    .last_pt_address = 0,
};

// Client

// placeholders here, sinon ça plante mdr
static esp_ble_mesh_model_op_t vnd_patch_cli_op[] = {
    ESP_BLE_MESH_MODEL_OP(ESP_BLE_MESH_VND_MODEL_OP_PATH_ALERT,
                          PATH_ALERT_MSG_LEN),
    ESP_BLE_MESH_MODEL_OP_END,
};

static const esp_ble_mesh_client_op_pair_t vnd_patch_cli_op_pair[] = {
    {ESP_BLE_MESH_VND_MODEL_OP_PATH_ANNOUNCE,
     ESP_BLE_MESH_VND_MODEL_OP_PATH_ALERT},
};

// user data client, même que fast prov pour voir si ça marche ?
static esp_ble_mesh_client_t vnd_patch_client = {
    .op_pair_size = ARRAY_SIZE(vnd_patch_cli_op_pair),
    .op_pair = vnd_patch_cli_op_pair,
};

const esp_ble_mesh_model_t vendor_patch_server_model = ESP_BLE_MESH_VENDOR_MODEL(CID_ESP, ESP_BLE_MESH_VND_MODEL_ID_PATCH_SRV, vnd_patch_srv_op, NULL, &vnd_patch_server);
const esp_ble_mesh_model_t vendor_patch_cli_model = ESP_BLE_MESH_VENDOR_MODEL(CID_ESP, ESP_BLE_MESH_VND_MODEL_ID_PATCH_CLI, vnd_patch_cli_op, NULL, &vnd_patch_client);

esp_ble_mesh_model_t vendor_patch_models[] = {vendor_patch_server_model, vendor_patch_cli_model};