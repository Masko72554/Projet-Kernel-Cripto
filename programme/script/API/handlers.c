#include "handlers.h"
#include "tokenManager.h"
#include "ipcComm.h"
#include "libs/cJSON.h"

#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <time.h>
#include <ctype.h>

#define TOKEN_DUREE_SEC   180
#define UPLOAD_MAX_BYTES  (50 * 1024 * 1024)  // 50 Mo — limite côté API

/* ════════════════════════════════════════════════════════════════════════
 *  HELPERS
 * ════════════════════════════════════════════════════════════════════════ */

static void envoyer_json(struct mg_connection *conn, int http_code, const char *json)
{
    mg_printf(conn,
        "HTTP/1.1 %d\r\n"
        "Content-Type: application/json\r\n"
        "Content-Length: %zu\r\n"
        "\r\n"
        "%s",
        http_code, strlen(json), json);
}

// Extrait le token depuis "Authorization: Bearer <token>"
static int get_token(struct mg_connection *conn, char *buf, size_t sz)
{
    const char *auth = mg_get_header(conn, "Authorization");
    if (!auth || strncmp(auth, "Bearer ", 7) != 0) return -1;
    strncpy(buf, auth + 7, sz - 1);
    buf[sz - 1] = '\0';
    return 0;
}

// Lit le corps de la requête. Alloue un buffer → l'appelant doit le libérer.
static uint8_t *lire_corps(struct mg_connection *conn, size_t *taille_out)
{
    const struct mg_request_info *ri = mg_get_request_info(conn);
    long long content_len = ri->content_length;
    if (content_len <= 0 || content_len > UPLOAD_MAX_BYTES) return NULL;

    uint8_t *buf = malloc((size_t)content_len);
    if (!buf) return NULL;

    size_t lu = 0;
    while (lu < (size_t)content_len) {
        int n = mg_read(conn, buf + lu, (size_t)content_len - lu);
        if (n <= 0) { free(buf); return NULL; }
        lu += (size_t)n;
    }
    *taille_out = lu;
    return buf;
}

// Vérifie qu'un nom de fichier ne contient pas de séquences dangereuses (path traversal)
static int nomFichier_valide(const char *nom)
{
    if (!nom || !*nom) return 0;
    if (strstr(nom, "..")) return 0;
    for (const char *p = nom; *p; p++) {
        if (!isalnum((unsigned char)*p) && *p != '.' && *p != '-' && *p != '_') return 0;
    }
    return 1;
}

// Gère STATUT_TOKEN_EXPIRE uniformément : retire la session et renvoie 401.
// Retourne 1 si le token était expiré (handler doit retourner immédiatement).
static int gerer_token_expire(struct mg_connection *conn, const Reponse *rep,
                               const char *token)
{
    if (rep->statut != STATUT_TOKEN_EXPIRE) return 0;
    sessionSupprimer(token);
    envoyer_json(conn, 401, "{\"erreur\":\"Session expir\\u00e9e\",\"code\":-2}");
    return 1;
}

// Gère STATUT_MAINTENANCE : renvoie 503 avec message explicite.
// Retourne 1 si le module est en maintenance (handler doit retourner immédiatement).
static int gerer_maintenance(struct mg_connection *conn, const Reponse *rep)
{
    if (rep->statut != STATUT_MAINTENANCE) return 0;
    envoyer_json(conn, 503, "{\"erreur\":\"Serveur en maintenance, r\\u00e9essayez plus tard\"}");
    return 1;
}

/* ════════════════════════════════════════════════════════════════════════
 *  POST /login
 *  Corps JSON : {"nomUser": "...", "mdp": "..."}
 *  Réponse    : {"token": "...", "nomUser": "..."}
 * ════════════════════════════════════════════════════════════════════════ */
int handler_login(struct mg_connection *conn, void *cbdata)
{
    (void)cbdata;

    size_t   taille = 0;
    uint8_t *corps  = lire_corps(conn, &taille);
    if (!corps) { envoyer_json(conn, 400, "{\"erreur\":\"Corps invalide\"}"); return 1; }

    cJSON      *json    = cJSON_ParseWithLength((char *)corps, taille);
    free(corps);
    if (!json) { envoyer_json(conn, 400, "{\"erreur\":\"JSON invalide\"}"); return 1; }

    const char *nomUser = cJSON_GetStringValue(cJSON_GetObjectItem(json, "nomUser"));
    const char *mdp     = cJSON_GetStringValue(cJSON_GetObjectItem(json, "mdp"));

    if (!nomUser || !mdp) {
        cJSON_Delete(json);
        envoyer_json(conn, 400, "{\"erreur\":\"Champs manquants\"}");
        return 1;
    }

    Reponse rep = {0};
    if (ipcIdent(nomUser, mdp, &rep) < 0) {
        cJSON_Delete(json);
        envoyer_json(conn, 503, "{\"erreur\":\"Module de stockage inaccessible\"}");
        return 1;
    }

    if (gerer_maintenance(conn, &rep)) { cJSON_Delete(json); return 1; }
    if (rep.statut != IDENT_OK) {
        cJSON_Delete(json);
        envoyer_json(conn, 401, "{\"erreur\":\"Identifiants incorrects\"}");
        return 1;
    }

    // rep.message contient le token généré par Stockage
    const struct mg_request_info *ri = mg_get_request_info(conn);
    if (sessionAjouter(rep.message, nomUser, ri->remote_addr,
                       time(NULL) + TOKEN_DUREE_SEC) < 0) {
        cJSON_Delete(json);
        envoyer_json(conn, 503, "{\"erreur\":\"Serveur plein\"}");
        return 1;
    }

    cJSON *obj = cJSON_CreateObject();
    cJSON_AddStringToObject(obj, "token",   rep.message);
    cJSON_AddStringToObject(obj, "nomUser", nomUser);
    char *rep_str = cJSON_PrintUnformatted(obj);
    envoyer_json(conn, 200, rep_str);

    free(rep_str);
    cJSON_Delete(obj);
    cJSON_Delete(json);
    return 1;
}

/* ════════════════════════════════════════════════════════════════════════
 *  GET /files
 *  Header   : Authorization: Bearer <token>
 *  Réponse  : {"fichiers": ["f1", "f2", ...]}
 * ════════════════════════════════════════════════════════════════════════ */
int handler_lister(struct mg_connection *conn, void *cbdata)
{
    (void)cbdata;

    char token[TOKEN_LEN + 1] = {0};
    if (get_token(conn, token, sizeof(token)) < 0) {
        envoyer_json(conn, 401, "{\"erreur\":\"Token manquant\"}"); return 1;
    }
    if (sessionTrouver(token, NULL) < 0) {
        envoyer_json(conn, 401, "{\"erreur\":\"Session inconnue\"}"); return 1;
    }

    Reponse rep = {0};
    if (ipcLister(token, &rep) < 0) {
        envoyer_json(conn, 503, "{\"erreur\":\"Module de stockage inaccessible\"}"); return 1;
    }
    if (gerer_maintenance(conn, &rep))         return 1;
    if (gerer_token_expire(conn, &rep, token)) return 1;
    if (rep.statut != STATUT_OK) {
        envoyer_json(conn, 500, "{\"erreur\":\"Erreur stockage\"}"); return 1;
    }

    // rep.message = "fichier1\nfichier2\n..." → tableau JSON
    cJSON *arr     = cJSON_CreateArray();
    char  *saveptr = NULL;
    char  *ligne   = strtok_r(rep.message, "\n", &saveptr);  // strtok_r = thread-safe
    while (ligne) {
        cJSON_AddItemToArray(arr, cJSON_CreateString(ligne));
        ligne = strtok_r(NULL, "\n", &saveptr);
    }

    cJSON *obj    = cJSON_CreateObject();
    cJSON_AddItemToObject(obj, "fichiers", arr);
    char  *rep_str = cJSON_PrintUnformatted(obj);
    envoyer_json(conn, 200, rep_str);

    free(rep_str);
    cJSON_Delete(obj);
    return 1;
}

/* ════════════════════════════════════════════════════════════════════════
 *  POST /upload?fichier=<nom>
 *  Header : Authorization: Bearer <token>
 *  Corps  : octets bruts du fichier
 * ════════════════════════════════════════════════════════════════════════ */
int handler_upload(struct mg_connection *conn, void *cbdata)
{
    (void)cbdata;

    char token[TOKEN_LEN + 1] = {0};
    if (get_token(conn, token, sizeof(token)) < 0) {
        envoyer_json(conn, 401, "{\"erreur\":\"Token manquant\"}"); return 1;
    }
    if (sessionTrouver(token, NULL) < 0) {
        envoyer_json(conn, 401, "{\"erreur\":\"Session inconnue\"}"); return 1;
    }

    const struct mg_request_info *ri = mg_get_request_info(conn);
    char nomFichier[256] = {0};
    if (!ri->query_string ||
        mg_get_var(ri->query_string, strlen(ri->query_string),
                   "fichier", nomFichier, sizeof(nomFichier)) <= 0) {
        envoyer_json(conn, 400, "{\"erreur\":\"Param\\u00e8tre 'fichier' manquant\"}");
        return 1;
    }
    if (!nomFichier_valide(nomFichier)) {
        envoyer_json(conn, 400, "{\"erreur\":\"Nom de fichier invalide\"}");
        return 1;
    }

    size_t   taille = 0;
    uint8_t *data   = lire_corps(conn, &taille);
    if (!data) {
        envoyer_json(conn, 400, "{\"erreur\":\"Corps invalide ou fichier trop grand\"}");
        return 1;
    }

    Reponse rep = {0};
    int     ret = ipcUpload(token, nomFichier, data, taille, &rep);
    free(data);

    if (ret < 0)                                  { envoyer_json(conn, 503, "{\"erreur\":\"Module de stockage inaccessible\"}"); return 1; }
    if (gerer_maintenance(conn, &rep))              return 1;
    if (gerer_token_expire(conn, &rep, token))      return 1;
    if (rep.statut == UPLOAD_ERR_PLACE)            { envoyer_json(conn, 507, "{\"erreur\":\"Espace insuffisant\"}"); return 1; }
    if (rep.statut != UPLOAD_OK)                   { envoyer_json(conn, 500, "{\"erreur\":\"Erreur \\u00e9criture\"}"); return 1; }

    envoyer_json(conn, 200, "{\"statut\":\"ok\"}");
    return 1;
}

/* ════════════════════════════════════════════════════════════════════════
 *  GET /download?fichier=<nom>
 *  Header   : Authorization: Bearer <token>
 *  Réponse  : octets bruts du fichier (application/octet-stream)
 * ════════════════════════════════════════════════════════════════════════ */
int handler_download(struct mg_connection *conn, void *cbdata)
{
    (void)cbdata;

    char token[TOKEN_LEN + 1] = {0};
    if (get_token(conn, token, sizeof(token)) < 0) {
        envoyer_json(conn, 401, "{\"erreur\":\"Token manquant\"}"); return 1;
    }
    if (sessionTrouver(token, NULL) < 0) {
        envoyer_json(conn, 401, "{\"erreur\":\"Session inconnue\"}"); return 1;
    }

    const struct mg_request_info *ri = mg_get_request_info(conn);
    char nomFichier[256] = {0};
    if (!ri->query_string ||
        mg_get_var(ri->query_string, strlen(ri->query_string),
                   "fichier", nomFichier, sizeof(nomFichier)) <= 0) {
        envoyer_json(conn, 400, "{\"erreur\":\"Param\\u00e8tre 'fichier' manquant\"}");
        return 1;
    }
    if (!nomFichier_valide(nomFichier)) {
        envoyer_json(conn, 400, "{\"erreur\":\"Nom de fichier invalide\"}");
        return 1;
    }

    uint8_t *data   = NULL;
    size_t   taille = 0;
    if (ipcDownload(token, nomFichier, &data, &taille) < 0) {
        envoyer_json(conn, 404, "{\"erreur\":\"Fichier introuvable\"}"); return 1;
    }

    mg_printf(conn,
        "HTTP/1.1 200\r\n"
        "Content-Type: application/octet-stream\r\n"
        "Content-Disposition: attachment; filename=\"%s\"\r\n"
        "Content-Length: %zu\r\n"
        "\r\n",
        nomFichier, taille);
    mg_write(conn, data, taille);

    free(data);
    return 1;
}

/* ════════════════════════════════════════════════════════════════════════
 *  DELETE /delete?fichier=<nom>
 *  Header : Authorization: Bearer <token>
 * ════════════════════════════════════════════════════════════════════════ */
int handler_supprimer(struct mg_connection *conn, void *cbdata)
{
    (void)cbdata;

    char token[TOKEN_LEN + 1] = {0};
    if (get_token(conn, token, sizeof(token)) < 0) {
        envoyer_json(conn, 401, "{\"erreur\":\"Token manquant\"}"); return 1;
    }
    if (sessionTrouver(token, NULL) < 0) {
        envoyer_json(conn, 401, "{\"erreur\":\"Session inconnue\"}"); return 1;
    }

    const struct mg_request_info *ri = mg_get_request_info(conn);
    char nomFichier[256] = {0};
    if (!ri->query_string ||
        mg_get_var(ri->query_string, strlen(ri->query_string),
                   "fichier", nomFichier, sizeof(nomFichier)) <= 0) {
        envoyer_json(conn, 400, "{\"erreur\":\"Param\\u00e8tre 'fichier' manquant\"}");
        return 1;
    }
    if (!nomFichier_valide(nomFichier)) {
        envoyer_json(conn, 400, "{\"erreur\":\"Nom de fichier invalide\"}");
        return 1;
    }

    Reponse rep = {0};
    if (ipcSupprimer(token, nomFichier, &rep) < 0) {
        envoyer_json(conn, 503, "{\"erreur\":\"Module de stockage inaccessible\"}"); return 1;
    }
    if (gerer_maintenance(conn, &rep))         return 1;
    if (gerer_token_expire(conn, &rep, token)) return 1;
    if (rep.statut != STATUT_OK) {
        envoyer_json(conn, 404, "{\"erreur\":\"Fichier introuvable\"}"); return 1;
    }

    envoyer_json(conn, 200, "{\"statut\":\"supprim\\u00e9\"}");
    return 1;
}

/* ════════════════════════════════════════════════════════════════════════
 *  POST /logout
 *  Header : Authorization: Bearer <token>
 * ════════════════════════════════════════════════════════════════════════ */
int handler_logout(struct mg_connection *conn, void *cbdata)
{
    (void)cbdata;

    char token[TOKEN_LEN + 1] = {0};
    if (get_token(conn, token, sizeof(token)) < 0) {
        envoyer_json(conn, 401, "{\"erreur\":\"Token manquant\"}"); return 1;
    }

    Reponse rep = {0};
    ipcFermerSession(token, &rep);
    sessionSupprimer(token);

    envoyer_json(conn, 200, "{\"statut\":\"d\\u00e9connect\\u00e9\"}");
    return 1;
}
