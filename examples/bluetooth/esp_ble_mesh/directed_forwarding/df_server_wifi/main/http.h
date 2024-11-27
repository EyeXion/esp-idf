#ifndef _HTTP_MESH_H_
#define _HTTP_MESH_H_

#include "esp_event.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"

#include "esp_netif.h"
#include "esp_wifi.h"
#include <sys/param.h>

#include "esp_log.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include <esp_http_server.h>
#include "protocol_examples_utils.h"

/* The event group allows multiple bits for each event, but we only care about
 * two events:
 * - we are connected to the AP with an IP
 * - we failed to connect after the maximum amount of retries */
#define WIFI_CONNECTED_BIT BIT0
#define WIFI_FAIL_BIT BIT1

#define EXAMPLE_ESP_WIFI_SSID "AndroidAP_7287"
#define EXAMPLE_ESP_WIFI_PASS "patate31"
#define EXAMPLE_ESP_MAXIMUM_RETRY 0x05

#define ESP_WIFI_SCAN_AUTH_MODE_THRESHOLD WIFI_AUTH_WPA2_PSK

void wifi_init_sta(void);

httpd_handle_t start_webserver(void);

#endif /* _HTTM_MESH_H_ */
