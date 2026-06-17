#!/usr/bin/env python3
"""
Client administration local — Drive Sécurisé RPi4
A lancer directement sur la Raspberry Pi (console ou SSH).
Usage : python3 /usr/local/admin_local.py
"""

import socket
import struct
import os

SOCK_PATH    = "/tmp/stockage_crypto.sock"
LOG_ENTROPIE = "/var/log/entropie.log"

# Requete : CodeRequete(int) + token[37] + nomUser[64] + mdp[128] + nomFichier[256]
# + 3 octets de padding (sizeof = 492 sur aarch64, multiple de 4)
REQ_FORMAT = '=i37s64s128s256s3x'
# Reponse  : statut(int) + message[128]
REP_FORMAT = '=i128s'
REQ_SIZE   = struct.calcsize(REQ_FORMAT)   # 492
REP_SIZE   = struct.calcsize(REP_FORMAT)   # 132

REQ_ADMIN_CREER        = 10
REQ_ADMIN_SUPPR_USER   = 11
REQ_ADMIN_LISTER_USERS = 12
REQ_ADMIN_QUITTER      = 14

ALGOS = {0: "aes-gcm", 1: "chacha20-poly1305", 2: "aes-xts-256 (défaut)"}

# ── Helpers ───────────────────────────────────────────────────────────────────

def envoyer(code, nomUser="", mdp="", algo=2):
    data = struct.pack(REQ_FORMAT,
                       code,
                       b'\x00' * 37,
                       nomUser.encode()[:64].ljust(64, b'\x00'),
                       mdp.encode()[:128].ljust(128, b'\x00'),
                       str(algo).encode()[:256].ljust(256, b'\x00'))
    try:
        sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        sock.settimeout(120)
        sock.connect(SOCK_PATH)
        sock.sendall(data)
        rep = b''
        while len(rep) < REP_SIZE:
            chunk = sock.recv(REP_SIZE - len(rep))
            if not chunk:
                break
            rep += chunk
        sock.close()
        statut, message = struct.unpack(REP_FORMAT, rep)
        return statut, message.rstrip(b'\x00').decode(errors='replace')
    except Exception as e:
        return -1, str(e)

# ── Actions ───────────────────────────────────────────────────────────────────

def creer_user():
    nomUser = input("  Nom d'utilisateur : ").strip()
    mdp     = input("  Mot de passe      : ").strip()
    print("  Algorithmes :")
    for k, v in ALGOS.items():
        print(f"    {k} - {v}")
    try:
        algo = int(input("  Choix algo (0/1/2, défaut=2) : ").strip() or "2")
    except ValueError:
        algo = 2
    statut, msg = envoyer(REQ_ADMIN_CREER, nomUser, mdp, algo)
    print(f"  {'OK' if statut == 0 else 'ERREUR'} : {msg}")

def supprimer_user():
    nomUser = input("  Nom d'utilisateur à supprimer : ").strip()
    statut, msg = envoyer(REQ_ADMIN_SUPPR_USER, nomUser)
    print(f"  {'OK' if statut == 0 else 'ERREUR'} : {msg}")

def lister_users():
    statut, msg = envoyer(REQ_ADMIN_LISTER_USERS)
    print(f"  Conteneurs :\n{msg}")

def afficher_logs_entropie():
    if not os.path.exists(LOG_ENTROPIE):
        print(f"  Fichier introuvable : {LOG_ENTROPIE}")
        return
    with open(LOG_ENTROPIE, "r") as f:
        contenu = f.read()
    print(contenu if contenu.strip() else "  (fichier vide)")

def quitter():
    envoyer(REQ_ADMIN_QUITTER)
    print("  Session admin fermée — mode maintenance désactivé.")

# ── Main ──────────────────────────────────────────────────────────────────────

def main():
    if not os.path.exists(SOCK_PATH):
        print(f"Erreur : {SOCK_PATH} introuvable. StockageCrypto est-il lancé ?")
        return

    print("=== Admin Local — Drive Sécurisé RPi4 ===\n")

    print("--- Utilisateurs enregistrés ---")
    lister_users()

    while True:
        print("\n  1 - Créer un utilisateur")
        print("  2 - Supprimer un utilisateur")
        print("  3 - Afficher logs d'entropie")
        print("  4 - Quitter (sortir maintenance)")
        try:
            choix = input("> ").strip()
        except (EOFError, KeyboardInterrupt):
            print()
            break
        if   choix == "1": creer_user()
        elif choix == "2": supprimer_user()
        elif choix == "3": afficher_logs_entropie()
        elif choix == "4": quitter(); break
        else: print("  1 à 4 uniquement.")
        print()
        print("--- Utilisateurs enregistrés ---")
        lister_users()

if __name__ == "__main__":
    main()
