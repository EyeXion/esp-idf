#ifndef _ESP_BLE_MESH_VENDOR_MODEL_API_H_
#define _ESP_BLE_MESH_VENDOR_MODEL_API_H_

#include <stdint.h>
#include "esp_ble_mesh_defs.h"

#define CID_ESP 0x02E5

#define ESP_BLE_MESH_VND_MODEL_ID_PATCH_SRV 0x0000
#define ESP_BLE_MESH_VND_MODEL_ID_PATCH_CLI 0x0001

#define ESP_BLE_MESH_VND_MODEL_OP_PATH_ANNOUNCE \
    ESP_BLE_MESH_MODEL_OP_3(0x00, CID_ESP)
#define ESP_BLE_MESH_VND_MODEL_OP_PATH_ALERT \
    ESP_BLE_MESH_MODEL_OP_3(0x01, CID_ESP)

// pathannounce uar format, plus simple que la spec c'est relou sinon hein, pas de length present en gros
typedef struct __attribute__((packed))
{
    uint16_t addr;
    uint8_t length;
} pa_uar_t;

// max list de dep nodes dans un paquet
#define PATH_ANNOUNCE_MAX_DEPS 8

typedef struct __attribute__((packed))
{
    pa_uar_t po;
    pa_uar_t pt;
    uint8_t bw_validated;
    uint8_t dep_po_count;
    uint8_t dep_pt_count;
    uint8_t fwn;
    // attention, ajout des list de dep après !
} path_announce_hdr_t;

typedef struct __attribute__((packed))
{
    uint16_t po;
    uint8_t fwn;
} path_alert_msg_t;

#define PATH_ALERT_MSG_LEN (sizeof(path_alert_msg_t))
#define PATH_ANNOUNCE_HDR_LEN (sizeof(path_announce_hdr_t)) 
#define PATH_ANNOUNCE_MIN_LEN PATH_ANNOUNCE_HDR_LEN
#define PATH_ANNOUNCE_MAX_LEN (PATH_ANNOUNCE_HDR_LEN + \
                               3 * 2 * PATH_ANNOUNCE_MAX_DEPS)

typedef struct
{
    uint32_t rx_count;
    uint16_t last_po_address;
    uint16_t last_pt_address;
} vendor_patch_server_t;

#define VND_PATCH_MODEL_COUNT 2
extern esp_ble_mesh_model_t vendor_patch_models[VND_PATCH_MODEL_COUNT];

#endif