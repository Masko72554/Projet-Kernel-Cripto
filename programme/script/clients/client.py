#!/usr/bin/env python3
"""
Client de démonstration — Drive Sécurisé RPi4
Usage :
  python3 client.py           # attend le broadcast IP + connecte le VPN
  python3 client.py --no-vpn  # VPN déjà actif, se connecte directement à l'API
"""

import socket, subprocess, sys, os, re, argparse
try:
    import requests
except ImportError:
    print("Dépendance manquante : pip install requests")
    sys.exit(1)

WG_CONF    = "/home/julien/wg0_client.conf"
BCAST_PORT = 7777
VPN_IP     = "10.0.0.1"
BASE_URL   = f"http://{VPN_IP}:8080"

# ── WireGuard ────────────────────────────────────────────────────────────────

def attendre_broadcast():
    print("En attente du broadcast IP de la Raspberry Pi (UDP port 7777)...")
    print("(Lance broadcast_ip.sh sur le Pi si pas encore fait)\n")
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    sock.bind(("", BCAST_PORT))
    while True:
        data, _ = sock.recvfrom(256)
        msg = data.decode(errors="ignore").strip()
        if msg.startswith("RPI4_IP:"):
            ip = msg.split(":", 1)[1].strip()
            sock.close()
            print(f"IP reçue : {ip}")
            return ip

def connecter_vpn(ip):
    with open(WG_CONF, "r") as f:
        conf = f.read()
    conf = re.sub(r"Endpoint\s*=\s*\S+", f"Endpoint = {ip}:51820", conf)
    with open(WG_CONF, "w") as f:
        f.write(conf)
    print(f"Endpoint mis à jour → {ip}:51820")

    subprocess.run(["sudo", "wg-quick", "down", WG_CONF], capture_output=True)
    ret = subprocess.run(["sudo", "wg-quick", "up", WG_CONF],
                         capture_output=True, text=True)
    if ret.returncode != 0:
        print(f"Erreur WireGuard :\n{ret.stderr}")
        sys.exit(1)
    print("VPN connecté.\n")

# ── Appels API ───────────────────────────────────────────────────────────────

def api(method, route, token=None, **kwargs):
    headers = {"Authorization": f"Bearer {token}"} if token else {}
    try:
        r = getattr(requests, method)(f"{BASE_URL}{route}",
                                      headers=headers, timeout=15, **kwargs)
        return r
    except requests.exceptions.ConnectionError:
        print("  Impossible de joindre l'API.")
        return None

# ── Actions ──────────────────────────────────────────────────────────────────

def lister(token):
    r = api("get", "/files", token)
    if not r: return True
    if r.status_code == 401:
        print("  Session expirée.")
        return False
    fichiers = r.json().get("fichiers", [])
    if fichiers:
        for f in fichiers: print(f"  - {f}")
    else:
        print("  (aucun fichier)")
    return True

def uploader(token):
    chemin = input("  Chemin local : ").strip()
    if not os.path.isfile(chemin):
        print("  Fichier introuvable.")
        return True
    nom = os.path.basename(chemin)
    with open(chemin, "rb") as f:
        data = f.read()
    print(f"  Upload de {nom} ({len(data)} octets)...")
    r = api("post", f"/upload?fichier={nom}", token, data=data)
    if not r: return True
    if r.status_code == 401: return False
    print("  OK." if r.status_code == 200 else f"  Erreur : {r.json().get('erreur','')}")
    return True

def telecharger(token):
    nom = input("  Nom du fichier : ").strip()
    r = api("get", f"/download?fichier={nom}", token)
    if not r: return True
    if r.status_code == 401: return False
    if r.status_code == 200:
        dest = os.path.join(os.path.expanduser("~"), nom)
        with open(dest, "wb") as f:
            f.write(r.content)
        print(f"  Sauvegardé : {dest}")
    else:
        print(f"  Erreur : {r.json().get('erreur','')}")
    return True

def supprimer(token):
    nom = input("  Nom du fichier à supprimer : ").strip()
    r = api("delete", f"/delete?fichier={nom}", token)
    if not r: return True
    if r.status_code == 401: return False
    print("  Supprimé." if r.status_code == 200 else f"  Erreur : {r.json().get('erreur','')}")
    return True

def deconnecter(token):
    api("post", "/logout", token)
    print("  Déconnecté.")

# ── Login ────────────────────────────────────────────────────────────────────

def login():
    print("=" * 40)
    print("  Drive Sécurisé RPi4 — Connexion")
    print("=" * 40)
    while True:
        try:
            ligne = input("nomUtilisateur mdp : ").strip()
        except (EOFError, KeyboardInterrupt):
            sys.exit(0)
        parts = ligne.split(maxsplit=1)
        if len(parts) != 2:
            print("Format attendu : nomUtilisateur motdepasse\n")
            continue
        nomUser, mdp = parts
        r = api("post", "/login", json={"nomUser": nomUser, "mdp": mdp})
        if not r:
            continue
        if r.status_code == 200:
            token = r.json().get("token", "")
            print(f"\nBienvenue {r.json().get('nomUser')} !\n")
            return token
        print(f"Échec : {r.json().get('erreur', 'erreur inconnue')}\n")

# ── Menu ─────────────────────────────────────────────────────────────────────

def menu(token):
    print("\n--- Fichiers disponibles ---")
    lister(token)

    while True:
        print("\n  1 - Uploader un fichier")
        print("  2 - Télécharger un fichier")
        print("  3 - Supprimer un fichier")
        print("  4 - Quitter")
        try:
            choix = input("> ").strip()
        except (EOFError, KeyboardInterrupt):
            deconnecter(token)
            break

        if   choix == "1": ok = uploader(token)
        elif choix == "2": ok = telecharger(token)
        elif choix == "3": ok = supprimer(token)
        elif choix == "4": deconnecter(token); break
        else:
            print("  1, 2, 3 ou 4.")
            continue

        if not ok:
            print("  Session expirée, reconnexion...")
            token = login()

        print("\n--- Fichiers disponibles ---")
        lister(token)

# ── Main ─────────────────────────────────────────────────────────────────────

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--no-vpn", action="store_true",
                        help="Ne pas gérer le VPN (déjà connecté)")
    args = parser.parse_args()

    if not args.no_vpn:
        ip = input("IP de la Raspberry Pi (hotspot) : ").strip()
        connecter_vpn(ip)

    token = login()
    menu(token)
