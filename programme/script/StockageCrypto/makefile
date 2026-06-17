# Toolchain Buildroot (aarch64 — Raspberry Pi 4/5)
SYSROOT = /home/julien/buildroot/output/host/aarch64-buildroot-linux-gnu/sysroot
CC      = /home/julien/buildroot/output/host/bin/aarch64-buildroot-linux-gnu-gcc
CFLAGS  = -Wall -Os -ffunction-sections -fdata-sections --sysroot=$(SYSROOT)
LDFLAGS = -lcryptsetup -lm -lpthread -Wl,--gc-sections -s
OBJ     = main.o comAPI.o dmCrypt.o admin.o utils.o
BIN_DIR = ../../binaires
TARGET  = $(BIN_DIR)/StockageCrypto

all: directories $(TARGET)

directories:
	mkdir -p $(BIN_DIR)

$(TARGET): $(OBJ)
	$(CC) --sysroot=$(SYSROOT) -o $(TARGET) $(OBJ) $(LDFLAGS)

%.o: %.c
	$(CC) $(CFLAGS) -c $<

clean:
	rm -f $(OBJ) $(TARGET)

.PHONY: all directories clean
