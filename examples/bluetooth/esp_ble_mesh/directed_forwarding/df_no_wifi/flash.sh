#!/bin/bash

PORT=$1
ADDR=$2

echo "Pour ref : ./flash_device.sh /dev/ttyUSB0 42 (args : <port> <address>, à lancer dans rep avant build)"
SCRIPT_DIR=`pwd`/build
PROJECT_NAME=`basename $(pwd)`

# Building the project
idf.py build

# Sending the build files to the raspi
scp build/bootloader/bootloader.bin build/df_server.bin build/partition_table/partition-table.bin raspi:~/esp-firmwares/$PROJECT_NAME/build/

# Using the flash tool command to flash the device
ssh raspi -t "source ~/venv/bin/activate; flash_esp.sh $PORT $ADDR $PROJECT_NAME"
