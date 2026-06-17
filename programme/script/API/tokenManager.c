#include "tokenManager.h"
#include <string.h>

// Les handlers civetweb s'exécutent dans plusieurs threads → mutex nécessaire.
// Le thread vpnListener peut aussi appeler sessionSupprimer.
static SessionAPI      sessions[SESSION_MAX];
static int             nb_sessions = 0;
static pthread_mutex_t mtx = PTHREAD_MUTEX_INITIALIZER;

void sessionInit(void)
{
    pthread_mutex_lock(&mtx);
    memset(sessions, 0, sizeof(sessions));
    nb_sessions = 0;
    pthread_mutex_unlock(&mtx);
}

int sessionAjouter(const char *token, const char *nomUser,
                   const char *vpnIp, time_t expireLe)
{
    pthread_mutex_lock(&mtx);
    if (nb_sessions >= SESSION_MAX) {
        pthread_mutex_unlock(&mtx);
        return -1;
    }
    SessionAPI *s = &sessions[nb_sessions++];
    strncpy(s->token,   token,   sizeof(s->token)   - 1);
    strncpy(s->nomUser, nomUser, sizeof(s->nomUser) - 1);
    strncpy(s->vpnIp,   vpnIp,   sizeof(s->vpnIp)   - 1);
    s->expireLe = expireLe;
    pthread_mutex_unlock(&mtx);
    return 0;
}

void sessionSupprimer(const char *token)
{
    pthread_mutex_lock(&mtx);
    for (int i = 0; i < nb_sessions; i++) {
        if (strcmp(sessions[i].token, token) == 0) {
            sessions[i] = sessions[--nb_sessions];
            break;
        }
    }
    pthread_mutex_unlock(&mtx);
}

void sessionVider(void)
{
    pthread_mutex_lock(&mtx);
    nb_sessions = 0;
    pthread_mutex_unlock(&mtx);
}

int sessionTrouver(const char *token, SessionAPI *out)
{
    pthread_mutex_lock(&mtx);
    for (int i = 0; i < nb_sessions; i++) {
        if (strcmp(sessions[i].token, token) == 0) {
            if (out) *out = sessions[i];
            pthread_mutex_unlock(&mtx);
            return 0;
        }
    }
    pthread_mutex_unlock(&mtx);
    return -1;
}

int sessionListerTous(SessionAPI *buf, int n)
{
    pthread_mutex_lock(&mtx);
    int copie = nb_sessions < n ? nb_sessions : n;
    for (int i = 0; i < copie; i++)
        buf[i] = sessions[i];
    pthread_mutex_unlock(&mtx);
    return copie;
}
