#include "comAPI.h"
#include "utils.h"
#include <sys/statvfs.h>

/* ════════════════════════════════════════════════════════════════════════
 *  NOTIFICATION STOCKAGE → API
 * ════════════════════════════════════════════════════════════════════════ */

/*
 * comAPI_envoyer_notif – Connecte au socket de notification de l'API et
 * envoie un code de notification (ex : NOTIF_MAINTENANCE).
 * Non-bloquant : si l'API n'écoute pas encore, on ignore l'erreur.
 */
int comAPI_envoyer_notif(CodeNotif code)
{
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return -1;

    struct sockaddr_un addr = {0};
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, SOCK_NOTIF_CHEMIN, sizeof(addr.sun_path) - 1);

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        close(fd);
        return -1;  // l'API n'écoute pas encore, on ignore
    }

    Notification notif = { .code = code };
    envoyer_exact(fd, &notif, sizeof(Notification));
    close(fd);
    return 0;
}

/* ════════════════════════════════════════════════════════════════════════
 *  CYCLE DE VIE DU SERVEUR IPC
 * ════════════════════════════════════════════════════════════════════════ */

/*
 * comAPI_init – Crée la Unix socket, la bind sur SOCK_CHEMIN et passe en
 * écoute.  Retourne le fd serveur (≥ 0) ou -1 en cas d'erreur.
 */
int comAPI_init(void)
{
    unlink(SOCK_CHEMIN);  // nettoyer un éventuel résidu de crash précédent

    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("comAPI_init: socket");
        return -1;
    }

    struct sockaddr_un addr = {0};
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, SOCK_CHEMIN, sizeof(addr.sun_path) - 1);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("comAPI_init: bind");
        close(fd);
        return -1;
    }

    chmod(SOCK_CHEMIN, 0600);  // accès réservé au propriétaire du process

    if (listen(fd, 8) < 0) {
        perror("comAPI_init: listen");
        close(fd);
        unlink(SOCK_CHEMIN);
        return -1;
    }

    return fd;
}

void comAPI_close(int fd)
{
    close(fd);
    unlink(SOCK_CHEMIN);
}

/* ════════════════════════════════════════════════════════════════════════
 *  LECTURE DE REQUÊTE / ENVOI DE RÉPONSE
 * ════════════════════════════════════════════════════════════════════════ */

/*
 * lireRequete – Lit une Requete depuis le fd d'un client API.
 * Structure de taille fixe → un seul recv suffit (géré par lire_exact).
 */
int lireRequete(int fd_client, Requete *req)
{
    ssize_t n = lire_exact(fd_client, req, sizeof(Requete));
    if (n != (ssize_t)sizeof(Requete)) {
        fprintf(stderr, "lireRequete: lecture incomplète (%zd/%zu octets)\n",
                n, sizeof(Requete));
        return -1;
    }
    return 0;
}

/*
 * envoyerReponse – Envoie une Reponse vers le client API.
 */
int envoyerReponse(int fd_client, int statut, const char *msg)
{
    Reponse rep = {0};
    rep.statut = statut;
    strncpy(rep.message, msg, sizeof(rep.message) - 1);

    ssize_t n = envoyer_exact(fd_client, &rep, sizeof(Reponse));
    if (n != (ssize_t)sizeof(Reponse)) {
        perror("envoyerReponse: send");
        return -1;
    }
    return 0;
}

/* ════════════════════════════════════════════════════════════════════════
 *  TRANSFERTS DE FICHIERS
 * ════════════════════════════════════════════════════════════════════════ */

/*
 * recevoirFichier – Reçoit un fichier envoyé par l'API (ACT_UPLOAD).
 *
 * nomUser : déjà résolu par le main via tokenValider() avant cet appel.
 *
 * Protocole :
 *   1. Lire EnteteFichier (taille fixe)
 *   2. Créer rep_dest/<nomUser>/ si besoin
 *   3. Écrire les `taille` octets dans rep_dest/<nomUser>/<nomFichier>
 *   4. Envoyer Reponse de confirmation
 */
int recevoirFichier(int fd_client, const char *rep_dest, const char *nomUser)
{
    EnteteFichier entete = {0};

    if (lire_exact(fd_client, &entete, sizeof(EnteteFichier))
            != (ssize_t)sizeof(EnteteFichier)) {
        envoyerReponse(fd_client, STATUT_ERR, "En-tête de fichier invalide");
        return -1;
    }

    /* Vérifier que le filesystem est réellement monté sur le point de montage.
     * On compare le st_dev du répertoire utilisateur avec celui de son parent :
     * s'ils sont identiques, rien n'est monté (écrire ici ciblerait la SD). */
    char rep_user_check[512];
    snprintf(rep_user_check, sizeof(rep_user_check), "%s%s", rep_dest, nomUser);
    struct stat st_mnt, st_parent;
    if (stat(rep_user_check, &st_mnt) < 0 || stat(rep_dest, &st_parent) < 0 ||
        st_mnt.st_dev == st_parent.st_dev) {
        envoyerReponse(fd_client, STATUT_ERR, "Conteneur non monté");
        return -1;
    }

    char rep_user[512], chemin_dest[768];
    snprintf(rep_user,    sizeof(rep_user),    "%s%s",  rep_dest, nomUser);
    snprintf(chemin_dest, sizeof(chemin_dest), "%s/%s", rep_user, entete.nomFichier);

    mkdir(rep_user, 0700);

    // Vérifier l'espace disque disponible avant de commencer l'écriture
    struct statvfs st;
    if (statvfs(rep_user, &st) == 0) {
        size_t dispo = (size_t)st.f_bavail * (size_t)st.f_bsize;
        if (entete.taille > dispo) {
            envoyerReponse(fd_client, UPLOAD_ERR_PLACE, "Espace insuffisant");
            return -1;
        }
    }

    FILE *f = fopen(chemin_dest, "wb");
    if (!f) {
        perror("recevoirFichier: fopen");
        envoyerReponse(fd_client, UPLOAD_ERR_ECRITURE, "Impossible de créer le fichier");
        return -1;
    }

    uint8_t buf[4096];
    size_t  restant = entete.taille;

    while (restant > 0) {
        size_t  a_lire = restant < sizeof(buf) ? restant : sizeof(buf);
        ssize_t n      = recv(fd_client, buf, a_lire, 0);
        if (n <= 0) {
            fclose(f);
            unlink(chemin_dest);
            envoyerReponse(fd_client, UPLOAD_ERR_ECRITURE, "Transfert interrompu");
            return -1;
        }
        if (fwrite(buf, 1, (size_t)n, f) != (size_t)n) {
            fclose(f);
            unlink(chemin_dest);
            envoyerReponse(fd_client, UPLOAD_ERR_ECRITURE, "Erreur écriture disque");
            return -1;
        }
        restant -= (size_t)n;
    }

    fclose(f);
    envoyerReponse(fd_client, UPLOAD_OK, "Fichier reçu");
    return 0;
}

/*
 * envoyerFichier – Envoie un fichier vers l'API (ACT_DOWNLOAD).
 *
 * Protocole :
 *   1. Ouvrir chemin_src, récupérer sa taille
 *   2. Envoyer EnteteFichier (token + nomFichier + taille)
 *   3. Envoyer les octets du fichier
 *   4. Attendre la Reponse de confirmation de l'API
 */
int envoyerFichier(int fd_client, const char *chemin_src, const char *token)
{
    FILE *f = fopen(chemin_src, "rb");
    if (!f) {
        perror("envoyerFichier: fopen");
        return -1;
    }

    fseek(f, 0, SEEK_END);
    long taille = ftell(f);
    rewind(f);

    if (taille < 0) {
        fclose(f);
        return -1;
    }

    EnteteFichier entete = {0};
    strncpy(entete.token, token, sizeof(entete.token) - 1);
    entete.taille = (size_t)taille;

    const char *nom = strrchr(chemin_src, '/');
    nom = nom ? nom + 1 : chemin_src;
    strncpy(entete.nomFichier, nom, sizeof(entete.nomFichier) - 1);

    if (envoyer_exact(fd_client, &entete, sizeof(EnteteFichier))
            != (ssize_t)sizeof(EnteteFichier)) {
        fclose(f);
        return -1;
    }

    uint8_t buf[4096];
    size_t  n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
        if (envoyer_exact(fd_client, buf, n) != (ssize_t)n) {
            fclose(f);
            return -1;
        }
    }

    fclose(f);

    Reponse rep = {0};
    if (lire_exact(fd_client, &rep, sizeof(Reponse)) != (ssize_t)sizeof(Reponse))
        return -1;

    if (rep.statut != STATUT_OK) {
        fprintf(stderr, "envoyerFichier: API a rejeté le fichier : %s\n",
                rep.message);
        return -1;
    }

    return 0;
}
