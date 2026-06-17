// API de stockage sécurisé — Julien Etcheverry
// Reçoit les requêtes HTTP des clients VPN et les transmet au module de stockage via IPC.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <errno.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/stat.h>

#include "libs/civetweb.h"
#include "handlers.h"
#include "tokenManager.h"
#include "vpnListener.h"
#include "config.h"
#include "../Stockage.Crypto/comAPI.h"   // SOCK_NOTIF_CHEMIN, Notification, NOTIF_MAINTENANCE

#define CONFIG_DEFAUT  "/etc/api_stockage/config.json"
#define PORT_DEFAUT    "8080"

static struct mg_context *ctx_web  = NULL;
static int                fd_notif = -1;
static pthread_t          tid_vpn;

/* ════════════════════════════════════════════════════════════════════════
 *  SIGNAL
 * ════════════════════════════════════════════════════════════════════════ */
static void gestionnaire_signal(int sig)
{
    (void)sig;
    fprintf(stderr, "\nArrêt propre de l'API...\n");

    vpnListener_stop();
    if (ctx_web)   mg_stop(ctx_web);
    if (fd_notif >= 0) close(fd_notif);
    unlink(SOCK_NOTIF_CHEMIN);

    exit(0);
}

/* ════════════════════════════════════════════════════════════════════════
 *  SOCKET DE NOTIFICATIONS (Stockage → API)
 *
 *  L'API écoute sur SOCK_NOTIF_CHEMIN.
 *  Le module de stockage s'y connecte pour envoyer NOTIF_MAINTENANCE.
 * ════════════════════════════════════════════════════════════════════════ */
static int init_notif_socket(void)
{
    unlink(SOCK_NOTIF_CHEMIN);

    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) { perror("notif: socket"); return -1; }

    struct sockaddr_un addr = {0};
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, SOCK_NOTIF_CHEMIN, sizeof(addr.sun_path) - 1);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("notif: bind"); close(fd); return -1;
    }
    chmod(SOCK_NOTIF_CHEMIN, 0600);

    if (listen(fd, 4) < 0) {
        perror("notif: listen"); close(fd); unlink(SOCK_NOTIF_CHEMIN); return -1;
    }
    return fd;
}

/* ════════════════════════════════════════════════════════════════════════
 *  MAIN
 * ════════════════════════════════════════════════════════════════════════ */
int main(int argc, char **argv)
{
    const char *config_path = (argc > 1) ? argv[1] : CONFIG_DEFAUT;

    // ── Config ────────────────────────────────────────────────────────
    Config *cfg = configLoad(config_path);
    if (!cfg)
        fprintf(stderr, "Config introuvable (%s), valeurs par défaut\n", config_path);

    if (cfg && !configValid(cfg)) {
        fprintf(stderr, "Config invalide — arrêt\n");
        configFree(cfg);
        return 1;
    }

    char port_str[16] = PORT_DEFAUT;
    if (cfg && cfg->portServ > 0)
        snprintf(port_str, sizeof(port_str), "%d", cfg->portServ);

    // ── Signaux ───────────────────────────────────────────────────────
    signal(SIGINT,  gestionnaire_signal);
    signal(SIGTERM, gestionnaire_signal);
    signal(SIGPIPE, SIG_IGN);

    // ── Sessions ──────────────────────────────────────────────────────
    sessionInit();

    // ── Socket de notifications ───────────────────────────────────────
    fd_notif = init_notif_socket();
    if (fd_notif < 0) {
        fprintf(stderr, "Impossible d'ouvrir le socket de notifications\n");
        configFree(cfg);
        return 1;
    }

    // ── Serveur HTTP (civetweb, 2 threads) ────────────────────────────
    const char *options[] = {
        "listening_ports", port_str,
        "num_threads",     "2",
        NULL
    };
    ctx_web = mg_start(NULL, NULL, options);
    if (!ctx_web) {
        fprintf(stderr, "Impossible de démarrer le serveur HTTP (port %s)\n", port_str);
        close(fd_notif);
        unlink(SOCK_NOTIF_CHEMIN);
        configFree(cfg);
        return 1;
    }

    mg_set_request_handler(ctx_web, "/login",    handler_login,    NULL);
    mg_set_request_handler(ctx_web, "/files",    handler_lister,   NULL);
    mg_set_request_handler(ctx_web, "/upload",   handler_upload,   NULL);
    mg_set_request_handler(ctx_web, "/download", handler_download, NULL);
    mg_set_request_handler(ctx_web, "/logout",   handler_logout,    NULL);
    mg_set_request_handler(ctx_web, "/delete",   handler_supprimer, NULL);

    // ── Thread vpnListener ────────────────────────────────────────────
    if (pthread_create(&tid_vpn, NULL, vpnListener_thread, NULL) != 0) {
        perror("main: pthread_create vpnListener");
        mg_stop(ctx_web);
        close(fd_notif);
        unlink(SOCK_NOTIF_CHEMIN);
        configFree(cfg);
        return 1;
    }
    pthread_detach(tid_vpn);

    printf("API démarrée | port: %s | notifs: %s\n", port_str, SOCK_NOTIF_CHEMIN);

    configFree(cfg);  // config copiée dans port_str, plus besoin

    // ── Boucle principale : notifications Stockage → API ─────────────
    // Le main se bloque sur accept() et ne se réveille que si Stockage
    // envoie une notification (ex. NOTIF_MAINTENANCE).
    while (1) {
        int fd_client = accept(fd_notif, NULL, NULL);
        if (fd_client < 0) {
            if (errno == EINTR) continue;
            perror("notif: accept");
            continue;
        }

        Notification notif = {0};
        ssize_t n = recv(fd_client, &notif, sizeof(Notification), 0);
        close(fd_client);

        if (n != (ssize_t)sizeof(Notification)) continue;

        if (notif.code == NOTIF_MAINTENANCE) {
            fprintf(stderr, "[MAINTENANCE] Notification reçue — toutes les sessions fermées\n");
            sessionVider();
        }
    }

    return 0;
}
