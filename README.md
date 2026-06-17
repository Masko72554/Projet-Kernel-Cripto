# Drive Sécurisé — Raspberry Pi 4

Projet de stockage chiffré sur Raspberry Pi 4, avec accès distant via tunnel VPN WireGuard. Les données utilisateurs sont stockées dans des conteneurs LUKS2 chiffrés (AES-XTS-256, AES-GCM ou ChaCha20-Poly1305) et accessibles via une API HTTP sécurisée.

---

### Structure du projet (repo)

```
.
├── programme/
│   ├── script/
│   │   ├── API/            Code source C du serveur API (civetweb)
│   │   ├── StockageCrypto/ Code source C du démon de stockage chiffré
│   │   └── clients/        Clients Python (PC et Pi)
│   └── binaires/           Binaires ARM compilés (prêts à installer)
├── configs/
│   ├── api_config.json     Configuration du serveur API
│   ├── S99services         Script de démarrage automatique
│   ├── wg0.conf            Configuration WireGuard (Pi) — à compléter
│   ├── wpa_supplicant.conf Configuration WiFi — à compléter
│   └── firmware/brcm/      Firmware WiFi BCM43455
├── kernel/
│   ├── kernelPerso.config  Configuration noyau Linux custom (BCM2711)
│   └── sdcard.img          Image système complète à flasher
├── Autres Projets/
│   ├── Mathématiques de l'ingénieur 2/
│   └── IA pour l'IOT/
├── test/
│   ├── test1.txt           Fichier test (phrase française)
│   ├── test2.txt           Fichier test (mots français)
│   └── test3.txt           Fichier test (mots multilingues)
├── install.sh              Script d'installation (à lancer sur le Pi)
└── Rapport Projet Kernel Crypto.docx
```

---

## Partie 1 — Installation complète

### Arborescence cible sur la Raspberry Pi

Une fois l'installation terminée, le système de fichiers de la Raspberry Pi doit ressembler à :

```
/ (Raspberry Pi 4 — Buildroot)
├── etc/
│   ├── init.d/
│   │   └── S99services         ← script de démarrage automatique
│   ├── wireguard/
│   │   └── wg0.conf            ← configuration WireGuard (serveur VPN)
│   ├── api_config/
│   │   └── config.json         ← configuration du serveur API
│   └── wpa_supplicant.conf     ← configuration WiFi
├── lib/
│   └── firmware/
│       └── brcm/               ← firmware WiFi BCM43455
│           ├── brcmfmac43455-sdio.bin
│           └── ...
├── mnt/
│   └── containers/             ← points de montage des conteneurs déverrouillés
│       └── <nomUser>/
├── usr/
│   └── local/
│       ├── admin_local.py      ← client admin local (Python)
│       └── bin/
│           ├── StockageCrypto  ← démon de stockage chiffré
│           └── api_server      ← serveur API HTTP
└── var/
    ├── containers/             ← partition p3 montée (/dev/mmcblk0p3)
    └── log/
        ├── services_boot.log   ← logs de démarrage
        └── entropie.log        ← mesures d'entropie
```

---

### Prérequis matériel et logiciel

- Raspberry Pi 4B
- Carte microSD (≥ 8 Go recommandé)
- Adaptateur USB-SD pour flasher l'image
- PC Linux avec `wireguard-tools` et `python3` installés
- `pip install requests pyserial` pour les clients Python

---

### Firmware WiFi BCM43455

Les fichiers firmware nécessaires au WiFi sont fournis dans le repo sous `configs/firmware/brcm/`. Le script `install.sh` les copie automatiquement vers `/lib/firmware/brcm/` sur le Pi (étape 5).

Si vous souhaitez les installer manuellement (par exemple depuis une clé USB, sans passer par `install.sh`) :

```bash
# Sur la Raspberry Pi
mkdir -p /lib/firmware/brcm
cp /mnt/usb/configs/firmware/brcm/* /lib/firmware/brcm/
```

Le WiFi sera fonctionnel au prochain redémarrage.

---

### Étape 1 — Flasher l'image sur la carte SD

Depuis le PC :

```bash
# Remplacer /dev/sdX par le périphérique de votre carte SD
sudo dd if=kernel/sdcard.img of=/dev/sdX bs=4M status=progress conv=fsync
sync
```

Insérer la carte dans le Pi et démarrer.

---

### Étape 2 — Créer et formater la partition pour les conteneurs

Se connecter au Pi (écran + clavier, ou câble UART série) puis créer la partition `/dev/mmcblk0p3` qui accueillera les conteneurs chiffrés.

```bash
# Sur la Raspberry Pi
fdisk /dev/mmcblk0
```

Dans `fdisk`, saisir dans l'ordre :
```
n   ← nouvelle partition
p   ← primaire
3   ← numéro 3
    ← début : Entrée (valeur par défaut)
    ← fin   : Entrée (valeur par défaut = tout l'espace)
w   ← écrire et quitter
```

Puis forcer la relecture de la table de partitions et formater :

```bash
partx -u /dev/mmcblk0        # relire la table de partitions
mke2fs /dev/mmcblk0p3        # formater en ext2
```

Vérifier que la partition est bien créée :

```bash
lsblk /dev/mmcblk0
# mmcblk0p3 doit apparaître dans la liste
```

---

### Étape 3 — Générer les clés WireGuard sur le Pi

```bash
# Sur la Raspberry Pi
wg genkey | tee /tmp/pi_private.key | wg pubkey > /tmp/pi_public.key
cat /tmp/pi_private.key   # ← noter la clé privée du Pi
cat /tmp/pi_public.key    # ← noter la clé publique du Pi
```

---

### Étape 4 — Générer les clés WireGuard sur le PC

```bash
# Sur le PC
wg genkey | tee ~/wg_pc_private.key | wg pubkey > ~/wg_pc_public.key
cat ~/wg_pc_private.key   # ← noter la clé privée PC
cat ~/wg_pc_public.key    # ← noter la clé publique PC
```

Créer le fichier de configuration client PC (`~/wg0_client.conf`) :

```ini
[Interface]
Address = 10.0.0.2/24
PrivateKey = <CLE_PRIVEE_PC>

[Peer]
PublicKey = <CLE_PUBLIQUE_PI>
AllowedIPs = 10.0.0.1/32
Endpoint = <IP_HOTSPOT_PI>:51820
```

---

### Étape 5 — Configurer les fichiers du projet (sur le PC)

Ces fichiers se trouvent dans le dossier `configs/` du projet, **sur le PC**, avant de les copier sur le Pi via `install.sh`.

#### `configs/wg0.conf` — WireGuard côté Pi

```ini
[Interface]
Address = 10.0.0.1/24
PrivateKey = <CLE_PRIVEE_PI>     # clé privée générée à l'étape 3
ListenPort = 51820

[Peer]
PublicKey = <CLE_PUBLIQUE_PC>    # clé publique générée à l'étape 4
AllowedIPs = 10.0.0.2/32
```

#### `configs/wpa_supplicant.conf` — WiFi du Pi

```ini
network={
    ssid="NOM_HOTSPOT"
    psk="MOT_DE_PASSE_HOTSPOT"
    key_mgmt=WPA-PSK
}
```

---

### Étape 6 — Lancer le script d'installation

Copier le dossier du projet sur une clé USB, monter la clé sur le Pi, puis :

```bash
# Sur la Raspberry Pi, depuis le dossier du projet
sh install.sh
```

Le script copie dans le système de fichiers du Pi :
- `configs/wpa_supplicant.conf` → `/etc/wpa_supplicant.conf`
- `configs/wg0.conf` → `/etc/wireguard/wg0.conf`
- `configs/S99services` → `/etc/init.d/S99services`
- `configs/api_config.json` → `/etc/api_config/config.json`
- `configs/firmware/brcm/*` → `/lib/firmware/brcm/`
- `programme/binaires/StockageCrypto` → `/usr/local/bin/StockageCrypto`
- `programme/binaires/api_server` → `/usr/local/bin/api_server`
- `programme/script/clients/admin_local.py` → `/usr/local/admin_local.py`

---

### Étape 7 — Redémarrer

```bash
reboot
```

Au démarrage, `S99services` connecte automatiquement le WiFi, monte le tunnel VPN WireGuard, charge les modules `dm-crypt` et `dm-integrity`, puis lance `StockageCrypto` et `api_server`.

---

## Partie 2 — Utilisation

### Vue d'ensemble

| Composant | Emplacement | Rôle |
|-----------|-------------|------|
| `StockageCrypto` | Pi — `/usr/local/bin/` | Démon gérant les conteneurs LUKS2 |
| `api_server` | Pi — `/usr/local/bin/` | Serveur HTTP (port 8080, VPN uniquement) |
| `admin_local.py` | Pi — `/usr/local/` | Administration locale (socket Unix) |
| `client.py` | PC — `programme/script/clients/` | Client interactif (upload/download) |
| `admin_client.py` | PC — `programme/script/clients/` | Administration via UART (câble USB-TTL) |

---

### Connexion VPN depuis le PC

```bash
# Connecter le VPN
sudo wg-quick up ~/wg0_client.conf

# Vérifier
ping 10.0.0.1
```

---

### Client PC — `client.py`

```bash
cd programme/script/clients
python3 client.py           # gestion VPN automatique (demande l'IP du Pi)
python3 client.py --no-vpn  # VPN déjà actif
```

Le client affiche d'abord la liste des fichiers disponibles, puis le menu :

```
  1 - Uploader un fichier
  2 - Télécharger un fichier
  3 - Supprimer un fichier
  4 - Quitter
```

Les fichiers sont stockés dans le conteneur LUKS2 de l'utilisateur, accessible sous `/mnt/containers/<nomUser>/` sur le Pi.

---

### Client Admin Raspberry

**Depuis le PC — via UART (câble USB-TTL) :**

```bash
cd programme/script/clients
python3 admin_client.py /dev/ttyUSB0    # adapter le port série
```

**Depuis la Raspberry Pi :**

```bash
python3 /usr/local/admin_local.py
```

Menu (client local — la liste des utilisateurs s'affiche automatiquement à chaque chargement) :

```
--- Utilisateurs enregistrés ---
  Conteneurs :
  (liste)

  1 - Créer un utilisateur
  2 - Supprimer un utilisateur
  3 - Afficher logs d'entropie
  4 - Quitter (sortir maintenance)
```

---

### Algorithmes de chiffrement disponibles

| ID | Algorithme | Taille conteneur |
|----|-----------|-----------------|
| 0 | AES-GCM (AEAD) | 32 Mo |
| 1 | ChaCha20-Poly1305 (AEAD) | 32 Mo |
| 2 | AES-XTS-256 (défaut) | 16 Mo |
