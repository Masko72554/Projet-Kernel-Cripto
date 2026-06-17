// Client IPC côté API — communication avec le module de stockage.
// Chaque appel ouvre une connexion, envoie une requête, lit la réponse et ferme.
// Les structs Requete/Reponse/EnteteFichier sont définies dans comAPI.h (Stockage).

#ifndef IPCCOMM_H
#define IPCCOMM_H

#include <stdint.h>
#include <stddef.h>
#include "../Stockage.Crypto/comAPI.h"

// ─── Requêtes simples (réponse dans *rep) ────────────────────────────────────
// Retournent 0 si l'échange IPC a réussi, -1 si erreur réseau/socket.
// Le code métier est dans rep->statut (STATUT_OK, IDENT_OK, STATUT_TOKEN_EXPIRE…)

int ipcIdent(const char *nomUser, const char *mdp, Reponse *rep);
int ipcLister(const char *token, Reponse *rep);
int ipcFermerSession(const char *token, Reponse *rep);
int ipcSupprimer(const char *token, const char *nomFichier, Reponse *rep);

// ─── Transferts de fichiers ───────────────────────────────────────────────────

// Upload : envoie les octets de data (taille octets) vers le stockage.
// rep contient UPLOAD_OK, UPLOAD_ERR_ECRITURE ou UPLOAD_ERR_PLACE.
int ipcUpload(const char *token, const char *nomFichier,
              const uint8_t *data, size_t taille, Reponse *rep);

// Download : alloue *data_out (à libérer par l'appelant) et remplit *taille_out.
// Retourne 0 si succès, -1 si le fichier est introuvable ou erreur réseau.
int ipcDownload(const char *token, const char *nomFichier,
                uint8_t **data_out, size_t *taille_out);

#endif
