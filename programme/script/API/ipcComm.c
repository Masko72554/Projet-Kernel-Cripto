#include "ipcComm.h"
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

/* ─── Helpers I/O ────────────────────────────────────────────────────────── */

static ssize_t envoyer_exact(int fd, const void *buf, size_t n)
{
    size_t envoye = 0;
    while (envoye < n) {
        ssize_t s = send(fd, (const char *)buf + envoye, n - envoye, 0);
        if (s <= 0) return -1;
        envoye += (size_t)s;
    }
    return (ssize_t)envoye;
}

static ssize_t lire_exact(int fd, void *buf, size_t n)
{
    size_t lu = 0;
    while (lu < n) {
        ssize_t r = recv(fd, (char *)buf + lu, n - lu, 0);
        if (r <= 0) return -1;
        lu += (size_t)r;
    }
    return (ssize_t)lu;
}

/* ─── Connexion ──────────────────────────────────────────────────────────── */

static int connecter_stockage(void)
{
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return -1;

    struct sockaddr_un addr = {0};
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, SOCK_CHEMIN, sizeof(addr.sun_path) - 1);

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("ipcComm: connect");
        close(fd);
        return -1;
    }
    return fd;
}

/* ─── Requêtes simples ───────────────────────────────────────────────────── */

int ipcIdent(const char *nomUser, const char *mdp, Reponse *rep)
{
    int fd = connecter_stockage();
    if (fd < 0) return -1;

    Requete req = {0};
    req.code = REQ_IDENT;
    strncpy(req.nomUser, nomUser, sizeof(req.nomUser) - 1);
    strncpy(req.mdp,     mdp,     sizeof(req.mdp)     - 1);

    int ok = envoyer_exact(fd, &req, sizeof(req)) == (ssize_t)sizeof(req)
          && lire_exact(fd, rep, sizeof(Reponse))  == (ssize_t)sizeof(Reponse);
    close(fd);
    return ok ? 0 : -1;
}

int ipcLister(const char *token, Reponse *rep)
{
    int fd = connecter_stockage();
    if (fd < 0) return -1;

    Requete req = {0};
    req.code = REQ_LISTER;
    strncpy(req.token, token, sizeof(req.token) - 1);

    int ok = envoyer_exact(fd, &req, sizeof(req)) == (ssize_t)sizeof(req)
          && lire_exact(fd, rep, sizeof(Reponse))  == (ssize_t)sizeof(Reponse);
    close(fd);
    return ok ? 0 : -1;
}

int ipcFermerSession(const char *token, Reponse *rep)
{
    int fd = connecter_stockage();
    if (fd < 0) return -1;

    Requete req = {0};
    req.code = REQ_FERMER_SESSION;
    strncpy(req.token, token, sizeof(req.token) - 1);

    int ok = envoyer_exact(fd, &req, sizeof(req)) == (ssize_t)sizeof(req)
          && lire_exact(fd, rep, sizeof(Reponse))  == (ssize_t)sizeof(Reponse);
    close(fd);
    return ok ? 0 : -1;
}

int ipcSupprimer(const char *token, const char *nomFichier, Reponse *rep)
{
    int fd = connecter_stockage();
    if (fd < 0) return -1;

    Requete req = {0};
    req.code = REQ_SUPPRIMER;
    strncpy(req.token,      token,      sizeof(req.token)      - 1);
    strncpy(req.nomFichier, nomFichier, sizeof(req.nomFichier) - 1);

    int ok = envoyer_exact(fd, &req, sizeof(req)) == (ssize_t)sizeof(req)
          && lire_exact(fd, rep, sizeof(Reponse))  == (ssize_t)sizeof(Reponse);
    close(fd);
    return ok ? 0 : -1;
}

/* ─── Upload ─────────────────────────────────────────────────────────────── */

/*
 * Séquence côté API :
 *   1. Envoyer Requete (REQ_UPLOAD)
 *   2. Envoyer EnteteFichier (token + nomFichier + taille)
 *   3. Envoyer les octets du fichier
 *   4. Lire la Reponse (UPLOAD_OK / UPLOAD_ERR_*)
 */
int ipcUpload(const char *token, const char *nomFichier,
              const uint8_t *data, size_t taille, Reponse *rep)
{
    int fd = connecter_stockage();
    if (fd < 0) return -1;

    Requete req = {0};
    req.code = REQ_UPLOAD;
    strncpy(req.token,      token,      sizeof(req.token)      - 1);
    strncpy(req.nomFichier, nomFichier, sizeof(req.nomFichier) - 1);

    if (envoyer_exact(fd, &req, sizeof(req)) != (ssize_t)sizeof(req))
        goto err;

    EnteteFichier entete = {0};
    strncpy(entete.token,      token,      sizeof(entete.token)      - 1);
    strncpy(entete.nomFichier, nomFichier, sizeof(entete.nomFichier) - 1);
    entete.taille = taille;

    if (envoyer_exact(fd, &entete, sizeof(entete)) != (ssize_t)sizeof(entete))
        goto err;

    if (envoyer_exact(fd, data, taille) != (ssize_t)taille)
        goto err;

    if (lire_exact(fd, rep, sizeof(Reponse)) != (ssize_t)sizeof(Reponse))
        goto err;

    close(fd);
    return 0;
err:
    close(fd);
    return -1;
}

/* ─── Download ───────────────────────────────────────────────────────────── */

/*
 * Séquence côté API :
 *   1. Envoyer Requete (REQ_DOWNLOAD + nomFichier)
 *   2. Lire EnteteFichier envoyé par Stockage
 *   3. Lire les octets du fichier
 *   4. Envoyer Reponse ACK à Stockage (attendu par envoyerFichier)
 *
 * *data_out est alloué ici — l'appelant doit le libérer avec free().
 */
int ipcDownload(const char *token, const char *nomFichier,
                uint8_t **data_out, size_t *taille_out)
{
    int fd = connecter_stockage();
    if (fd < 0) return -1;

    Requete req = {0};
    req.code = REQ_DOWNLOAD;
    strncpy(req.token,      token,      sizeof(req.token)      - 1);
    strncpy(req.nomFichier, nomFichier, sizeof(req.nomFichier) - 1);

    if (envoyer_exact(fd, &req, sizeof(req)) != (ssize_t)sizeof(req))
        goto err;

    EnteteFichier entete = {0};
    if (lire_exact(fd, &entete, sizeof(entete)) != (ssize_t)sizeof(entete))
        goto err;

    uint8_t *buf = malloc(entete.taille);
    if (!buf) goto err;

    if (lire_exact(fd, buf, entete.taille) != (ssize_t)entete.taille) {
        free(buf);
        goto err;
    }

    Reponse ack = {0};
    ack.statut = STATUT_OK;
    strncpy(ack.message, "Fichier reçu", sizeof(ack.message) - 1);
    envoyer_exact(fd, &ack, sizeof(ack));

    close(fd);
    *data_out   = buf;
    *taille_out = entete.taille;
    return 0;
err:
    close(fd);
    return -1;
}
