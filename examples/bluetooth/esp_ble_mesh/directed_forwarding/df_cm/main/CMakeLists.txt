set(srcs "main.c"
    "board.c" "http.c" "mesh.c")

idf_component_register(SRCS "${srcs}"
                    INCLUDE_DIRS  "."
                    REQUIRES protocol_examples_common driver esp_http_server nvs_flash led_strip esp_coex
                    )
