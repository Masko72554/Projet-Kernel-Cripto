#include "admin.h"
#include "utils.h"

/* ════════════════════════════════════════════════════════════════════════
 *  CYCLE DE VIE DU PORT SÉRIE
 * ════════════════════════════════════════════════════════════════════════ */

/*
 * admin_init – Ouvre ADMIN_PORT en mode raw à ADMIN_BAUDRATE.
 *
 * Mode raw : pas d'écho, pas de traitement des caractères de contrôle.
 * Le protocole est binaire (structs de taille fixe), pas une CLI texte.
 *
 * Retourne le fd ou -1 en cas d'erreur.
 */
int admin_init(void)
{
    int fd = open(ADMIN_PORT, O_RDWR | O_NOCTTY | O_SYNC);
    if (fd < 0) {
        perror("admin_init: open " ADMIN_PORT);
        return -1;
    }

    struct termios tty = {0};
    if (tcgetattr(fd, &tty) < 0) {
        perror("admin_init: tcgetattr");
        close(fd);
        return -1;
    }

    cfsetospeed(&tty, ADMIN_BAUDRATE);
    cfsetispeed(&tty, ADMIN_BAUDRATE);

    /* Mode raw : désactive tout traitement et écho */
    cfmakeraw(&tty);

    tty.c_cc[VMIN]  = 1;    // attendre au moins 1 octet avant de retourner
    tty.c_cc[VTIME] = 100; // 10 s sans données → read() retourne 0 → déconnexion détectée

    if (tcsetattr(fd, TCSANOW, &tty) < 0) {
        perror("admin_init: tcsetattr");
        close(fd);
        return -1;
    }

    return fd;
}

void admin_close(int fd)
{
    close(fd);
}

/* ════════════════════════════════════════════════════════════════════════
 *  COMMUNICATION
 * ════════════════════════════════════════════════════════════════════════ */

/*
 * admin_lire_requete – Lit une RequeteAdmin depuis le port série.
 * Structure de taille fixe → lecture bloquante jusqu'à réception complète.
 */
int admin_lire_requete(int fd, RequeteAdmin *req)
{
    ssize_t n = lire_exact(fd, req, sizeof(RequeteAdmin));
    if (n != (ssize_t)sizeof(RequeteAdmin)) {
        fprintf(stderr, "admin_lire_requete: lecture incomplète (%zd/%zu)\n",
                n, sizeof(RequeteAdmin));
        return -1;
    }
    return 0;
}

/*
 * admin_envoyer_reponse – Envoie une ReponseAdmin sur le port série.
 */
int admin_envoyer_reponse(int fd, int statut, const char *msg)
{
    ReponseAdmin rep = {0};
    rep.statut = statut;
    strncpy(rep.message, msg, sizeof(rep.message) - 1);

    ssize_t n = envoyer_exact(fd, &rep, sizeof(ReponseAdmin));
    if (n != (ssize_t)sizeof(ReponseAdmin)) {
        perror("admin_envoyer_reponse: write");
        return -1;
    }
    return 0;
}

/* ════════════════════════════════════════════════════════════════════════
 *  DISPATCHER
 * ════════════════════════════════════════════════════════════════════════ */

/*
 * admin_dispatcher – Exécute la commande reçue et envoie la réponse.
 *
 * Appelé depuis la boucle principale du thread admin dans main.c.
 * Toutes les opérations critiques (créer/supprimer des comptes) passent
 * ici et nulle part ailleurs.
 */
int admin_dispatcher(int fd, const RequeteAdmin *req)
{
    int  ret;
    char msg[128];

    switch (req->action) {

    case CMD_CREER:
        ret = creerUser(req->nomUser, req->mdp, req->algo);
        snprintf(msg, sizeof(msg),
                 ret == 0 ? "Conteneur créé pour '%s' (algo %d)" : "Échec création pour '%s'",
                 req->nomUser, req->algo);
        admin_envoyer_reponse(fd, ret == 0 ? ADMIN_STATUT_OK : ADMIN_STATUT_ERR, msg);
        return 0;

    case CMD_SUPPRIMER:
        ret = supprimerUser(req->nomUser);
        snprintf(msg, sizeof(msg),
                 ret == 0 ? "Conteneur '%s' supprimé" : "Échec suppression de '%s'",
                 req->nomUser);
        admin_envoyer_reponse(fd, ret == 0 ? ADMIN_STATUT_OK : ADMIN_STATUT_ERR, msg);
        return 0;

    case CMD_LISTER:
        listerUsers();
        /* TODO : capturer stdout via pipe+dup2 et l'inclure dans le message */
        admin_envoyer_reponse(fd, ADMIN_STATUT_OK, "Liste envoyée sur la console");
        return 0;

    case CMD_AFFICHER_ALGOS:
        afficher_algos();
        admin_envoyer_reponse(fd, ADMIN_STATUT_OK, "Algorithmes affichés");
        return 0;

    case CMD_QUITTER:
        admin_envoyer_reponse(fd, ADMIN_STATUT_OK, "Session admin terminée");
        return -1;  // signal au thread_admin de sortir du mode maintenance

    default:
        admin_envoyer_reponse(fd, ADMIN_STATUT_ERR, "Commande inconnue");
        return 0;
    }
}
