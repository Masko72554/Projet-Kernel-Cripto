#include "config.h"
#include "libs/cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DEF_PORT       8080
#define DEF_ADDR       "10.0.0.1"
#define DEF_MAX_CONN   2
#define DEF_DUREE_TOK  180
#define DEF_MAX_SZ_MB  50
#define DEF_WG_IFACE   "wg0"

Config *configLoad(const char *path)
{
    if (!path) return NULL;

    FILE *f = fopen(path, "r");
    if (!f) { fprintf(stderr, "config: impossible d'ouvrir %s\n", path); return NULL; }

    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = malloc((size_t)sz + 1);
    if (!buf) { fclose(f); return NULL; }
    size_t rd = fread(buf, 1, (size_t)sz, f);
    buf[rd] = '\0';
    fclose(f);

    cJSON *root = cJSON_Parse(buf);
    free(buf);
    if (!root) {
        fprintf(stderr, "config: JSON invalide (%s)\n", cJSON_GetErrorPtr());
        return NULL;
    }

    Config *cfg = calloc(1, sizeof(Config));
    if (!cfg) { cJSON_Delete(root); return NULL; }

    // ── Section "server" ─────────────────────────────────────────────
    cJSON *serv = cJSON_GetObjectItem(root, "server");
    cJSON *item;

    item = serv ? cJSON_GetObjectItem(serv, "port") : NULL;
    cfg->portServ = item ? item->valueint : DEF_PORT;

    item = serv ? cJSON_GetObjectItem(serv, "adresse") : NULL;
    cfg->addrServ = strdup(item ? item->valuestring : DEF_ADDR);

    item = serv ? cJSON_GetObjectItem(serv, "max_connexions") : NULL;
    cfg->maxConnexions = item ? item->valueint : DEF_MAX_CONN;

    item = serv ? cJSON_GetObjectItem(serv, "interface_wg") : NULL;
    cfg->wgInterface = strdup(item ? item->valuestring : DEF_WG_IFACE);

    // ── Section "securite" ───────────────────────────────────────────
    cJSON *sec = cJSON_GetObjectItem(root, "securite");

    item = sec ? cJSON_GetObjectItem(sec, "duree_token_sec") : NULL;
    cfg->dureeToken = item ? item->valueint : DEF_DUREE_TOK;

    item = sec ? cJSON_GetObjectItem(sec, "vpn_requis") : NULL;
    cfg->vpnReqis = item ? cJSON_IsTrue(item) : true;

    item = sec ? cJSON_GetObjectItem(sec, "max_fichier_mo") : NULL;
    cfg->maxFichierSz = (size_t)(item ? item->valueint : DEF_MAX_SZ_MB) * 1024 * 1024;

    cJSON_Delete(root);
    return cfg;
}

void configFree(Config *cfg)
{
    if (!cfg) return;
    free(cfg->addrServ);
    free(cfg->wgInterface);
    free(cfg);
}

bool configValid(const Config *cfg)
{
    if (!cfg) return false;
    bool ok = true;

    if (cfg->portServ < 1 || cfg->portServ > 65535) {
        fprintf(stderr, "config: port invalide (%d)\n", cfg->portServ); ok = false;
    }
    if (!cfg->addrServ || !*cfg->addrServ) {
        fprintf(stderr, "config: adresse manquante\n"); ok = false;
    }
    if (cfg->maxConnexions < 1) {
        fprintf(stderr, "config: max_connexions invalide (%d)\n", cfg->maxConnexions); ok = false;
    }
    if (cfg->dureeToken < 30) {
        fprintf(stderr, "config: duree_token_sec très courte (%ds)\n", cfg->dureeToken);
    }
    if (cfg->maxFichierSz == 0) {
        fprintf(stderr, "config: max_fichier_mo invalide\n"); ok = false;
    }
    if (!cfg->wgInterface || !*cfg->wgInterface) {
        fprintf(stderr, "config: interface_wg manquante\n"); ok = false;
    }
    return ok;
}
