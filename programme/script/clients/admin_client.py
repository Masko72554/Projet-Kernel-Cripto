#!/usr/bin/env python3
"""
Client administration — Drive Sécurisé RPi4
Communique via UART (USB-TTL) avec le thread_admin de StockageCrypto.
Usage : python3 admin_client.py /dev/ttyS3
"""

import sys
import struct
import serial  # pip install pyserial

# ── Protocole (doit correspondre exactement aux structs C de admin.h) ────────
# RequeteAdmin : action(int) + nomUser[64] + mdp[128] + algo(int) = 200 octets
# ReponseAdmin : statut(int) + message[128]             = 132 octets
REQ_FORMAT  = '=i64s128si'
REP_FORMAT  = '=i128s'
REQ_SIZE    = struct.calcsize(REQ_FORMAT)   # 200
REP_SIZE    = struct.calcsize(REP_FORMAT)   # 132

CMD_CREER          = 1
CMD_SUPPRIMER      = 2
CMD_LISTER         = 3
CMD_AFFICHER_ALGOS = 4
CMD_QUITTER        = 5

ALGOS = {
    0: "aes-gcm",
    1: "chacha20-poly1305",
    2: "aes-xts-256 (défaut)",
}

# ── Helpers ──────────────────────────────────────────────────────────────────

def envoyer_requete(port, action, nomUser="", mdp="", algo=2):
    data = struct.pack(REQ_FORMAT,
                       action,
                       nomUser.encode()[:64].ljust(64, b'\x00'),
                       mdp.encode()[:128].ljust(128, b'\x00'),
                       algo)
    port.write(data)
    port.flush()

def lire_reponse(port):
    data = b''
    while len(data) < REP_SIZE:
        chunk = port.read(REP_SIZE - len(data))
        if not chunk:
            return None, "Timeout — pas de réponse du Pi"
        data += chunk
    statut, message = struct.unpack(REP_FORMAT, data)
    return statut, message.rstrip(b'\x00').decode(errors='replace')

# ── Actions ──────────────────────────────────────────────────────────────────

def creer_user(port):
    nomUser = input("  Nom d'utilisateur : ").strip()
    mdp     = input("  Mot de passe      : ").strip()
    print("  Algorithmes disponibles :")
    for k, v in ALGOS.items():
        print(f"    {k} - {v}")
    try:
        algo = int(input("  Choix algo (0/1/2, défaut=2) : ").strip() or "2")
    except ValueError:
        algo = 2
    envoyer_requete(port, CMD_CREER, nomUser, mdp, algo)
    statut, msg = lire_reponse(port)
    print(f"  {'OK' if statut == 0 else 'ERREUR'} : {msg}")

def supprimer_user(port):
    nomUser = input("  Nom d'utilisateur à supprimer : ").strip()
    envoyer_requete(port, CMD_SUPPRIMER, nomUser)
    statut, msg = lire_reponse(port)
    print(f"  {'OK' if statut == 0 else 'ERREUR'} : {msg}")

def lister_users(port):
    envoyer_requete(port, CMD_LISTER)
    statut, msg = lire_reponse(port)
    print(f"  {msg}")

def afficher_algos(port):
    envoyer_requete(port, CMD_AFFICHER_ALGOS)
    statut, msg = lire_reponse(port)
    print(f"  {msg}")

def quitter(port):
    envoyer_requete(port, CMD_QUITTER)
    print("  Session admin fermée — le Pi sort du mode maintenance.")

# ── Main ─────────────────────────────────────────────────────────────────────

def main():
    port_name = sys.argv[1] if len(sys.argv) > 1 else "/dev/ttyS3"

    try:
        port = serial.Serial(port_name, baudrate=115200, timeout=10)
    except serial.SerialException as e:
        print(f"Impossible d'ouvrir {port_name} : {e}")
        print("Vérifie : sudo chmod 666 /dev/ttyS3")
        sys.exit(1)

    print(f"Connecté sur {port_name} — en attente du Pi...")
    print("(Lance StockageCrypto sur le Pi si pas encore fait)\n")

    while True:
        print("=== Menu Admin ===")
        print("  1 - Créer un utilisateur")
        print("  2 - Supprimer un utilisateur")
        print("  3 - Lister les utilisateurs")
        print("  4 - Afficher les algorithmes")
        print("  5 - Quitter (sortir maintenance)")
        try:
            choix = input("> ").strip()
        except (EOFError, KeyboardInterrupt):
            break

        if   choix == "1": creer_user(port)
        elif choix == "2": supprimer_user(port)
        elif choix == "3": lister_users(port)
        elif choix == "4": afficher_algos(port)
        elif choix == "5": quitter(port); break
        else: print("  1 à 5.")

    port.close()

if __name__ == "__main__":
    main()
