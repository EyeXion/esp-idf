set(srcs "main.c"
    "board.c" "mesh.c")

idf_component_register(SRCS "${srcs}"
                    INCLUDE_DIRS  "."
                    REQUIRES protocol_examples_common driver nvs_flash led_strip
                    )
