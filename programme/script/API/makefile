# Toolchain Buildroot (aarch64 — Raspberry Pi 4/5)
SYSROOT = /home/julien/buildroot/output/host/aarch64-buildroot-linux-gnu/sysroot
CC      = /home/julien/buildroot/output/host/bin/aarch64-buildroot-linux-gnu-gcc

# -DNO_SSL : désactive OpenSSL dans civetweb (inutile, le VPN WireGuard chiffre déjà)
CFLAGS  = -Wall -Os -ffunction-sections -fdata-sections -std=c11 -D_POSIX_C_SOURCE=200809L -DNO_SSL \
          --sysroot=$(SYSROOT) -Ilibs

# civetweb génère des warnings sur du code tiers → on compile les libs sans -Wall
CFLAGS_LIBS = -Os -std=c11 -D_POSIX_C_SOURCE=200809L -DNO_SSL \
              --sysroot=$(SYSROOT) -Ilibs

LDFLAGS = -lpthread -lm -ldl -Wl,--gc-sections -s

OBJ_DIR = obj
BIN_DIR = ../../binaires
TARGET  = $(BIN_DIR)/api_server

SOURCES  = config.c tokenManager.c ipcComm.c vpnListener.c handlers.c main.c
OBJECTS  = $(SOURCES:%.c=$(OBJ_DIR)/%.o)
LIBS_OBJ = $(OBJ_DIR)/civetweb.o $(OBJ_DIR)/cJSON.o

# ── Règles ────────────────────────────────────────────────────────────────

all: directories $(TARGET)

directories:
	mkdir -p $(OBJ_DIR) $(BIN_DIR)

$(TARGET): $(OBJECTS) $(LIBS_OBJ)
	$(CC) --sysroot=$(SYSROOT) -o $@ $(OBJECTS) $(LIBS_OBJ) $(LDFLAGS)

$(OBJ_DIR)/%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

$(OBJ_DIR)/civetweb.o: libs/civetweb.c
	$(CC) $(CFLAGS_LIBS) -c libs/civetweb.c -o $@

$(OBJ_DIR)/cJSON.o: libs/cJSON.c
	$(CC) $(CFLAGS_LIBS) -c libs/cJSON.c -o $@

clean:
	rm -f $(OBJ_DIR)/*.o $(TARGET)

distclean: clean
	rm -rf $(OBJ_DIR) $(BIN_DIR)

.PHONY: all directories clean distclean
