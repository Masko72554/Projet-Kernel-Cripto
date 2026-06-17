#!/bin/sh
# Script d'installation — Drive Sécurisé RPi4
# À lancer sur la Raspberry Pi depuis une clé USB ou le dossier cloné.
# Usage : sh install.sh
#
# Prérequis (voir README — Partie 1) :
#   - L'image sdcard.img a été flashée et le Pi a démarré
#   - La partition /dev/mmcblk0p3 a été créée et formatée en ext2 (fdisk + mke2fs)
#   - Les fichiers configs/wg0.conf et configs/wpa_supplicant.conf ont été renseignés

set -e
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"

echo "=== Installation — Drive Sécurisé RPi4 ==="
echo ""

# ── 1. wpa_supplicant ────────────────────────────────────────────────────────
if [ -f "$SCRIPT_DIR/configs/wpa_supplicant.conf" ]; then
    cp "$SCRIPT_DIR/configs/wpa_supplicant.conf" /etc/wpa_supplicant.conf
    chmod 600 /etc/wpa_supplicant.conf
    echo "[OK] wpa_supplicant.conf"
fi

# ── 2. WireGuard ─────────────────────────────────────────────────────────────
mkdir -p /etc/wireguard
if [ -f "$SCRIPT_DIR/configs/wg0.conf" ]; then
    cp "$SCRIPT_DIR/configs/wg0.conf" /etc/wireguard/wg0.conf
    chmod 600 /etc/wireguard/wg0.conf
    echo "[OK] wg0.conf"
fi

# ── 3. Script de démarrage ───────────────────────────────────────────────────
cp "$SCRIPT_DIR/configs/S99services" /etc/init.d/S99services
chmod +x /etc/init.d/S99services
echo "[OK] S99services"

# ── 4. Config API ─────────────────────────────────────────────────────────────
mkdir -p /etc/api_config
if [ -f "$SCRIPT_DIR/configs/api_config.json" ]; then
    cp "$SCRIPT_DIR/configs/api_config.json" /etc/api_config/config.json
    chmod 644 /etc/api_config/config.json
    echo "[OK] api_config.json"
fi

# ── 5. Firmware WiFi BCM43455 ─────────────────────────────────────────────────
mkdir -p /lib/firmware/brcm
cp "$SCRIPT_DIR/configs/firmware/brcm/"* /lib/firmware/brcm/
echo "[OK] firmware WiFi brcmfmac43455"

# ── 6. Binaires ───────────────────────────────────────────────────────────────
mkdir -p /usr/local/bin
if [ -f "$SCRIPT_DIR/programme/binaires/StockageCrypto" ]; then
    cp "$SCRIPT_DIR/programme/binaires/StockageCrypto" /usr/local/bin/StockageCrypto
    chmod +x /usr/local/bin/StockageCrypto
    echo "[OK] StockageCrypto"
fi
if [ -f "$SCRIPT_DIR/programme/binaires/api_server" ]; then
    cp "$SCRIPT_DIR/programme/binaires/api_server" /usr/local/bin/api_server
    chmod +x /usr/local/bin/api_server
    echo "[OK] api_server"
fi

# ── 7. Client admin local (Python) ───────────────────────────────────────────
if [ -f "$SCRIPT_DIR/programme/script/clients/admin_local.py" ]; then
    cp "$SCRIPT_DIR/programme/script/clients/admin_local.py" /usr/local/admin_local.py
    chmod +x /usr/local/admin_local.py
    echo "[OK] admin_local.py"
fi

# ── 8. Répertoires de travail ─────────────────────────────────────────────────
mkdir -p /var/containers /mnt/containers /var/log
echo "[OK] répertoires /var/containers /mnt/containers /var/log"

echo ""
echo "=== À vérifier avant de redémarrer ==="
echo "  - /etc/wpa_supplicant.conf  : NOM_HOTSPOT, MOT_DE_PASSE_HOTSPOT"
echo "  - /etc/wireguard/wg0.conf   : CLE_PRIVEE_SERVEUR, CLE_PUBLIQUE_CLIENT"
echo ""
echo "=== Terminé — redémarre pour appliquer ==="
