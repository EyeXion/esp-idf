#!/bin/bash

PORT=$1
ADDR=$2


echo "Pour ref : ./flash_device.sh /dev/ttyUSB0 42 (args : <port> <address>, à lancer dans rep avant build)"
SCRIPT_DIR=`pwd`/build

# Generate NVS csv
echo "Generating the NVS partition..."
cat > /tmp/nvs_cfg.csv << EOF
key,type,encoding,value
config,namespace,,
unicast_addr,data,u16,$ADDR
EOF

# Generate NVS binary
python $IDF_PATH/components/nvs_flash/nvs_partition_generator/nvs_partition_gen.py \
  generate /tmp/nvs_cfg.csv /tmp/nvs_device.bin 0x4000


echo "Flashing the device..."
esptool.py --chip esp32c6 -p $PORT -b 460800 \
  --before=default_reset --after=hard_reset \
  write_flash --flash_mode dio --flash_freq 80m --flash_size 4MB \
  0x0     $SCRIPT_DIR/bootloader/bootloader.bin \
  0x10000 $SCRIPT_DIR/df_server.bin \
  0x8000  $SCRIPT_DIR/partition_table/partition-table.bin \
  0x9000  /tmp/nvs_device.bin

echo "Done. Device on $PORT configured with unicast_addr=$ADDR"
