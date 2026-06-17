#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdatomic.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <dirent.h>
#include <pthread.h>
#include <errno.h>
#include <time.h>
#include <sys/stat.h>

#include "comAPI.h"
#include "admin.h"
#include "dmCrypt.h"

/* ─── Configuration ─────────────────────────────────────────────────── */
#define TOKEN_DUREE_SEC  180
#define TOKEN_LEN        36   // 18 octets → 36 chars hex

/* ════════════════════════════════════════════════════════════════════════
 *  LISTE CIRCULAIRE DES SOURCES RNG
 *
 *  Chaque AlgoAlea décrit une source d'aléa. Le pointeur `suivant` ferme
 *  la boucle : random → hwrng → jitterentropy → random → ...
 *  Seul le thread principal accède à rng_courant → zéro mutex nécessaire.
 * ════════════════════════════════════════════════════════════════════════ */
typedef struct AlgoAlea {
    const char      *nom;
    const char      *chemin;    // chemin vers le device
    struct AlgoAlea *suivant;
} AlgoAlea;

static AlgoAlea  rng_random  = { "random",        "/dev/random",        NULL };
static AlgoAlea  rng_hwrng   = { "hwrng",          "/dev/hwrng",         NULL };
static AlgoAlea  rng_jitter  = { "jitterentropy",  "/dev/jitterentropy", NULL };
static AlgoAlea *rng_courant = &rng_random;

/* ─── État global ───────────────────────────────────────────────────── */

// Table des sessions : accès exclusif au thread principal → pas de mutex
static TokenSession sessions[2];
static int MAX_SESSIONS = 2;
static int          nb_sessions = 0;

// Compteur de workers actifs : partagé main ↔ workers → atomic
static _Atomic int  nb_threads_actifs = 0;
static int          max_threads       = 3;   // recalculé dans main()

static volatile int mode_maintenance  = 0;
static int          fd_serveur        = -1;


/* ════════════════════════════════════════════════════════════════════════
 *  GÉNÉRATION DE TOKEN
 *  Appelée uniquement par le thread principal.
 * ════════════════════════════════════════════════════════════════════════ */
static int generer_token(char *out, size_t sz)
{
    if (sz < TOKEN_LEN + 1) return -1;

    const char *source = rng_courant->chemin;
    rng_courant = rng_courant->suivant;  // rotation vers la source suivante

    uint8_t buf[TOKEN_LEN / 2];
    int fd = open(source, O_RDONLY | O_NONBLOCK);
    if (fd < 0)
        fd = open("/dev/urandom", O_RDONLY);  // fallback si module absent
    if (fd < 0) return -1;

    ssize_t n = read(fd, buf, sizeof(buf));
    close(fd);
    if (n != (ssize_t)sizeof(buf)) return -1;

    for (size_t i = 0; i < sizeof(buf); i++)
        snprintf(out + i * 2, 3, "%02x", buf[i]);
    out[TOKEN_LEN] = '\0';
    return 0;
}

/* ════════════════════════════════════════════════════════════════════════
 *  GESTION DES SESSIONS
 *  Toutes ces fonctions sont appelées exclusivement par le thread principal.
 * ════════════════════════════════════════════════════════════════════════ */
static int tokenAjouter(const char *valeur, const char *nomUser)
{
    if (nb_sessions >= MAX_SESSIONS) return -1;
    TokenSession *s = &sessions[nb_sessions++];
    strncpy(s->valeur,  valeur,  sizeof(s->valeur)  - 1);
    strncpy(s->nomUser, nomUser, sizeof(s->nomUser) - 1);
    s->expireLe = time(NULL) + TOKEN_DUREE_SEC;
    return 0;
}

/*
 * tokenValider – Vérifie le token et remet le timer à zéro si valide.
 * Si expiré, ferme le conteneur et retire la session.
 */
static int tokenValider(const char *valeur, char *nomUser_out, size_t sz)
{
    time_t now = time(NULL);
    for (int i = 0; i < nb_sessions; i++) {
        if (strcmp(sessions[i].valeur, valeur) != 0) continue;

        if (sessions[i].expireLe < now) {
            fermerUser(sessions[i].nomUser);
            sessions[i] = sessions[--nb_sessions];
            return -1;
        }
        sessions[i].expireLe = now + TOKEN_DUREE_SEC;  // reset timer
        if (nomUser_out) strncpy(nomUser_out, sessions[i].nomUser, sz - 1);
        return 0;
    }
    return -1;
}

static void tokenSupprimer(const char *valeur)
{
    for (int i = 0; i < nb_sessions; i++) {
        if (strcmp(sessions[i].valeur, valeur) == 0) {
            sessions[i] = sessions[--nb_sessions];
            return;
        }
    }
}

static void tokenNettoyerExpires(void)
{
    time_t now = time(NULL);
    int i = 0;
    while (i < nb_sessions) {
        if (sessions[i].expireLe < now) {
            fermerUser(sessions[i].nomUser);
            sessions[i] = sessions[--nb_sessions];
        } else {
            i++;
        }
    }
}

/* ════════════════════════════════════════════════════════════════════════
 *  MODE MAINTENANCE
 * ════════════════════════════════════════════════════════════════════════ */
static void entrer_maintenance(void)
{
    mode_maintenance = 1;
    int nb = nb_sessions;
    for (int i = 0; i < nb; i++)
        fermerUser(sessions[i].nomUser);
    nb_sessions = 0;
    comAPI_envoyer_notif(NOTIF_MAINTENANCE);
    fprintf(stderr, "[MAINTENANCE] Mode activé — %d session(s) fermée(s)\n", nb);
    FILE *console = fopen("/dev/console", "w");
    if (console) {
        fprintf(console, "[STOCKAGE] Passage en mode maintenance\n");
        fclose(console);
    }
}

static void sortir_maintenance(void)
{
    mode_maintenance = 0;
    fprintf(stderr, "[MAINTENANCE] Mode désactivé\n");
}

static void traiter_admin(int fd_client, const Requete *req)
{
    switch (req->code) {

    case REQ_ADMIN_CREER: {
        if (!mode_maintenance) entrer_maintenance();
        int algo = (req->nomFichier[0] >= '0' && req->nomFichier[0] <= '2')
                   ? req->nomFichier[0] - '0' : 2;
        int ret = creerUser(req->nomUser, req->mdp, algo);
        envoyerReponse(fd_client,
                       ret == 0 ? STATUT_OK : STATUT_ERR,
                       ret == 0 ? "Utilisateur créé" : "Échec création");
        break;
    }

    case REQ_ADMIN_SUPPR_USER: {
        if (!mode_maintenance) entrer_maintenance();
        int ret = supprimerUser(req->nomUser);
        envoyerReponse(fd_client,
                       ret == 0 ? STATUT_OK : STATUT_ERR,
                       ret == 0 ? "Utilisateur supprimé" : "Échec suppression");
        break;
    }

    case REQ_ADMIN_LISTER_USERS: {
        char liste[120] = {0};
        DIR *d = opendir(PATH_CONT);
        if (d) {
            struct dirent *ent;
            while ((ent = readdir(d)) != NULL) {
                size_t len = strlen(ent->d_name);
                if (len > 4 && strcmp(ent->d_name + len - 4, ".img") == 0) {
                    strncat(liste, ent->d_name, len - 4);
                    strncat(liste, "\n", sizeof(liste) - strlen(liste) - 1);
                }
            }
            closedir(d);
        }
        envoyerReponse(fd_client, STATUT_OK, liste[0] ? liste : "(aucun)");
        break;
    }

    case REQ_ADMIN_ALGOS: {
        char buf[120] = {0};
        for (int i = 0; i < NB_ALGOS; i++) {
            char ligne[40];
            snprintf(ligne, sizeof(ligne), "[%d] %s\n", i, algorithmes[i].nom);
            strncat(buf, ligne, sizeof(buf) - strlen(buf) - 1);
        }
        envoyerReponse(fd_client, STATUT_OK, buf);
        break;
    }

    case REQ_ADMIN_QUITTER:
        if (mode_maintenance) sortir_maintenance();
        envoyerReponse(fd_client, STATUT_OK, "Maintenance terminée");
        break;

    default:
        envoyerReponse(fd_client, STATUT_ERR, "Commande inconnue");
        break;
    }
}

/* ════════════════════════════════════════════════════════════════════════
 *  WORKERS (sous-traitants)
 *
 *  Chaque worker reçoit le fd d'une connexion + les infos nécessaires,
 *  traite UNE requête, envoie la réponse et meurt.
 * ════════════════════════════════════════════════════════════════════════ */
typedef struct {
    int         fd;
    CodeRequete code;
    char        nomUser[64];
    char        nomFichier[256];
    char        token[TOKEN_LEN + 1];  // nécessaire pour l'EnteteFichier (download)
} ArgWorker;

static void *worker(void *arg)
{
    ArgWorker *a = (ArgWorker *)arg;

    switch (a->code) {

    case REQ_LISTER: {
        char chemin[MAX_PATH_LEN];
        snprintf(chemin, sizeof(chemin), "%s%s/", PATH_MNT, a->nomUser);

        DIR *d = opendir(chemin);
        if (!d) {
            envoyerReponse(a->fd, STATUT_ERR, "Dossier inaccessible");
            break;
        }
        char           liste[512] = {0};
        size_t         pos = 0;
        struct dirent *ent;
        while ((ent = readdir(d)) != NULL) {
            if (ent->d_name[0] == '.') continue;
            size_t len = strlen(ent->d_name);
            if (pos + len + 2 > sizeof(liste) - 1) break;
            memcpy(liste + pos, ent->d_name, len);
            pos += len;
            liste[pos++] = '\n';
        }
        closedir(d);
        envoyerReponse(a->fd, STATUT_OK, liste);
        break;
    }

    case REQ_UPLOAD:
        recevoirFichier(a->fd, PATH_MNT, a->nomUser);
        // recevoirFichier envoie lui-même la réponse (UPLOAD_*)

        if (a->nomFichier[0]) {
            char chemin_plain[MAX_PATH_LEN], chemin_img[MAX_PATH_LEN];
            snprintf(chemin_plain, sizeof(chemin_plain), "%s%s/%s", PATH_MNT, a->nomUser, a->nomFichier);
            snprintf(chemin_img,   sizeof(chemin_img),   "%s%s.img", PATH_CONT, a->nomUser);

            char algo[64] = "inconnu";
            obtenirAlgoConteneur(a->nomUser, algo, sizeof(algo));

            double h_plain = calculer_entropie_shannon(chemin_plain, 1024 * 1024);
            double h_crypt = calculer_entropie_shannon(chemin_img,   1024 * 1024);

            FILE *f = fopen("/var/log/entropy.log", "a");
            if (f) {
                time_t now = time(NULL);
                char ts[32];
                strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", localtime(&now));
                fprintf(f, "{\"timestamp\":\"%s\",\"user\":\"%s\",\"fichier\":\"%s\","
                           "\"algo\":\"%s\",\"H_plaintext\":%.4f,\"H_ciphertext\":%.4f}\n",
                        ts, a->nomUser, a->nomFichier, algo, h_plain, h_crypt);
                fclose(f);
            }
        }
        break;

    case REQ_DOWNLOAD: {
        char src[MAX_PATH_LEN];
        snprintf(src, sizeof(src), "%s%s/%s", PATH_MNT, a->nomUser, a->nomFichier);
        if (envoyerFichier(a->fd, src, a->token) < 0)
            envoyerReponse(a->fd, STATUT_ERR, "Fichier introuvable");
        break;
    }

    case REQ_SUPPRIMER: {
        char chemin[MAX_PATH_LEN];
        snprintf(chemin, sizeof(chemin), "%s%s/%s", PATH_MNT, a->nomUser, a->nomFichier);
        if (unlink(chemin) == 0)
            envoyerReponse(a->fd, STATUT_OK, "Fichier supprimé");
        else
            envoyerReponse(a->fd, STATUT_ERR, "Fichier introuvable");
        break;
    }

    default:
        envoyerReponse(a->fd, STATUT_ERR, "Code requête inconnu");
        break;
    }

    close(a->fd);
    atomic_fetch_sub(&nb_threads_actifs, 1);
    free(a);
    return NULL;
}

/* ════════════════════════════════════════════════════════════════════════
 *  THREAD ADMIN (connexion filaire UART)
 * ════════════════════════════════════════════════════════════════════════ */
static void *thread_admin(void *arg)
{
    (void)arg;
    while (1) {
        int fd_uart = admin_init();
        if (fd_uart < 0) { sleep(2); continue; }

        // Attendre la première requête avant d'entrer en maintenance.
        // Si rien n'arrive dans le délai VTIME (10s), on referme sans rien déclencher.
        RequeteAdmin req = {0};
        if (admin_lire_requete(fd_uart, &req) < 0) {
            admin_close(fd_uart);
            continue;
        }

        // Première commande reçue → connexion admin réelle → maintenance
        entrer_maintenance();
        admin_dispatcher(fd_uart, &req);

        while (admin_lire_requete(fd_uart, &req) == 0)
            if (admin_dispatcher(fd_uart, &req) < 0) break;

        admin_close(fd_uart);
        sortir_maintenance();
    }
    return NULL;
}

/* ════════════════════════════════════════════════════════════════════════
 *  SIGNAL & MAIN
 * ════════════════════════════════════════════════════════════════════════ */
static void gestionnaire_signal(int sig)
{
    (void)sig;
    fprintf(stderr, "\nArrêt propre du module de stockage...\n");
    if (fd_serveur >= 0) comAPI_close(fd_serveur);
    exit(0);
}

int main(void)
{
    // Fermer la liste circulaire RNG
    rng_random.suivant = &rng_hwrng;
    rng_hwrng.suivant  = &rng_jitter;
    rng_jitter.suivant = &rng_random;

    // Budget : (nb_coeurs × 2) / 2 − 1 = nb_coeurs − 1 workers (3 sur RPi4)
    long nb_coeurs = sysconf(_SC_NPROCESSORS_ONLN);
    max_threads    = (int)(nb_coeurs > 1 ? nb_coeurs - 1 : 1);

    signal(SIGINT,  gestionnaire_signal);
    signal(SIGTERM, gestionnaire_signal);
    signal(SIGPIPE, SIG_IGN);

    pthread_t tid_admin;
    if (pthread_create(&tid_admin, NULL, thread_admin, NULL) != 0) {
        perror("main: pthread_create admin");
        return 1;
    }
    pthread_detach(tid_admin);

    fd_serveur = comAPI_init();
    if (fd_serveur < 0) {
        fprintf(stderr, "main: impossible d'initialiser le serveur IPC\n");
        return 1;
    }
    printf("Module de stockage démarré | socket: %s | workers max: %d\n",
           SOCK_CHEMIN, max_threads);

    /* ── Boucle principale ─────────────────────────────────────────────
     * Le thread principal est le seul à lire sur le socket.
     * Il traite REQ_IDENT et REQ_FERMER_SESSION en direct,
     * et délègue les opérations lourdes à des workers éphémères.        */
    while (1) {
        tokenNettoyerExpires();

        int fd_client = accept(fd_serveur, NULL, NULL);
        if (fd_client < 0) {
            if (errno == EINTR) continue;
            perror("main: accept");
            continue;
        }

        Requete req = {0};
        if (lireRequete(fd_client, &req) < 0) {
            close(fd_client);
            continue;
        }

        // Commandes admin : bypass maintenance et token, traitées en direct
        if (req.code >= REQ_ADMIN_CREER && req.code <= REQ_ADMIN_QUITTER) {
            traiter_admin(fd_client, &req);
            close(fd_client);
            continue;
        }

        if (mode_maintenance) {
            envoyerReponse(fd_client, STATUT_MAINTENANCE, "Mode maintenance");
            close(fd_client);
            continue;
        }

        /* ── REQ_IDENT : authentification + génération token ─────────── */
        if (req.code == REQ_IDENT) {
            if (ouvrirUser(req.nomUser, req.mdp) == 0) {
                char token[TOKEN_LEN + 1] = {0};
                if (generer_token(token, sizeof(token)) == 0
                        && tokenAjouter(token, req.nomUser) == 0) {
                    envoyerReponse(fd_client, IDENT_OK, token);
                } else {
                    fermerUser(req.nomUser);
                    envoyerReponse(fd_client, STATUT_ERR, "Erreur interne");
                }
            } else {
                envoyerReponse(fd_client, IDENT_NON_TROUVE, "");
            }
            close(fd_client);
            continue;
        }

        /* ── Toutes les autres requêtes : validation token ────────────── */
        char nomUser[64] = {0};
        if (tokenValider(req.token, nomUser, sizeof(nomUser)) < 0) {
            envoyerReponse(fd_client, STATUT_TOKEN_EXPIRE, "Token invalide ou expiré");
            close(fd_client);
            continue;
        }

        /* ── REQ_FERMER_SESSION : inline ─────────────────────────────── */
        if (req.code == REQ_FERMER_SESSION) {
            fermerUser(nomUser);
            tokenSupprimer(req.token);
            envoyerReponse(fd_client, STATUT_OK, "Session fermée");
            close(fd_client);
            continue;
        }

        /* ── Opérations lourdes : délégation à un worker ─────────────── */
        if (atomic_load(&nb_threads_actifs) >= max_threads) {
            envoyerReponse(fd_client, STATUT_ERR, "Serveur saturé, réessayez");
            close(fd_client);
            continue;
        }

        ArgWorker *arg = malloc(sizeof(ArgWorker));
        if (!arg) { close(fd_client); continue; }

        arg->fd   = fd_client;
        arg->code = req.code;
        strncpy(arg->nomUser,    nomUser,        sizeof(arg->nomUser)    - 1);
        strncpy(arg->nomFichier, req.nomFichier, sizeof(arg->nomFichier) - 1);
        strncpy(arg->token,      req.token,      sizeof(arg->token)      - 1);

        pthread_t tid;
        if (pthread_create(&tid, NULL, worker, arg) != 0) {
            perror("main: pthread_create worker");
            free(arg);
            close(fd_client);
            continue;
        }
        atomic_fetch_add(&nb_threads_actifs, 1);
        pthread_detach(tid);
    }

    comAPI_close(fd_serveur);
    return 0;
}
