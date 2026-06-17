// Configuration de l'API — chargée depuis un fichier JSON au démarrage.

#ifndef CONFIG_H
#define CONFIG_H

#include <stdbool.h>
#include <stddef.h>

typedef struct {
    int    portServ;       // port HTTP d'écoute (ex: 8080)
    char  *addrServ;       // adresse de bind — mettre l'IP du tunnel WireGuard
    int    maxConnexions;  // sessions simultanées max — doit correspondre à SESSION_MAX
    int    dureeToken;     // durée de vie d'un token en secondes — doit correspondre à TOKEN_DUREE_SEC
    bool   vpnReqis;       // refuser les connexions hors VPN
    size_t maxFichierSz;   // taille max d'un fichier uploadé en octets
    char  *wgInterface;    // interface WireGuard à surveiller (ex: "wg0")
} Config;

Config *configLoad(const char *path);   // parse le JSON → alloue Config
void    configFree(Config *cfg);        // libère la mémoire
bool    configValid(const Config *cfg); // vérifie la cohérence des valeurs

#endif
