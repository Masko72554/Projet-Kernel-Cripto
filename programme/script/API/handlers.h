// Callbacks HTTP enregistrés dans civetweb.
// Chaque handler correspond à une route de l'API.
// Déclarés ici pour que main.c puisse les passer à mg_set_request_handler().

#ifndef HANDLERS_H
#define HANDLERS_H

#include "libs/civetweb.h"

// POST /login    — authentification, retourne un token
int handler_login(struct mg_connection *conn, void *cbdata);

// GET  /files    — liste les fichiers de l'utilisateur
int handler_lister(struct mg_connection *conn, void *cbdata);

// POST /upload?fichier=<nom>   — envoie un fichier vers le stockage
int handler_upload(struct mg_connection *conn, void *cbdata);

// GET  /download?fichier=<nom> — récupère un fichier depuis le stockage
int handler_download(struct mg_connection *conn, void *cbdata);

// POST /logout   — ferme la session proprement
int handler_logout(struct mg_connection *conn, void *cbdata);

// DELETE /delete?fichier=<nom> — supprime un fichier du stockage
int handler_supprimer(struct mg_connection *conn, void *cbdata);

#endif
