#include "dmCrypt.h"
#include <sys/mount.h>
#include <fcntl.h>
#include <errno.h>

/* ─── Dictionnaire des algorithmes ─────────────────────────────────────
 *
 *  index 0 : aes-gcm          → AES en mode GCM (AEAD, authentifié)
 *  index 1 : chacha20-poly1305 → ChaCha20 (flux) + MAC Poly1305 (AEAD)
 *  index 2 : aes-xts-256      → AES-XTS, mode standard pour le stockage disque
 *
 *  Note : SHA-2/3 est un algorithme de hachage, pas de chiffrement.
 *  Il apparaît dans le projet pour la mesure d'entropie H(X), pas pour
 *  chiffrer les conteneurs.  AES-XTS le remplace ici comme 3e référence.
 *
 *  Pour crypt_format() les paramètres sont séparés : cipher + cipher_mode.
 *  key_size exprimé en octets (32 = 256 bits).
 */
const AlgoCrypt algorithmes[NB_ALGOS] = {
    /* 0 */ { "aes-gcm",           "aes",             "gcm-random",  32, 1, 64  },
    /* 1 */ { "chacha20-poly1305", "chacha20poly1305", "random",     32, 1, 64  },
    /* 2 */ { "aes-xts-256",       "aes",             "xts-plain64", 32, 0, 256 },
};

/* ─── helpers internes ──────────────────────────────────────────────── */

/* Construit le chemin complet du fichier-image d'un utilisateur.
   Ex : "/dev/containers/alice.img" */
static void chemin_image(const char *nomUser, char *out, size_t sz)
{
    snprintf(out, sz, "%s%s.img", PATH_CONT, nomUser);
}

/* Construit le point de montage d'un utilisateur.
   Ex : "/mnt/containers/alice" */
static void chemin_mnt(const char *nomUser, char *out, size_t sz)
{
    snprintf(out, sz, "%s%s", PATH_MNT, nomUser);
}

/* Nom du device-mapper ouvert pour un utilisateur.
   Ex : "dm_alice"  → visible dans /dev/mapper/dm_alice */
static void nom_dm(const char *nomUser, char *out, size_t sz)
{
    snprintf(out, sz, "dm_%s", nomUser);
}

/* Crée un fichier vide de `taille_mb` mégaoctets.
   Retourne 0 si ok, -1 sinon. */
static int creer_fichier_image(const char *chemin, size_t taille_mb)
{
    int fd = open(chemin, O_RDWR | O_CREAT | O_EXCL, 0600);
    if (fd < 0) {
        if (errno == EEXIST)
            fprintf(stderr, "creer_fichier_image: '%s' existe déjà — supprimez-le d'abord\n", chemin);
        else
            perror("open image");
        return -1;
    }
    int rc = posix_fallocate(fd, 0, (off_t)taille_mb * 1024 * 1024);
    if (rc != 0) {
        errno = rc;
        perror("posix_fallocate");
        close(fd);
        unlink(chemin);
        return -1;
    }
    close(fd);
    return 0;
}

/* ─── API publique ──────────────────────────────────────────────────── */

/*
 * creerUser – Crée un conteneur LUKS2 chiffré pour un utilisateur.
 *
 * algo : index dans algorithmes[] (0=aes-gcm, 1=chacha20-poly1305, 2=aes-xts-256)
 *        Passer -1 pour utiliser l'algorithme par défaut (index 2, AES-XTS-256).
 *
 * Étapes :
 *   1. Crée le fichier-image brut (CONT_SZ_MB Mo)
 *   2. Formate ce fichier en LUKS2 avec crypt_format()  ← utilise algorithmes[algo]
 *   3. Ajoute le mot de passe dans le keyslot 0 avec crypt_keyslot_add_by_volume_key()
 *   4. Crée le répertoire de montage
 *
 * Retourne 0 si ok, -1 sinon.
 */
int creerUser(const char *nomUser, const char *mdp, int algo)
{
    if (algo < 0 || algo >= NB_ALGOS)
        algo = 2;  // défaut : aes-xts-256
    char img[MAX_PATH_LEN], mnt[MAX_PATH_LEN];
    chemin_image(nomUser, img, sizeof(img));
    chemin_mnt(nomUser, mnt, sizeof(mnt));

    /* Créer les répertoires parents si nécessaire */
    mkdir(PATH_CONT, 0700);
    mkdir(PATH_MNT,  0700);

    if (creer_fichier_image(img, algorithmes[algo].taille_mb) != 0)
        return -1;

    struct crypt_device *cd = NULL;

    /* crypt_init() ouvre le fichier-image comme "device" source */
    if (crypt_init(&cd, img) < 0) {
        fprintf(stderr, "creerUser: crypt_init failed\n");
        unlink(img);
        return -1;
    }

    /*
     * crypt_format() écrit l'en-tête LUKS2 dans le fichier-image.
     *
     * Les paramètres cipher/mode/key_size viennent du dictionnaire algorithmes[].
     * Cela permet de comparer les algorithmes en créant des conteneurs distincts.
     *
     *   - CRYPT_LUKS2               : version LUKS à utiliser
     *   - algorithmes[algo].cipher  : ex. "aes", "chacha20"
     *   - algorithmes[algo].mode    : ex. "xts-plain64", "gcm-random", "poly1305"
     *   - NULL                      : UUID généré automatiquement
     *   - NULL                      : volume key générée automatiquement
     *   - algorithmes[algo].key_size: taille de la volume key en octets
     *   - &params                   : paramètres LUKS2 supplémentaires
     */
    struct crypt_params_luks2 params = {
        .sector_size = 512,
        .integrity   = algorithmes[algo].aead ? "aead" : NULL,
    };

    if (crypt_format(cd, CRYPT_LUKS2,
                     algorithmes[algo].cipher,
                     algorithmes[algo].mode,
                     NULL, NULL,
                     algorithmes[algo].key_size,
                     &params) < 0) {
        fprintf(stderr, "creerUser: crypt_format failed\n");
        crypt_free(cd);
        unlink(img);
        return -1;
    }

    /*
     * crypt_keyslot_add_by_volume_key() enregistre le mot de passe dans
     * un keyslot LUKS.  Le 3e et 4e args (NULL, 0) indiquent d'utiliser
     * la volume key qui vient d'être générée par crypt_format().
     */
    fprintf(stderr, "creerUser: mdp len=%zu premier_char=%d\n", strlen(mdp), (unsigned char)mdp[0]);
    if (crypt_keyslot_add_by_volume_key(cd, CRYPT_ANY_SLOT,
                                        NULL, 0,
                                        mdp, strlen(mdp)) < 0) {
        fprintf(stderr, "creerUser: crypt_keyslot_add failed\n");
        crypt_free(cd);
        unlink(img);
        return -1;
    }

    /* Activer le device-mapper pour pouvoir formater le filesystem à l'intérieur.
     * Pour les algos AEAD (dm-integrity), les tags d'intégrité sont non-initialisés
     * sur un conteneur neuf : toute lecture échoue car aucun tag valide n'existe.
     * CRYPT_ACTIVATE_NO_JOURNAL désactive la vérification des tags à l'activation,
     * ce qui permet à mke2fs d'écrire le filesystem (les tags sont générés à l'écriture). */
    char dm[MAX_NOM_LEN];
    nom_dm(nomUser, dm, sizeof(dm));
    /* AEAD (dm-integrity) : sur un conteneur neuf, les tags d'intégrité sont
     * tous à zéro (jamais écrits). mke2fs lit avant d'écrire → I/O error.
     * NO_JOURNAL  : désactive le journal dm-integrity (pas encore initialisé).
     * IGNORE_CORRUPTION : ignore les tags invalides en lecture le temps du
     * formatage. Après mke2fs, chaque secteur écrit aura un tag valide. */
    uint32_t flags = algorithmes[algo].aead
        ? (CRYPT_ACTIVATE_NO_JOURNAL | CRYPT_ACTIVATE_IGNORE_CORRUPTION)
        : 0;
    if (crypt_activate_by_passphrase(cd, dm, CRYPT_ANY_SLOT,
                                     mdp, strlen(mdp), flags) < 0) {
        fprintf(stderr, "creerUser: activation pour formatage échouée\n");
        crypt_free(cd);
        unlink(img);
        return -1;
    }

    char dev_mapper[MAX_PATH_LEN];
    snprintf(dev_mapper, sizeof(dev_mapper), "/dev/mapper/%s", dm);
    char cmd[MAX_PATH_LEN + 64];

    /* Pour les algos AEAD (dm-crypt vérifie le tag AEAD à chaque lecture) :
     * un secteur jamais écrit a un tag à zéro → dm-crypt retourne AEAD ERROR.
     * On initialise tous les secteurs avec des zéros chiffrés (les écritures
     * génèrent les tags, les lectures pourront ensuite les vérifier). */
    if (algorithmes[algo].aead) {
        fprintf(stderr, "creerUser: initialisation AEAD (écriture des tags) ...\n");
        snprintf(cmd, sizeof(cmd), "dd if=/dev/zero of=%s bs=1M 2>/dev/null", dev_mapper);
        system(cmd);
    }

    snprintf(cmd, sizeof(cmd), "mke2fs -F %s", dev_mapper);
    if (system(cmd) != 0) {
        fprintf(stderr, "creerUser: mke2fs échoué — suppression du conteneur\n");
        crypt_deactivate(cd, dm);
        crypt_free(cd);
        unlink(img);
        return -1;
    }

    crypt_deactivate(cd, dm);
    crypt_free(cd);

    /* Créer le point de montage personnel */
    if (mkdir(mnt, 0700) < 0 && errno != EEXIST) {
        perror("mkdir mnt");
        /* non-fatal : on peut monter plus tard */
    }

    printf("Conteneur créé : %s (%zu Mo, %s/LUKS2)\n",
           img, algorithmes[algo].taille_mb, algorithmes[algo].nom);
    return 0;
}

/*
 * listerUsers – Affiche les conteneurs présents dans PATH_CONT.
 */
void listerUsers(void)
{
    DIR *d = opendir(PATH_CONT);
    if (!d) {
        printf("Aucun conteneur trouvé (%s inexistant).\n", PATH_CONT);
        return;
    }

    printf("Conteneurs disponibles :\n");
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        /* Filtrer les fichiers .img uniquement */
        size_t len = strlen(ent->d_name);
        if (len > 4 && strcmp(ent->d_name + len - 4, ".img") == 0) {
            /* Retirer l'extension pour afficher juste le nom utilisateur */
            char nom[MAX_NOM_LEN];
            strncpy(nom, ent->d_name, len - 4);
            nom[len - 4] = '\0';
            printf("  - %s\n", nom);
        }
    }
    closedir(d);
}

/*
 * supprimerUser – Supprime le conteneur d'un utilisateur.
 *
 * Précondition : le conteneur doit être fermé (fermerUser appelé avant).
 */
int supprimerUser(const char *nomUser)
{
    char img[MAX_PATH_LEN], mnt[MAX_PATH_LEN];
    chemin_image(nomUser, img, sizeof(img));
    chemin_mnt(nomUser, mnt, sizeof(mnt));

    if (unlink(img) < 0) {
        perror("supprimerUser: unlink image");
        return -1;
    }

    /* Supprimer le répertoire de montage s'il est vide */
    rmdir(mnt);

    printf("Conteneur supprimé : %s\n", img);
    return 0;
}

/*
 * ouvrirUser – Active (déchiffre) le conteneur et le monte en ext4.
 *
 * Étapes :
 *   1. crypt_init()    : ouvre le fichier-image
 *   2. crypt_load()    : lit l'en-tête LUKS depuis l'image
 *   3. crypt_activate_by_passphrase() : vérifie le mot de passe,
 *      dérive la volume key, crée /dev/mapper/<dm_name>
 *   4. mount()         : monte le filesystem déchiffré
 */
int ouvrirUser(const char *nomUser, const char *mdp)
{
    char img[MAX_PATH_LEN], mnt[MAX_PATH_LEN], dm[MAX_NOM_LEN];
    chemin_image(nomUser, img, sizeof(img));
    chemin_mnt(nomUser, mnt, sizeof(mnt));
    nom_dm(nomUser, dm, sizeof(dm));

    struct crypt_device *cd = NULL;

    if (crypt_init(&cd, img) < 0) {
        fprintf(stderr, "ouvrirUser: crypt_init failed\n");
        return -1;
    }

    /*
     * crypt_load() lit l'en-tête LUKS2 depuis l'image et charge les
     * métadonnées (algorithme, keyslots, UUID…) dans la structure cd.
     */
    if (crypt_load(cd, CRYPT_LUKS2, NULL) < 0) {
        fprintf(stderr, "ouvrirUser: crypt_load failed (pas un conteneur LUKS2 ?)\n");
        crypt_free(cd);
        return -1;
    }

    /*
     * crypt_activate_by_passphrase() :
     *   - essaie le mot de passe sur chaque keyslot (CRYPT_ANY_SLOT)
     *   - dérive la volume key via PBKDF2/Argon2
     *   - crée le device-mapper /dev/mapper/<dm>
     *   - le flag 0 = lecture-écriture (CRYPT_ACTIVATE_READONLY pour ro)
     */
    fprintf(stderr, "ouvrirUser: mdp len=%zu premier_char=%d\n", strlen(mdp), (unsigned char)mdp[0]);
    if (crypt_activate_by_passphrase(cd, dm, CRYPT_ANY_SLOT,
                                     mdp, strlen(mdp), 0) < 0) {
        fprintf(stderr, "ouvrirUser: mauvais mot de passe ou conteneur corrompu\n");
        crypt_free(cd);
        return -1;
    }

    crypt_free(cd);

    /* Construire le chemin /dev/mapper/<dm> pour le montage */
    char dev_mapper[MAX_PATH_LEN];
    snprintf(dev_mapper, sizeof(dev_mapper), "/dev/mapper/%s", dm);

    /* S'assurer que le point de montage existe */
    mkdir(mnt, 0700);

    if (mount(dev_mapper, mnt, "ext2", 0, NULL) < 0) {
        perror("ouvrirUser: mount ext2");
        if (mount(dev_mapper, mnt, "ext4", 0, NULL) < 0) {
            perror("ouvrirUser: mount ext4 (fallback)");
            /* Les deux mounts ont échoué : désactiver le dm pour ne pas laisser
             * le device ouvert alors que le filesystem n'est pas accessible. */
            struct crypt_device *cd2 = NULL;
            if (crypt_init_by_name(&cd2, dm) == 0) {
                crypt_deactivate(cd2, dm);
                crypt_free(cd2);
            }
            return -1;
        }
    }

    printf("Conteneur ouvert et monté sur %s\n", mnt);
    return 0;
}

/*
 * fermerUser – Démonte le filesystem et désactive le device-mapper.
 *
 * Étapes :
 *   1. umount()         : démonte le point de montage
 *   2. crypt_init_by_name() : retrouve le contexte depuis le nom dm
 *   3. crypt_deactivate()   : supprime /dev/mapper/<dm>
 */
int fermerUser(const char *nomUser)
{
    char mnt[MAX_PATH_LEN], dm[MAX_NOM_LEN];
    chemin_mnt(nomUser, mnt, sizeof(mnt));
    nom_dm(nomUser, dm, sizeof(dm));

    /* Démonter d'abord pour éviter un device-mapper occupé.
     * Si umount échoue (ex: fichiers encore ouverts par un worker),
     * on force un démontage lazy : le filesystem est détaché du namespace
     * immédiatement, ce qui permet à crypt_deactivate de réussir. */
    if (umount(mnt) < 0) {
        if (umount2(mnt, MNT_DETACH) < 0)
            perror("fermerUser: umount2 MNT_DETACH (ignoré)");
    }

    /*
     * crypt_init_by_name() retrouve le crypt_device à partir du nom
     * du mapping actif dans /dev/mapper/, sans avoir besoin du fichier-image.
     */
    struct crypt_device *cd = NULL;
    if (crypt_init_by_name(&cd, dm) < 0) {
        fprintf(stderr, "fermerUser: conteneur '%s' non trouvé ou déjà fermé\n", nomUser);
        return -1;
    }

    /*
     * crypt_deactivate() supprime /dev/mapper/<dm> et efface la volume key
     * de la mémoire du kernel (via device-mapper).
     */
    if (crypt_deactivate(cd, dm) < 0) {
        fprintf(stderr, "fermerUser: crypt_deactivate failed\n");
        crypt_free(cd);
        return -1;
    }

    crypt_free(cd);
    printf("Conteneur '%s' fermé.\n", nomUser);
    return 0;
}

/*
 * afficher_algos – Affiche la table des algorithmes disponibles.
 */
void afficher_algos(void)
{
    printf("Algorithmes disponibles :\n");
    for (int i = 0; i < NB_ALGOS; i++)
        printf("  [%d] %s  (cipher=%s, mode=%s, key=%zu octets)\n",
               i,
               algorithmes[i].nom,
               algorithmes[i].cipher,
               algorithmes[i].mode,
               algorithmes[i].key_size);
}

/*
 * obtenirAlgoConteneur – Lit le cipher et le mode depuis l'en-tête LUKS2.
 * Remplit out avec "cipher-mode" (ex: "aes-xts-plain64").
 */
int obtenirAlgoConteneur(const char *nomUser, char *out, size_t sz)
{
    char img[MAX_PATH_LEN];
    chemin_image(nomUser, img, sizeof(img));

    struct crypt_device *cd = NULL;
    if (crypt_init(&cd, img) < 0) return -1;
    if (crypt_load(cd, CRYPT_LUKS2, NULL) < 0) { crypt_free(cd); return -1; }

    const char *cipher = crypt_get_cipher(cd);
    const char *mode   = crypt_get_cipher_mode(cd);
    snprintf(out, sz, "%s-%s", cipher ? cipher : "?", mode ? mode : "?");

    crypt_free(cd);
    return 0;
}

/*
 * calculer_entropie_shannon – Estime H(X) en bits/octet sur un bloc du fichier.
 *
 * Principe :
 *   On lit `nb_octets` depuis `chemin` (fichier-image brut ou /dev/mapper/<dm>),
 *   on calcule la fréquence de chaque valeur d'octet (0–255), puis on applique
 *   la formule de Shannon :
 *
 *       H(X) = − Σ p(xi) · log2(p(xi))
 *
 *   Résultat exprimé en bits/octet.
 *   Valeur max = 8.0  →  distribution parfaitement uniforme (= chiffrement idéal).
 *   Valeur < 8.0      →  redondance détectable dans le ciphertext.
 *
 *   Usage typique : comparer H(X) avant/après chiffrement, ou entre algorithmes.
 *
 * Retourne H(X) ≥ 0.0, ou -1.0 en cas d'erreur.
 */
double calculer_entropie_shannon(const char *chemin, size_t nb_octets)
{
    uint64_t freq[256] = {0};
    uint8_t  buf[4096];
    size_t   lu = 0;

    int fd = open(chemin, O_RDONLY);
    if (fd < 0) {
        perror("calculer_entropie: open");
        return -1.0;
    }

    while (lu < nb_octets) {
        size_t  a_lire = nb_octets - lu;
        if (a_lire > sizeof(buf)) a_lire = sizeof(buf);
        ssize_t n = read(fd, buf, a_lire);
        if (n <= 0) break;
        for (ssize_t i = 0; i < n; i++) freq[buf[i]]++;
        lu += (size_t)n;
    }
    close(fd);

    if (lu == 0) return 0.0;

    double h = 0.0;
    for (int i = 0; i < 256; i++) {
        if (freq[i] == 0) continue;
        double p = (double)freq[i] / (double)lu;
        h -= p * log2(p);
    }
    return h;
}
