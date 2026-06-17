#include "vpnListener.h"
#include "tokenManager.h"
#include "ipcComm.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <stdatomic.h>

#define MAX_PAIRS_WG  4    // nombre max de pairs WireGuard attendus

static _Atomic int continuer = 1;

void vpnListener_stop(void)
{
    atomic_store(&continuer, 0);
}

/* ════════════════════════════════════════════════════════════════════════
 *  PARSING DE "wg show <iface> dump"
 *
 *  Format de chaque ligne pair (tab-séparé) :
 *    pubkey  preshared  endpoint  allowed-ips  last-handshake  rx  tx  keepalive
 *
 *  On considère un pair "actif" si last-handshake != 0 et récent.
 *  On extrait l'IP depuis allowed-ips (ex: "10.0.0.2/32" → "10.0.0.2").
 * ════════════════════════════════════════════════════════════════════════ */
static int pairs_actifs(char ips[MAX_PAIRS_WG][16])
{
    char cmd[64];
    snprintf(cmd, sizeof(cmd), "wg show %s dump 2>/dev/null", WG_INTERFACE);

    FILE *f = popen(cmd, "r");
    if (!f) return 0;

    char   ligne[512];
    int    nb    = 0;
    int    first = 1;
    time_t now   = time(NULL);

    while (fgets(ligne, sizeof(ligne), f) && nb < MAX_PAIRS_WG) {
        if (first) { first = 0; continue; }  // première ligne = interface, ignorer

        char pubkey[64], preshared[64], endpoint[64], allowed[64], keepalive[16];
        long long last_hs, rx, tx;

        if (sscanf(ligne, "%63s %63s %63s %63s %lld %lld %lld %15s",
                   pubkey, preshared, endpoint, allowed,
                   &last_hs, &rx, &tx, keepalive) < 5)
            continue;

        if (last_hs == 0) continue;
        if ((long long)now - last_hs > HANDSHAKE_TIMEOUT_SEC) continue;

        // "10.0.0.2/32" ou "10.0.0.2/32,10.0.0.3/32" → garder la première IP
        char ip_cidr[32] = {0};
        strncpy(ip_cidr, allowed, sizeof(ip_cidr) - 1);
        char *virgule = strchr(ip_cidr, ',');
        if (virgule) *virgule = '\0';
        char *slash = strchr(ip_cidr, '/');
        if (slash)   *slash   = '\0';

        strncpy(ips[nb++], ip_cidr, 15);
    }

    pclose(f);
    return nb;
}

/* ════════════════════════════════════════════════════════════════════════
 *  THREAD PRINCIPAL
 * ════════════════════════════════════════════════════════════════════════ */
void *vpnListener_thread(void *arg)
{
    (void)arg;

    while (atomic_load(&continuer)) {
        sleep(VPN_POLL_INTERVAL_SEC);
        if (!atomic_load(&continuer)) break;

        char actifs[MAX_PAIRS_WG][16];
        int  nb_actifs = pairs_actifs(actifs);

        SessionAPI snap[SESSION_MAX];
        int        nb_snap = sessionListerTous(snap, SESSION_MAX);

        for (int i = 0; i < nb_snap; i++) {
            int toujours_connecte = 0;
            for (int j = 0; j < nb_actifs; j++) {
                if (strcmp(snap[i].vpnIp, actifs[j]) == 0) {
                    toujours_connecte = 1;
                    break;
                }
            }

            if (!toujours_connecte) {
                fprintf(stderr, "[VPN] %s (%s) déconnecté — fermeture session\n",
                        snap[i].nomUser, snap[i].vpnIp);
                Reponse rep = {0};
                ipcFermerSession(snap[i].token, &rep);
                sessionSupprimer(snap[i].token);
            }
        }
    }

    return NULL;
}
