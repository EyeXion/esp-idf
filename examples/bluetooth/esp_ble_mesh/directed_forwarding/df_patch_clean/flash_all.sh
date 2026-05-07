#!/bin/bash

LOW_ADDR=$1
HIGH_ADDR=$2
CHAR_DEV=/dev/ttyUSB
CHAR_DEV_NB=0

SCRIPT_DIR=`pwd`/build
PROJECT_NAME=`basename $(pwd)`

# Building the project
idf.py build

# Sending the build files to the raspi
#scp build/bootloader/bootloader.bin build/df_server.bin build/partition_table/partition-table.bin raspi:~/esp-firmwares/$PROJECT_NAME/build/
rsync -av --progress build/bootloader/bootloader.bin build/df_server.bin build/partition_table/partition-table.bin raspi:~/esp-firmwares/"$PROJECT_NAME"/build/


ssh raspi -t "source ~/venv/bin/activate; sh ~/flash_all_esp.sh $LOW_ADDR $HIGH_ADDR $PROJECT_NAME"
