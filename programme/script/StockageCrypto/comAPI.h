// Communication IPC entre le serveur API et le module de stockage chiffré.
// Canal : Unix Domain Socket (SOCK_STREAM) locale.
//
// Les opérations admin (créer/supprimer/lister des conteneurs) passent
// exclusivement par la connexion filaire → voir admin.h

#ifndef COMAPI_H
#define COMAPI_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/stat.h>

#define SOCK_CHEMIN  "/tmp/stockage_crypto.sock"

// Codes de requête IPC — le main dispatche en fonction de cette valeur.
// Protocole détaillé dans le rapport (partie X-C).
typedef enum {
    REQ_IDENT          = 1,
    REQ_LISTER         = 2,
    REQ_UPLOAD         = 3,
    REQ_DOWNLOAD       = 4,
    REQ_FERMER_SESSION = 5,
    REQ_SUPPRIMER      = 6,
    // Commandes admin locales (via socket Unix, sans UART)
    REQ_ADMIN_CREER        = 10,
    REQ_ADMIN_SUPPR_USER   = 11,
    REQ_ADMIN_LISTER_USERS = 12,
    REQ_ADMIN_ALGOS        = 13,
    REQ_ADMIN_QUITTER      = 14,
} CodeRequete;

// Codes de statut (voir rapport partie X-C pour la sémantique complète)
#define STATUT_OK            0
#define STATUT_ERR           1
#define STATUT_TOKEN_EXPIRE -2   // token inconnu ou expiré → l'API doit ré-authentifier
#define IDENT_NON_TROUVE     0
#define IDENT_OK             1
#define UPLOAD_OK            1
#define UPLOAD_ERR_ECRITURE  0
#define UPLOAD_ERR_PLACE    -1

// ─── Token de session ─────────────────────────────────────────────────
// Table et compteur gérés dans main.c (multi-thread + politique de limite).
typedef struct {
    char   valeur[37];   // UUID 36 chars + '\0'
    char   nomUser[64];  // utilisateur associé
    time_t expireLe;     // 0 = pas d'expiration
} TokenSession;

// ─── Structures IPC (taille fixe → un seul send/recv) ─────────────────
typedef struct {
    CodeRequete code;
    char        token[37];
    char        nomUser[64];
    char        mdp[128];
    char        nomFichier[256];
} Requete;

typedef struct {
    int  statut;
    char message[128];
} Reponse;

// Préambule envoyé avant les octets bruts d'un fichier (upload et download)
typedef struct {
    char   token[37];
    char   nomFichier[256];
    size_t taille;
} EnteteFichier;

// ─── Notification stockage → API (sens inverse) ───────────────────────
// Chemin de la socket sur laquelle l'API écoute les notifications du stockage
#define SOCK_NOTIF_CHEMIN  "/tmp/api_notifications.sock"

#define STATUT_MAINTENANCE  2  // le module est en maintenance, déconnecter l'utilisateur

typedef enum {
    NOTIF_MAINTENANCE = 1,
} CodeNotif;

typedef struct {
    CodeNotif code;
} Notification;

int comAPI_envoyer_notif(CodeNotif code);

// ─── Cycle de vie du serveur IPC ──────────────────────────────────────
int  comAPI_init(void);     // crée la socket, bind, listen → fd serveur
void comAPI_close(int fd);  // ferme fd et supprime le fichier socket

// ─── Lecture / réponse ────────────────────────────────────────────────
int  lireRequete(int fd_client, Requete *req);
int  envoyerReponse(int fd_client, int statut, const char *msg);

// ─── Transferts de fichiers ───────────────────────────────────────────
// nomUser fourni par le main (résolu depuis le token avant l'appel)
int  recevoirFichier(int fd_client, const char *rep_dest, const char *nomUser);
int  envoyerFichier(int fd_client, const char *chemin_src, const char *token);

#endif
