
PORT=$1
ADDR=$2

idf.py build

esptool.py --chip esp32c6 -p /dev/ttyACM$PORT -b 460800 \
	  --before=default_reset --after=hard_reset \
		  write_flash --flash_mode dio --flash_freq 80m --flash_size 4MB \ 0x0   ./build/bootloader/bootloader.bin \
	  0x10000 build/df_server.bin \
	  0x8000  build/partition_table/partition-table.bin \
	  0x9000  nvs_partitions/nvs_device_$ADDR.bin

