//Interface dm-crypt : gestion des conteneurs LUKS utilisateurs

#ifndef DMCRYPT_H
#define DMCRYPT_H

#include <libcryptsetup.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>

#define PATH_CONT     "/var/containers/"
#define PATH_MNT      "/mnt/containers/"
#define MAX_PATH_LEN  512  // PATH_MNT(16) + nomUser(63) + "/" + nomFichier(255) = 335 max
#define MAX_NOM_LEN   64
#define CONT_SZ_MB    256  // taille défaut conteneur en Mo

/* ─── Table des algorithmes de chiffrement testés ───────────────────── */
#define NB_ALGOS 3

typedef struct {
    const char *nom;       // nom lisible (affiché à l'utilisateur)
    const char *cipher;    // 1er arg cipher de crypt_format()
    const char *mode;      // 2e arg cipher_mode de crypt_format()
    size_t      key_size;  // taille de la volume key en octets
    int         aead;      // 1 si algo AEAD → requiert dm-integrity + params.integrity="aead"
    size_t      taille_mb; // taille du conteneur (réduite pour AEAD : dd d'init obligatoire)
} AlgoCrypt;

// Défini dans dmCrypt.c
extern const AlgoCrypt algorithmes[NB_ALGOS];

//Admin
int  creerUser(const char *nomUser, const char *mdp, int algo);
void listerUsers(void);
int  supprimerUser(const char *nomUser);
void afficher_algos(void);

//Utilisateur
int  ouvrirUser(const char *nomUser, const char *mdp);
int  fermerUser(const char *nomUser);

// Mesure d'entropie
double calculer_entropie_shannon(const char *chemin, size_t nb_octets);

// Retourne le nom cipher-mode du conteneur LUKS2 d'un user (ex: "aes-xts-plain64")
int obtenirAlgoConteneur(const char *nomUser, char *out, size_t sz);

#endif
