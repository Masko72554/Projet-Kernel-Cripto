// Interface d'administration locale — connexion filaire (UART / /dev/ttyAMA0).
//
// Seul ce canal est autorisé à créer, supprimer et lister des conteneurs.
// Séparé de comAPI pour qu'un attaquant capable de forger des requêtes API
// ne puisse pas toucher à la gestion des comptes.

#ifndef ADMIN_H
#define ADMIN_H

#include "dmCrypt.h"
#include <termios.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>

#define ADMIN_PORT      "/dev/ttyAMA0"  // UART0 sur RPi (GPIO 14/15)
#define ADMIN_BAUDRATE  B115200

// Codes de commandes admin
typedef enum {
    CMD_CREER          = 1,
    CMD_SUPPRIMER      = 2,
    CMD_LISTER         = 3,
    CMD_AFFICHER_ALGOS = 4,
    CMD_QUITTER        = 5,  // fin de session admin, sortie du mode maintenance
} CmdAdmin;

#define ADMIN_STATUT_OK  0
#define ADMIN_STATUT_ERR 1

// ─── Requête admin (reçue sur le lien série) ──────────────────────────
typedef struct {
    CmdAdmin action;
    char     nomUser[64];
    char     mdp[128];
    int      algo;         // indice dans algorithmes[] (creerUser)
} RequeteAdmin;

// ─── Réponse admin (envoyée sur le lien série) ────────────────────────
typedef struct {
    int  statut;        // ADMIN_STATUT_OK ou ADMIN_STATUT_ERR
    char message[128];
} ReponseAdmin;

// ─── Cycle de vie du port série ───────────────────────────────────────
int  admin_init(void);      // ouvre et configure le port série → fd
void admin_close(int fd);   // ferme le fd

// ─── Communication ────────────────────────────────────────────────────
int  admin_lire_requete(int fd, RequeteAdmin *req);
int  admin_envoyer_reponse(int fd, int statut, const char *msg);

// ─── Dispatcher ───────────────────────────────────────────────────────
// Exécute la commande contenue dans req et envoie la réponse sur fd.
// Retourne 0 en fonctionnement normal, -1 si CMD_QUITTER reçu.
int admin_dispatcher(int fd, const RequeteAdmin *req);

#endif
