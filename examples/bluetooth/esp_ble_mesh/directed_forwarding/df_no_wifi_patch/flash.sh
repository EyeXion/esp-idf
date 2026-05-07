#!/bin/bash


CHAR_DEV=$1
PORT=$2
ADDR=$3

echo "Pour ref : ./flash_device.sh /dev/ttyUSB0 1 12 (args : <pycsucb char dev> <port> <address>, à lancer dans rep avant build)"
SCRIPT_DIR=`pwd`/build
PROJECT_NAME=`basename $(pwd)`

# Building the project
idf.py build

# Sending the build files to the raspi
#scp build/bootloader/bootloader.bin build/df_server.bin build/partition_table/partition-table.bin raspi:~/esp-firmwares/$PROJECT_NAME/build/
rsync -av --progress build/bootloader/bootloader.bin build/df_server.bin build/partition_table/partition-table.bin raspi:~/esp-firmwares/"$PROJECT_NAME"/build/

# Using the flash tool command to flash the device
ssh raspi -t "source ~/venv/bin/activate; flash_esp.sh $CHAR_DEV $PORT $ADDR $PROJECT_NAME"
