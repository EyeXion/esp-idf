#!/bin/bash

PORT=$1
ADDR=$2


echo "Pour ref : ./flash_device.sh /dev/ttyUSB0 42 (args : <port> <address>, à lancer dans rep avant build)"
SCRIPT_DIR=`pwd`/build

idf.py build

echo "Flashing the device..."
esptool.py --chip esp32c6 -p $PORT -b 460800 \
  --before=default_reset --after=hard_reset \
  write_flash --flash_mode dio --flash_freq 80m --flash_size 4MB \
  0x0     $SCRIPT_DIR/bootloader/bootloader.bin \
  0x10000 $SCRIPT_DIR/df_server.bin \
  0x8000  $SCRIPT_DIR/partition_table/partition-table.bin \
  0x9000  `pwd`/nvs_partitions/nvs_device_$ADDR.bin

echo "Done. Device on $PORT configured with unicast_addr=$ADDR"

idf.py monitor
