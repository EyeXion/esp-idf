set(srcs "main.c"
    "board.c" "mesh.c" "vendor_patch_model.c")

idf_component_register(SRCS "${srcs}"
                    INCLUDE_DIRS  "."
                    REQUIRES protocol_examples_common driver nvs_flash led_strip
                    PRIV_REQUIRES bt
                    )
