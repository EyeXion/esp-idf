#include "http.h"
#include "board.h"
#include "mesh.h"
#include <locale.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

/** WIFI CONF **/

/* FreeRTOS event group to signal when we are connected*/
static EventGroupHandle_t s_wifi_event_group;
static int s_retry_num = 0;
/* Header of web page that doesnt change */
static char *web_page_header = NULL;

static void event_handler(void *arg, esp_event_base_t event_base,
                          int32_t event_id, void *event_data) {
  if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
    esp_wifi_connect();
  } else if (event_base == WIFI_EVENT &&
             event_id == WIFI_EVENT_STA_DISCONNECTED) {
    if (s_retry_num < EXAMPLE_ESP_MAXIMUM_RETRY) {
      esp_wifi_connect();
      s_retry_num++;
      ESP_LOGI(TAG, "retry to connect to the AP");
    } else {
      xEventGroupSetBits(s_wifi_event_group, WIFI_FAIL_BIT);
    }
    ESP_LOGI(TAG, "connect to the AP fail");
  } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
    ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
    ESP_LOGI(TAG, "got ip:" IPSTR, IP2STR(&event->ip_info.ip));
    s_retry_num = 0;
    xEventGroupSetBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
  }
}

static void generate_web_page_header(void) {
  // Get unicast addr
  char unicast_addr_fs[] = "<h1>UNICAST ADDR : 0x%04X</h1>";
  int unicast_addr_len = strlen(unicast_addr_fs) + 4;
  char unicast_addr_html[unicast_addr_len + 1];
  snprintf(unicast_addr_html, unicast_addr_len + 1, unicast_addr_fs,
           unicast_addr);

  // Auto-provisioning form
  char provisioning_form[] =
      "<form action='/provision' method='get'>"
      "<label for='addr'>Unicast Addr (hex) :</label>"
      "<input type='text' id='addr' name='addr' value='0'>"
      "<input type='submit' value='Auto-Provision (normal prov if 0)'>"
      "</form>";

  // Form to set the sequence number
  char seq_num_form[] =
      "<form action='/seqnum' method='get'>"
      "<label for='seq'>Sequence Number:</label>"
      "<input type='text' id='seq' name='seq' value='0'>"
      "<input type='submit' value='Set Sequence Number (hex)'>"
      "</form>";

  // Form for onoff
  char onoff_form[] =
      "<form action='/onoff_df' method='GET'><label "
      "for='destination'>Destination:</label><input type='text' "
      "id='destination' name='dest' placeholder='Enter "
      "destination'><label for='on'>ON</label><input type='radio' "
      "id='on' name='onoff' value='1' checked><label "
      "for='off'>OFF</label><input type='radio' id='off' name='onoff' "
      "value='0'><button type='submit'>SEND ON/OFF DF</button><button "
      "formaction='/onoff_mf' type='submit'>SEND ON/OFF MF</button></form>";

  // Form for whitelist
  char wl_form[] =
      "<form action='/add_wl' method='get'><label for='bda'>Enter BDA "
      "Address:</label><input type='text' id='bda' name='addr' "
      "placeholder='AA:BB:CC:DD:EE:FF' required "
      "pattern='^([0-9A-Fa-f]{2}[:]){5}([0-9A-Fa-f]{2})$' title='Enter a "
      "valid BDA address format (AA:BB:CC:DD:EE:FF)'><input type='submit' "
      "value='ADD TO WHITELIST'></form>";

  // Auto-provisioning form
  char topology_form[] =
      "<form action='/topology' method='GET'>"
      "<label for='type'>Topology:</label>"
      "    <label>"
      "        <input type='radio' name='type' value='0' required>"
      "        LINEAR"
      "    </label>"
      "    <label>"
      "        <input type='radio' name='type' value='1'>"
      "        GRID"
      "    </label>"
      "    <button type='submit'>Submit topology</button>"
      "</form>";

  // blink

  char blink_button[] = "<a href='/blink'><button>LED BLINK</button></a>";
  char sec_beacon_button[] =
      "<a href='/sec_net_beacon'><button>SEND SEC NET BEACON</button></a>";
  char auto_test_button[] =
      "<a href='/auto_test'><button>AUTO_TEST</button></a>";

  char net_key_update_form[] =
      "<form action='/net_key_update' method='get'>"
      "<label for='net'>Net Key Update</label>"
      "<input type='text' id='net' name='dest' value='0'>"
      "<button type='submit' formaction='/net_key_update_df'>Net Key Update "
      "(DF)</button>"
      "<button type='submit' formaction='/net_key_update_mf'>Net Key Update "
      "(MF)</button>"
      "</form>";

  // assemble
  int web_page_header_len =
      strlen(unicast_addr_html) + strlen(seq_num_form) +
      strlen(provisioning_form) + strlen(onoff_form) + strlen(wl_form) +
      strlen(topology_form) + strlen(blink_button) + strlen(auto_test_button) +
      strlen(net_key_update_form) + strlen(sec_beacon_button);
  if (web_page_header == NULL) {
    web_page_header = (char *)malloc(web_page_header_len + 1);
  }

  snprintf(web_page_header, web_page_header_len + 1, "%s%s%s%s%s%s%s%s%s%s",
           unicast_addr_html, provisioning_form, seq_num_form, onoff_form,
           wl_form, topology_form, blink_button, sec_beacon_button,
           auto_test_button, net_key_update_form);
}

static char *get_main_page(void) {

  if (web_page_header == NULL) {
    generate_web_page_header();
  }

  // Get forwarding table content
  size_t size = 1024; // Initial buffer size
  char *fw_html = malloc(size);
  strcpy(fw_html, "<table border=\"1\">");
  strcat(fw_html, "<tr><th>Path Origin</th><th>Origin Length</th><th>Path "
                  "Target</th><th>Target Length</th><th>Backward Path "
                  "Validated</th><th>Forward Number</th><th>Lane "
                  "Counter</th></tr>");

  forwarding_table_t *current = fw_table;
  while (current != NULL) {
    /*
    // Format a new row for the current entry
    // Generate list of dependent nodes
    size_t size_dep_origin = 128;
    char *dep_origin_html = (char *)malloc(size_dep_origin);
    strcpy(dep_origin_html, "<ul>");

    for (int i = 0; i < current->entry.dep_origin_num; i++) {
      char dep_origin_row[64];
      snprintf(dep_origin_row, sizeof(dep_origin_row), "<li>0x%04X, %d</li>",
               current->entry.dep_origin_data[i].range_start,
               current->entry.dep_origin_data[i].range_length);

      // Check if we need to expand the HTML buffer
      if (strlen(dep_origin_html) + strlen(dep_origin_row) >= size_dep_origin) {
        size_dep_origin *= 2; // Double the size
        dep_origin_html = realloc(dep_origin_html, size_dep_origin);
      }
      strcat(dep_origin_html, dep_origin_row);
    }
    strcat(dep_origin_html, "</ul>");

    // Generate list of dependent nodes
    size_t size_dep_target = 128;
    char *dep_target_html = (char *)malloc(size_dep_target);
    strcpy(dep_target_html, "<ul>");

    for (int i = 0; i < current->entry.dep_target_num; i++) {
      char dep_target_row[64];
      snprintf(dep_target_row, sizeof(dep_target_row), "<li>0x%04X, %d</li>",
               current->entry.dep_target_data[i].range_start,
               current->entry.dep_target_data[i].range_length);

      // Check if we need to expand the HTML buffer
      if (strlen(dep_target_html) + strlen(dep_target_row) >= size_dep_target) {
        size_dep_target *= 2; // Double the size
        dep_target_html = realloc(dep_target_html, size_dep_target);
      }
      strcat(dep_target_html, dep_target_row);
    }

    strcat(dep_target_html, "</ul>");
    */
    char row[512]; // Temporary buffer for each row
    snprintf(row, sizeof(row),
             "<tr><td>0x%04X</td><td>%u</td><td>0x%04X</td><td>%u</td><td>%u</"
             "td><td>%u</td><td>%u</td></tr>",
             current->entry.path_origin.range_start,
             current->entry.path_origin.range_length,
             current->entry.path_target.range_start,
             current->entry.path_target.range_length,
             current->entry.bw_path_validate, current->entry.forward_number,
             current->entry.lane_counter);

    // free(dep_target_html);
    // free(dep_origin_html);

    // Check if we need to expand the HTML buffer
    if (strlen(fw_html) + strlen(row) >= size) {
      size *= 2; // Double the size
      fw_html = realloc(fw_html, size);
    }

    strcat(fw_html, row);    // Append the new row to the HTML string
    current = current->next; // Move to the next entry
  }

  strcat(fw_html, "</table>"); // Close the table tag

  // Get whitelist content
  size_t size_wl = 128;
  char *wl_html = malloc(size_wl);
  strcpy(wl_html, "<table border=\"1\">");
  strcat(wl_html, "<tr><th>WHITELIST <a "
                  "href='/reset_wl'><button>RESET</button></a></th></tr>");

  for (int i = 0; i < bda_whitelist_len; i++) {
    char row[256]; // Temporary buffer for each row
    snprintf(row, sizeof(row),
             "<tr><td>%s</td><td><a "
             "href='/remove_wl?index=%d'><button>X</button></a></td></tr>",
             bda_whitelist[i], i);
    // Check if we need to expand the HTML buffer
    if (strlen(wl_html) + strlen(row) >= size_wl) {
      size_wl *= 2; // Double the size
      wl_html = realloc(wl_html, size_wl);
    }

    strcat(wl_html, row); // Append the new row to the HTML string
  }

  strcat(wl_html, "</table>"); // Close the table tag

  // Get Last Messages received
  size_t size_msgs = 64;
  char *msgs_html = malloc(size_msgs);
  strcpy(msgs_html, "<table border=\"1\">");
  strcat(msgs_html, "<tr><th>MESSAGES</th></tr>");

  for (int i = onoff_msgs_len; i > 0; i--) {
    char row[128]; // Temporary buffer for each row
    snprintf(row, sizeof(row), "<tr><td>%s</td></tr>", onoff_msgs[i - 1]);
    // Check if we need to expand the HTML buffer
    if (strlen(msgs_html) + strlen(row) >= size_msgs) {
      size_msgs *= 2; // Double the size
      msgs_html = realloc(msgs_html, size_msgs);
    }

    strcat(msgs_html, row); // Append the new row to the HTML string
  }

  strcat(msgs_html, "</table>"); // Close the table tag

  // Reachable nodes
  size_t size_reach = 128;
  char *reach_html = malloc(size_reach);
  strcpy(reach_html, "<table border=\"1\">");
  strcat(reach_html, "<tr><th>ADDRESSES <a "
                     "href='/reset_reachable'><button>RESET</button></a></"
                     "th><th>IS_REACHABLE</th></tr>");

  int total_reachable = 0;
  for (int i = 0; i < table->size; i++) {
    char row[64]; // Temporary buffer for each row
    if (table->entries[i].reachable) {
      total_reachable++;
    }
    snprintf(row, sizeof(row), "<tr><td>0x%x</td><td>%d</td></tr>",
             table->entries[i].address, table->entries[i].reachable);
    // Check if we need to expand the HTML buffer
    if (strlen(reach_html) + strlen(row) >= size_reach) {
      size_reach *= 2; // Double the size
      reach_html = realloc(reach_html, size_reach);
    }

    strcat(reach_html, row); // Append the new row to the HTML string
  }

  size_reach += 128;
  reach_html = realloc(reach_html, size_reach);

  strcat(reach_html, "</table>"); // Close the table tag
  char total_reach[64];
  snprintf(total_reach, sizeof(total_reach), "TOTAL : %d, REACHABLE : %d",
           table->size, total_reachable);
  strcat(reach_html, total_reach);

  // assemble final response
  int resp_html_len = strlen(web_page_header) + strlen(fw_html) +
                      strlen(wl_html) + strlen(msgs_html) + strlen(reach_html);
  char *resp_html = (char *)malloc(resp_html_len + 1);
  snprintf(resp_html, resp_html_len + 1, "%s%s%s%s%s", web_page_header, wl_html,
           fw_html, msgs_html, reach_html);

  free(fw_html);
  free(wl_html);
  free(msgs_html);
  free(reach_html);
  return resp_html;
}

void wifi_init_sta(void) {
  s_wifi_event_group = xEventGroupCreate();

  ESP_ERROR_CHECK(esp_netif_init());

  ESP_ERROR_CHECK(esp_event_loop_create_default());
  esp_netif_create_default_wifi_sta();

  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  ESP_ERROR_CHECK(esp_wifi_init(&cfg));

  esp_event_handler_instance_t instance_any_id;
  esp_event_handler_instance_t instance_got_ip;
  ESP_ERROR_CHECK(esp_event_handler_instance_register(
      WIFI_EVENT, ESP_EVENT_ANY_ID, &event_handler, NULL, &instance_any_id));
  ESP_ERROR_CHECK(esp_event_handler_instance_register(
      IP_EVENT, IP_EVENT_STA_GOT_IP, &event_handler, NULL, &instance_got_ip));

  wifi_config_t wifi_config = {
      .sta =
          {
              .ssid = EXAMPLE_ESP_WIFI_SSID,
              .password = EXAMPLE_ESP_WIFI_PASS,
              /* Authmode threshold resets to WPA2 as default if password
               * matches WPA2 standards (pasword len => 8). If you want to
               * connect the device to deprecated WEP/WPA networks, Please set
               * the threshold value to WIFI_AUTH_WEP/WIFI_AUTH_WPA_PSK and set
               * the password with length and format matching to
               * WIFI_AUTH_WEP/WIFI_AUTH_WPA_PSK standards.
               */
              .threshold.authmode = ESP_WIFI_SCAN_AUTH_MODE_THRESHOLD,
              .sae_pwe_h2e = WPA3_SAE_PWE_BOTH,
          },
  };
  ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
  ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config));
  ESP_ERROR_CHECK(esp_wifi_start());

  ESP_LOGI(TAG, "wifi_init_sta finished.");

  /* Waiting until either the connection is established (WIFI_CONNECTED_BIT) or
   * connection failed for the maximum number of re-tries (WIFI_FAIL_BIT). The
   * bits are set by event_handler() (see above) */
  EventBits_t bits = xEventGroupWaitBits(s_wifi_event_group,
                                         WIFI_CONNECTED_BIT | WIFI_FAIL_BIT,
                                         pdFALSE, pdFALSE, portMAX_DELAY);

  /* xEventGroupWaitBits() returns the bits before the call returned, hence we
   * can test which event actually happened. */
  if (bits & WIFI_CONNECTED_BIT) {
    ESP_LOGI(TAG, "connected to ap SSID:%s password:%s", EXAMPLE_ESP_WIFI_SSID,
             EXAMPLE_ESP_WIFI_PASS);
  } else if (bits & WIFI_FAIL_BIT) {
    ESP_LOGI(TAG, "Failed to connect to SSID:%s, password:%s",
             EXAMPLE_ESP_WIFI_SSID, EXAMPLE_ESP_WIFI_PASS);
  } else {
    ESP_LOGE(TAG, "UNEXPECTED EVENT");
  }
}

/* An HTTP GET handler */
static esp_err_t main_get_handler(httpd_req_t *req) {
  char *buf;
  size_t buf_len;

  /* Read URL query string length and allocate memory for length + 1,
   * extra byte for null termination */
  buf_len = httpd_req_get_url_query_len(req) + 1;
  if (buf_len > 1) {
    buf = malloc(buf_len);
    if (httpd_req_get_url_query_str(req, buf, buf_len) == ESP_OK) {
      ESP_LOGI(TAG, "Found URL query => %s", buf);
      char param[32];
      /* Get value of expected key from query string */
      if (httpd_query_key_value(buf, "query1", param, sizeof(param)) ==
          ESP_OK) {
        ESP_LOGI(TAG, "Found URL query parameter => query1=%s", param);
      }
    }
    free(buf);
  }

  generate_web_page_header();
  char *resp_str = get_main_page();
  httpd_resp_send(req, resp_str, HTTPD_RESP_USE_STRLEN);
  free(resp_str);

  return ESP_OK;
}

static const httpd_uri_t main = {.uri = "/",
                                 .method = HTTP_GET,
                                 .handler = main_get_handler,
                                 /* Let's pass response string in user
                                  * context to demonstrate it's usage */
                                 .user_ctx = "Hello World!"};

/* An HTTP GET handler */
static esp_err_t provision_get_handler(httpd_req_t *req) {
  char *buf;
  size_t buf_len;

  /* Read URL query string length and allocate memory for length + 1,
   * extra byte for null termination */

  uint16_t addr = 0;
  buf_len = httpd_req_get_url_query_len(req) + 1;
  if (buf_len > 1) {
    buf = malloc(buf_len);
    if (httpd_req_get_url_query_str(req, buf, buf_len) == ESP_OK) {
      ESP_LOGI(TAG, "Found URL query => %s", buf);
      char param[32];
      /* Get value of expected key from query string */
      if (httpd_query_key_value(buf, "addr", param, sizeof(param)) == ESP_OK) {
        ESP_LOGI(TAG, "Found URL query parameter => addr=%s", param);
        addr = (uint16_t)strtol(param, NULL, 16);
      }
    }
    free(buf);
  }

  ble_mesh_provision(addr);
  generate_web_page_header();

  ESP_LOGI(TAG, "Redirecting to hello page after provision");
  httpd_resp_set_status(req, "302 Temporary Redirect");
  // Redirect to the "/" root directory
  httpd_resp_set_hdr(req, "Location", "/");
  httpd_resp_send(req, "Redirect to hello page after onoff df sent",
                  HTTPD_RESP_USE_STRLEN);

  return ESP_OK;
}

static const httpd_uri_t provision = {.uri = "/provision",
                                      .method = HTTP_GET,
                                      .handler = provision_get_handler,
                                      /* Let's pass response string in user
                                       * context to demonstrate it's usage */
                                      .user_ctx = "Hello World!"};

/* An HTTP GET handler */
static esp_err_t reset_reachable_get_handler(httpd_req_t *req) {
  reset_address_table();

  ESP_LOGI(TAG, "Redirecting to hello page after reset reachable");
  httpd_resp_set_status(req, "302 Temporary Redirect");
  // Redirect to the "/" root directory
  httpd_resp_set_hdr(req, "Location", "/");
  httpd_resp_send(req, "Redirect to hello page after reset reachable sent",
                  HTTPD_RESP_USE_STRLEN);

  return ESP_OK;
}

static const httpd_uri_t reset_reachable = {
    .uri = "/reset_reachable",
    .method = HTTP_GET,
    .handler = reset_reachable_get_handler,
    /* Let's pass response string in user
     * context to demonstrate it's usage */
    .user_ctx = "Hello World!"};

/* An HTTP GET handler */
static esp_err_t topology_get_handler(httpd_req_t *req) {
  char *buf;
  size_t buf_len;

  /* Read URL query string length and allocate memory for length + 1,
   * extra byte for null termination */

  topology_t type = 0;
  buf_len = httpd_req_get_url_query_len(req) + 1;
  if (buf_len > 1) {
    buf = malloc(buf_len);
    if (httpd_req_get_url_query_str(req, buf, buf_len) == ESP_OK) {
      ESP_LOGI(TAG, "Found URL query => %s", buf);
      char param[32];
      /* Get value of expected key from query string */
      if (httpd_query_key_value(buf, "type", param, sizeof(param)) == ESP_OK) {
        ESP_LOGI(TAG, "Found URL query parameter => type=%s", param);
        type = (uint8_t)strtol(param, NULL, 10);
      }
    }
    free(buf);
  }

  ble_mesh_set_topology(type);

  ESP_LOGI(TAG, "Redirecting to hello page after topology");
  httpd_resp_set_status(req, "302 Temporary Redirect");
  // Redirect to the "/" root directory
  httpd_resp_set_hdr(req, "Location", "/");
  httpd_resp_send(req, "Redirect to hello page after topolgy",
                  HTTPD_RESP_USE_STRLEN);

  return ESP_OK;
}

static const httpd_uri_t topology = {.uri = "/topology",
                                     .method = HTTP_GET,
                                     .handler = topology_get_handler,
                                     /* Let's pass response string in user
                                      * context to demonstrate it's usage */
                                     .user_ctx = "Hello World!"};

/* An HTTP GET handler */
static esp_err_t seqnum_get_handler(httpd_req_t *req) {
  char *buf;
  size_t buf_len;

  /* Read URL query string length and allocate memory for length + 1,
   * extra byte for null termination */

  uint32_t seq = 0;
  buf_len = httpd_req_get_url_query_len(req) + 1;
  if (buf_len > 1) {
    buf = malloc(buf_len);
    if (httpd_req_get_url_query_str(req, buf, buf_len) == ESP_OK) {
      ESP_LOGI(TAG, "Found URL query => %s", buf);
      char param[32];
      /* Get value of expected key from query string */
      if (httpd_query_key_value(buf, "seq", param, sizeof(param)) == ESP_OK) {
        ESP_LOGI(TAG, "Found URL query parameter => seq=%s", param);
        seq = (uint16_t)strtol(param, NULL, 16);
      }
    }
    free(buf);
  }

  bt_mesh_set_seq(seq);

  ESP_LOGI(TAG, "Redirecting to hello page after seqnum set");
  httpd_resp_set_status(req, "302 Temporary Redirect");
  // Redirect to the "/" root directory
  httpd_resp_set_hdr(req, "Location", "/");
  httpd_resp_send(req, "Redirect to hello page after seqnum set",
                  HTTPD_RESP_USE_STRLEN);

  return ESP_OK;
}

static const httpd_uri_t seqnumset = {.uri = "/seqnum",
                                      .method = HTTP_GET,
                                      .handler = seqnum_get_handler,
                                      /* Let's pass response string in user
                                       * context to demonstrate it's usage */
                                      .user_ctx = "Hello World!"};

static esp_err_t blink_get_handler(httpd_req_t *req) {

  blink(WHITE);

  ESP_LOGI(TAG, "Redirecting to hello page after blink");
  httpd_resp_set_status(req, "302 Temporary Redirect");
  // Redirect to the "/" root directory
  httpd_resp_set_hdr(req, "Location", "/");
  httpd_resp_send(req, "Redirect to hello page after blink",
                  HTTPD_RESP_USE_STRLEN);

  return ESP_OK;
}

static const httpd_uri_t blink_get = {.uri = "/blink",
                                      .method = HTTP_GET,
                                      .handler = blink_get_handler,
                                      .user_ctx = 0};

static esp_err_t sec_net_beacon_get_handler(httpd_req_t *req) {
  send_secure_net_beacon();

  ESP_LOGI(TAG, "Redirecting to hello page after sec net beacon");
  httpd_resp_set_status(req, "302 Temporary Redirect");
  // Redirect to the "/" root directory
  httpd_resp_set_hdr(req, "Location", "/");
  httpd_resp_send(req, "Redirect to hello page after sec_net_beacon",
                  HTTPD_RESP_USE_STRLEN);

  return ESP_OK;
}

static const httpd_uri_t sec_net_beacon_get = {.uri = "/sec_net_beacon",
                                      .method = HTTP_GET,
                                      .handler = sec_net_beacon_get_handler,
                                      .user_ctx = 0};

static esp_err_t auto_test_get_handler(httpd_req_t *req) {

  ESP_LOGI(TAG, "Redirecting to hello page after auto_test");
  httpd_resp_set_status(req, "302 Temporary Redirect");
  // Redirect to the "/" root directory
  httpd_resp_set_hdr(req, "Location", "/");
  httpd_resp_send(req, "Redirect to hello page after blink",
                  HTTPD_RESP_USE_STRLEN);

  xTaskCreate(auto_test_task, "auto_test", 2048, NULL, 10, NULL);

  return ESP_OK;
}

static const httpd_uri_t auto_test = {.uri = "/auto_test",
                                      .method = HTTP_GET,
                                      .handler = auto_test_get_handler,
                                      .user_ctx = 0};

/* An HTTP GET handler */
static esp_err_t onoff_df_get_handler(httpd_req_t *req) {
  char *buf;
  size_t buf_len;

  /* Read URL query string length and allocate memory for length + 1,
   * extra byte for null termination */
  uint8_t onoff = 0;
  uint16_t destination = 0xffff;
  buf_len = httpd_req_get_url_query_len(req) + 1;
  if (buf_len > 1) {
    buf = malloc(buf_len);
    if (httpd_req_get_url_query_str(req, buf, buf_len) == ESP_OK) {
      ESP_LOGI(TAG, "Found URL query => %s", buf);
      char param[32];
      /* Get value of expected key from query string */
      if (httpd_query_key_value(buf, "onoff", param, sizeof(param)) == ESP_OK) {
        ESP_LOGI(TAG, "Found URL query parameter => onoff=%s", param);
        onoff = (uint8_t)strtol(param, NULL, 10);
      }
      if (httpd_query_key_value(buf, "dest", param, sizeof(param)) == ESP_OK) {
        ESP_LOGI(TAG, "Found URL query parameter => destination=%s", param);
        destination = (uint16_t)strtol(param, NULL, 16);
      }
    }
    free(buf);
  }
  example_ble_mesh_send_gen_onoff_set(1, destination, onoff);

  ESP_LOGI(TAG, "Redirecting to hello page after onoff df");
  httpd_resp_set_status(req, "302 Temporary Redirect");
  // Redirect to the "/" root directory
  httpd_resp_set_hdr(req, "Location", "/");
  httpd_resp_send(req, "Redirect to hello page after onoff df sent",
                  HTTPD_RESP_USE_STRLEN);

  return ESP_OK;
}

static const httpd_uri_t onoff_df = {.uri = "/onoff_df",
                                     .method = HTTP_GET,
                                     .handler = onoff_df_get_handler,
                                     /* Let's pass response string in user
                                      * context to demonstrate it's usage */
                                     .user_ctx = 0};

/* An HTTP GET handler */
static esp_err_t onoff_mf_get_handler(httpd_req_t *req) {
  char *buf;
  size_t buf_len;

  /* Read URL query string length and allocate memory for length + 1,
   * extra byte for null termination */
  uint8_t onoff = 0;
  uint16_t destination = 0xffff;
  buf_len = httpd_req_get_url_query_len(req) + 1;
  if (buf_len > 1) {
    buf = malloc(buf_len);
    if (httpd_req_get_url_query_str(req, buf, buf_len) == ESP_OK) {
      ESP_LOGI(TAG, "Found URL query => %s", buf);
      char param[32];
      /* Get value of expected key from query string */
      if (httpd_query_key_value(buf, "onoff", param, sizeof(param)) == ESP_OK) {
        ESP_LOGI(TAG, "Found URL query parameter => onoff=%s", param);
        onoff = (uint8_t)strtol(param, NULL, 10);
      }
      if (httpd_query_key_value(buf, "dest", param, sizeof(param)) == ESP_OK) {
        ESP_LOGI(TAG, "Found URL query parameter => destination=%s", param);
        destination = (uint16_t)strtol(param, NULL, 16);
      }
    }
    free(buf);
  }
  example_ble_mesh_send_gen_onoff_set(0, destination, onoff);

  ESP_LOGI(TAG, "Redirecting to hello page after onoff mf");
  httpd_resp_set_status(req, "302 Temporary Redirect");
  // Redirect to the "/" root directory
  httpd_resp_set_hdr(req, "Location", "/");
  httpd_resp_send(req, "Redirect to hello page after onoff mf sent",
                  HTTPD_RESP_USE_STRLEN);

  return ESP_OK;
}

static const httpd_uri_t onoff_mf = {.uri = "/onoff_mf",
                                     .method = HTTP_GET,
                                     .handler = onoff_mf_get_handler,
                                     /* Let's pass response string in user
                                      * context to demonstrate it's usage */
                                     .user_ctx = 0};

/* An HTTP GET handler */
static esp_err_t net_key_update_mf_get_handler(httpd_req_t *req) {
  char *buf;
  size_t buf_len;

  /* Read URL query string length and allocate memory for length + 1,
   * extra byte for null termination */
  uint16_t destination = 0x1;
  buf_len = httpd_req_get_url_query_len(req) + 1;
  if (buf_len > 1) {
    buf = malloc(buf_len);
    if (httpd_req_get_url_query_str(req, buf, buf_len) == ESP_OK) {
      ESP_LOGI(TAG, "Found URL query => %s", buf);
      char param[32];
      if (httpd_query_key_value(buf, "dest", param, sizeof(param)) == ESP_OK) {
        ESP_LOGI(TAG, "Found URL query parameter => destination=%s", param);
        destination = (uint16_t)strtol(param, NULL, 16);
      }
    }
    free(buf);
  }
  example_ble_send_config_net_key_update(false, destination);

  ESP_LOGI(TAG, "Redirecting to hello page after net_key_update_mf");
  httpd_resp_set_status(req, "302 Temporary Redirect");
  // Redirect to the "/" root directory
  httpd_resp_set_hdr(req, "Location", "/");
  httpd_resp_send(req, "Redirect to hello page after net key mf update sent",
                  HTTPD_RESP_USE_STRLEN);

  return ESP_OK;
}

static const httpd_uri_t net_key_update_mf = {
    .uri = "/net_key_update_mf",
    .method = HTTP_GET,
    .handler = net_key_update_mf_get_handler,
    /* Let's pass response string in user
     * context to demonstrate it's usage */
    .user_ctx = 0};

/* An HTTP GET handler */
static esp_err_t net_key_update_df_get_handler(httpd_req_t *req) {
  char *buf;
  size_t buf_len;

  /* Read URL query string length and allocate memory for length + 1,
   * extra byte for null termination */
  uint16_t destination = 0x1;
  buf_len = httpd_req_get_url_query_len(req) + 1;
  if (buf_len > 1) {
    buf = malloc(buf_len);
    if (httpd_req_get_url_query_str(req, buf, buf_len) == ESP_OK) {
      ESP_LOGI(TAG, "Found URL query => %s", buf);
      char param[32];
      if (httpd_query_key_value(buf, "dest", param, sizeof(param)) == ESP_OK) {
        ESP_LOGI(TAG, "Found URL query parameter => destination=%s", param);
        destination = (uint16_t)strtol(param, NULL, 16);
      }
    }
    free(buf);
  }
  example_ble_send_config_net_key_update(true, destination);

  ESP_LOGI(TAG, "Redirecting to hello page after net_key_update_df");
  httpd_resp_set_status(req, "302 Temporary Redirect");
  // Redirect to the "/" root directory
  httpd_resp_set_hdr(req, "Location", "/");
  httpd_resp_send(req, "Redirect to hello page after net key df update sent",
                  HTTPD_RESP_USE_STRLEN);

  return ESP_OK;
}

static const httpd_uri_t net_key_update_df = {
    .uri = "/net_key_update_df",
    .method = HTTP_GET,
    .handler = net_key_update_df_get_handler,
    /* Let's pass response string in user
     * context to demonstrate it's usage */
    .user_ctx = 0};

/* An HTTP GET handler */
static esp_err_t add_wl_get_handler(httpd_req_t *req) {
  char *buf;
  size_t buf_len;

  /* Read URL query string length and allocate memory for length + 1,
   * extra byte for null termination */
  char remote_bda[40];
  buf_len = httpd_req_get_url_query_len(req) + 1;
  if (buf_len > 1) {
    buf = malloc(buf_len);
    if (httpd_req_get_url_query_str(req, buf, buf_len) == ESP_OK) {
      ESP_LOGI(TAG, "Found URL query => %s", buf);
      char param[32];
      /* Get value of expected key from query string */
      if (httpd_query_key_value(buf, "addr", param, sizeof(param)) == ESP_OK) {
        ESP_LOGI(TAG, "Found URL query parameter => addr=%s", param);
        example_uri_decode(remote_bda, param, strlen(param) + 1);
      }
    }
    free(buf);
  }
  update_whitelist(remote_bda);

  ESP_LOGI(TAG, "Redirecting to hello page after add_wl");
  httpd_resp_set_status(req, "302 Temporary Redirect");
  // Redirect to the "/" root directory
  httpd_resp_set_hdr(req, "Location", "/");
  httpd_resp_send(req, "Redirect to hello page after add_wl",
                  HTTPD_RESP_USE_STRLEN);

  return ESP_OK;
}

static const httpd_uri_t add_wl = {.uri = "/add_wl",
                                   .method = HTTP_GET,
                                   .handler = add_wl_get_handler,
                                   /* Let's pass response string in user
                                    * context to demonstrate it's usage */
                                   .user_ctx = 0};

/* An HTTP GET handler */
static esp_err_t remove_wl_get_handler(httpd_req_t *req) {
  char *buf;
  size_t buf_len;

  /* Read URL query string length and allocate memory for length + 1,
   * extra byte for null termination */
  uint16_t index = 1024;
  buf_len = httpd_req_get_url_query_len(req) + 1;
  if (buf_len > 1) {
    buf = malloc(buf_len);
    if (httpd_req_get_url_query_str(req, buf, buf_len) == ESP_OK) {
      ESP_LOGI(TAG, "Found URL query => %s", buf);
      char param[4];
      /* Get value of expected key from query string */
      if (httpd_query_key_value(buf, "index", param, sizeof(param)) == ESP_OK) {
        ESP_LOGI(TAG, "Found URL query parameter => index=%s", param);
        index = (uint16_t)strtol(param, NULL, 10);
      }
    }
    free(buf);
  }
  remove_whitelist(index);

  ESP_LOGI(TAG, "Redirecting to hello page after remove_wl");
  httpd_resp_set_status(req, "302 Temporary Redirect");
  // Redirect to the "/" root directory
  httpd_resp_set_hdr(req, "Location", "/");
  httpd_resp_send(req, "Redirect to hello page after remove_wl",
                  HTTPD_RESP_USE_STRLEN);

  return ESP_OK;
}

static const httpd_uri_t remove_wl = {.uri = "/remove_wl",
                                      .method = HTTP_GET,
                                      .handler = remove_wl_get_handler,
                                      /* Let's pass response string in user
                                       * context to demonstrate it's usage */
                                      .user_ctx = 0};

/* An HTTP GET handler */
static esp_err_t reset_wl_get_handler(httpd_req_t *req) {
  reset_whitelist();

  ESP_LOGI(TAG, "Redirecting to hello page after reset_wl");
  httpd_resp_set_status(req, "302 Temporary Redirect");
  // Redirect to the "/" root directory
  httpd_resp_set_hdr(req, "Location", "/");
  httpd_resp_send(req, "Redirect to hello page after reset_whitelist",
                  HTTPD_RESP_USE_STRLEN);

  return ESP_OK;
}

static const httpd_uri_t reset_wl = {.uri = "/reset_wl",
                                     .method = HTTP_GET,
                                     .handler = reset_wl_get_handler,
                                     /* Let's pass response string in user
                                      * context to demonstrate it's usage */
                                     .user_ctx = 0};

/* An HTTP POST handler */
static esp_err_t echo_post_handler(httpd_req_t *req) {
  char buf[100];
  int ret, remaining = req->content_len;

  while (remaining > 0) {
    /* Read the data for the request */
    if ((ret = httpd_req_recv(req, buf, MIN(remaining, sizeof(buf)))) <= 0) {
      if (ret == HTTPD_SOCK_ERR_TIMEOUT) {
        /* Retry receiving if timeout occurred */
        continue;
      }
      return ESP_FAIL;
    }

    /* Send back the same data */
    httpd_resp_send_chunk(req, buf, ret);
    remaining -= ret;

    /* Log data received */
    ESP_LOGI(TAG, "=========== RECEIVED DATA ==========");
    ESP_LOGI(TAG, "%.*s", ret, buf);
    ESP_LOGI(TAG, "====================================");
  }

  // End response
  httpd_resp_send_chunk(req, NULL, 0);
  return ESP_OK;
}

static const httpd_uri_t echo = {.uri = "/echo",
                                 .method = HTTP_POST,
                                 .handler = echo_post_handler,
                                 .user_ctx = NULL};

/* This handler allows the custom error handling functionality to be
 * tested from client side. For that, when a PUT request 0 is sent to
 * URI /ctrl, the /hello and /echo URIs are unregistered and following
 * custom error handler http_404_error_handler() is registered.
 * Afterwards, when /hello or /echo is requested, this custom error
 * handler is invoked which, after sending an error message to client,
 * either closes the underlying socket (when requested URI is /echo)
 * or keeps it open (when requested URI is /hello). This allows the
 * client to infer if the custom error handler is functioning as expected
 * by observing the socket state.
 */
esp_err_t http_404_error_handler(httpd_req_t *req, httpd_err_code_t err) {
  if (strcmp("/hello", req->uri) == 0) {
    httpd_resp_send_err(req, HTTPD_404_NOT_FOUND,
                        "/hello URI is not available");
    /* Return ESP_OK to keep underlying socket open */
    return ESP_OK;
  } else if (strcmp("/echo", req->uri) == 0) {
    httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "/echo URI is not available");
    /* Return ESP_FAIL to close underlying socket */
    return ESP_FAIL;
  }
  /* For any other URI send 404 and close socket */
  httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "Some 404 error message");
  return ESP_FAIL;
}

httpd_handle_t start_webserver(void) {
  httpd_handle_t server = NULL;
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.max_uri_handlers = 20;

  // Start the httpd server
  ESP_LOGI(TAG, "Starting server on port: '%d'", config.server_port);
  if (httpd_start(&server, &config) == ESP_OK) {
    // Set URI handlers
    ESP_LOGI(TAG, "Registering URI handlers");
    httpd_register_uri_handler(server, &main);
    httpd_register_uri_handler(server, &echo);
    httpd_register_uri_handler(server, &onoff_df);
    httpd_register_uri_handler(server, &onoff_mf);
    httpd_register_uri_handler(server, &add_wl);
    httpd_register_uri_handler(server, &remove_wl);
    httpd_register_uri_handler(server, &reset_wl);
    httpd_register_uri_handler(server, &provision);
    httpd_register_uri_handler(server, &seqnumset);
    httpd_register_uri_handler(server, &topology);
    httpd_register_uri_handler(server, &reset_reachable);
    httpd_register_uri_handler(server, &blink_get);
    httpd_register_uri_handler(server, &auto_test);
    httpd_register_uri_handler(server, &net_key_update_mf);
    httpd_register_uri_handler(server, &net_key_update_df);
    httpd_register_uri_handler(server, &sec_net_beacon_get);
    return server;
  }

  ESP_LOGI(TAG, "Error starting server!");
  return NULL;
}

void stop_webserver(httpd_handle_t server) {
  // Stop the httpd server
  httpd_stop(server);
}
