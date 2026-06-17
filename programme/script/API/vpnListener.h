// Surveillance des connexions WireGuard.
// Vérifie périodiquement les pairs actifs via "wg show".
// Si un pair disparaît, la session correspondante est fermée proprement.

#ifndef VPNLISTENER_H
#define VPNLISTENER_H

#define WG_INTERFACE          "wg0"
#define HANDSHAKE_TIMEOUT_SEC 190  // WireGuard renouvelle toutes les 180s, marge de 10s
#define VPN_POLL_INTERVAL_SEC  10  // fréquence de vérification

// Thread vpnListener — à lancer avec pthread_create au démarrage.
void *vpnListener_thread(void *arg);

// Signale au thread de s'arrêter proprement (depuis le gestionnaire de signal).
void  vpnListener_stop(void);

#endif
