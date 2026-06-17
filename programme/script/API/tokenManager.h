// Gestion des sessions API.
// Le token est généré côté Stockage et renvoyé à l'API après IDENT_OK.
// L'API le conserve pour identifier les sessions HTTP actives et l'inclure
// dans chaque requête IPC vers le module de stockage.

#ifndef TOKEN_MANAGER_H
#define TOKEN_MANAGER_H

#include <time.h>
#include <pthread.h>

#define SESSION_MAX   2    // doit correspondre à MAX_SESSIONS côté Stockage
#define TOKEN_LEN     36   // 36 chars hex + '\0'
#define DUREE_GRACE   30   // secondes accordées pour ré-authentification après TOKEN_EXPIRE

typedef struct {
    char   token[TOKEN_LEN + 1];
    char   nomUser[64];
    char   vpnIp[16];      // IP du tunnel WireGuard (ex: "10.0.0.2") — pour le vpnListener
    time_t expireLe;       // copie de l'expiration Stockage (mis à jour à chaque requête)
} SessionAPI;

// ─── Cycle de vie ─────────────────────────────────────────────────────────
void sessionInit(void);   // initialise la table (appelé une fois au démarrage)

// ─── Modification (thread-safe) ───────────────────────────────────────────
// Ajoute la session reçue après IDENT_OK. Retourne 0 ou -1 si table pleine.
int  sessionAjouter(const char *token, const char *nomUser,
                    const char *vpnIp, time_t expireLe);

// Supprime une session (déconnexion volontaire ou TOKEN_EXPIRE reçu de Stockage).
void sessionSupprimer(const char *token);

// Supprime toutes les sessions (notification NOTIF_MAINTENANCE reçue de Stockage).
void sessionVider(void);

// ─── Lecture (thread-safe) ────────────────────────────────────────────────
// Copie les données de la session dans *out. Retourne 0 si trouvée, -1 sinon.
int sessionTrouver(const char *token, SessionAPI *out);

// Copie un snapshot de toutes les sessions dans buf (taille max n).
// Retourne le nombre de sessions copiées. Thread-safe.
int sessionListerTous(SessionAPI *buf, int n);

#endif
