#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/select.h>
#include <sys/time.h>
#include "driver.h"
#include "message.h"
#include <time.h>
#include <signal.h>
#include <netdb.h>
#include <sys/types.h>

/* Initialisation des sockets */
int driver_init(DriverState *state, const char *name,
                int listen_port, const char *right_ip, int right_port) {

    strncpy(state->name, name, MAX_NAME_LEN);
    state->listen_port = listen_port;
    strncpy(state->right_ip, right_ip, MAX_IP_LEN);
    state->right_port = right_port;
    state->has_token = 0;
    state->comm_wants_to_send = 0;
    state->sock_comm = -1;
    state->expecting_reconnect = 0;

    /* Récupère l'IP locale */
    /* On la laisse vide pour l'instant, le Driver la remplira via getsockname */
    memset(state->my_ip, 0, MAX_IP_LEN);

    /* 1. Socket d'écoute anneausockg */
    state->sock_left = socket(AF_INET, SOCK_STREAM, 0);
    if (state->sock_left < 0) { perror("socket anneausockg"); return -1; }

    int opt = 1;
    setsockopt(state->sock_left, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr_left;
    memset(&addr_left, 0, sizeof(addr_left));
    addr_left.sin_family      = AF_INET;
    addr_left.sin_addr.s_addr = INADDR_ANY;
    addr_left.sin_port        = htons(listen_port);

    if (bind(state->sock_left, (struct sockaddr*)&addr_left, sizeof(addr_left)) < 0) {
        perror("bind anneausockg"); return -1;
    }
    if (listen(state->sock_left, 5) < 0) {
        perror("listen anneausockg"); return -1;
    }

    /* Récupérer notre propre IP depuis la socket connectée */
    struct sockaddr_in my_addr;
    socklen_t my_len = sizeof(my_addr);
    getsockname(state->sock_right, (struct sockaddr*)&my_addr, &my_len);
    inet_ntop(AF_INET, &my_addr.sin_addr, state->my_ip, MAX_IP_LEN);
    printf("[Driver %s] Mon IP : %s\n", state->name, state->my_ip);

    /* Socket d'écoute localsock (Driver ↔ Comm) */
    state->sock_local = socket(AF_INET, SOCK_STREAM, 0);
    if (state->sock_local < 0) { perror("socket localsock"); return -1; }

    setsockopt(state->sock_local, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr_local;
    memset(&addr_local, 0, sizeof(addr_local));
    addr_local.sin_family      = AF_INET;
    addr_local.sin_addr.s_addr = INADDR_ANY;
    addr_local.sin_port        = htons(LOCALSOCK_PORT_BASE + listen_port % 1000); /* port unique par Driver pour éviter conflits */

    if (bind(state->sock_local, (struct sockaddr*)&addr_local, sizeof(addr_local)) < 0) {
        perror("bind localsock"); return -1;
    }
    if (listen(state->sock_local, 1) < 0) {
        perror("listen localsock"); return -1;
    }

    /* 3. Socket d'envoi anneausockd (vers voisin droit) */
    /* On ne connecte pas encore, le voisin droit doit être lancé d'abord */
    state->sock_right = -1;

    printf("[Driver %s] Initialisé. Écoute sur port %d\n", name, listen_port);
    printf("[Driver %s] Voisin droit : %s:%d\n", name, right_ip, right_port);
    return 0;
}

/* Connexion au voisin droit*/
int driver_connect_right(DriverState *state) {
    state->sock_right = socket(AF_INET, SOCK_STREAM, 0);
    if (state->sock_right < 0) { perror("socket anneausockd"); return -1; }

    struct sockaddr_in addr_right;
    memset(&addr_right, 0, sizeof(addr_right));
    addr_right.sin_family = AF_INET;
    addr_right.sin_port   = htons(state->right_port);
    if (inet_pton(AF_INET, state->right_ip, &addr_right.sin_addr) <= 0) {
        perror("inet_pton voisin droit"); return -1;
    }

    printf("[Driver %s] Connexion au voisin droit (tentatives toutes les 2s)...\n",
           state->name);
    while (connect(state->sock_right,
                   (struct sockaddr*)&addr_right, sizeof(addr_right)) < 0) {
        printf("[Driver %s] Voisin droit pas encore prêt, retry...\n", state->name);
        close(state->sock_right);
        sleep(2);
        state->sock_right = socket(AF_INET, SOCK_STREAM, 0);
        if (state->sock_right < 0) { perror("socket retry"); return -1; }
    }

    printf("[Driver %s] Connecté au voisin droit %s:%d\n",
           state->name, state->right_ip, state->right_port);

    /* Récupérer notre propre IP */
    // char hostname[256];
    // gethostname(hostname, sizeof(hostname));
    // struct hostent *host = gethostbyname(hostname);
    // if (host != NULL) {
    //     struct in_addr addr;
    //     addr.s_addr = *(unsigned long *)host->h_addr_list[0];
    //     inet_ntop(AF_INET, &addr, state->my_ip, MAX_IP_LEN);
    //     if (strncmp(state->my_ip, "127.", 4) != 0 &&
    //         strncmp(state->my_ip, "192.", 4) != 0 &&
    //         strncmp(state->my_ip, "10.",  3) != 0 &&
    //         strncmp(state->my_ip, "172.", 4) != 0) {
    //         strncpy(state->my_ip, "127.0.0.1", MAX_IP_LEN);
    //     }
    // } else {
    //     strncpy(state->my_ip, "127.0.0.1", MAX_IP_LEN);
    // }
    // printf("[Driver %s] Mon IP : %s\n", state->name, state->my_ip);

    //TEST LOCAL 
    
    strncpy(state->my_ip, "127.0.0.1", MAX_IP_LEN);
    printf("[Driver %s] Mon IP : %s\n", state->name, state->my_ip);
    
    /* Si c'est pas la première machine, envoyer JOIN */
    if (!state->is_first) {
        Message join;
        memset(&join, 0, sizeof(Message));
        join.type = JOIN;
        strncpy(join.source_name, state->name,       MAX_NAME_LEN);
        strncpy(join.source_ip,   state->my_ip,      MAX_IP_LEN);
        join.source_port = state->listen_port;
        strncpy(join.destination_name, state->right_ip, MAX_NAME_LEN);

        /* Envoyer JOIN directement au voisin droit */
        char buffer[sizeof(Message)];
        message_serialize(&join, buffer);
        send(state->sock_right, buffer, sizeof(Message), 0);
        printf("[Driver %s] JOIN envoyé au voisin droit\n", state->name);

        /* Attendre JOIN_ACK */
        char rbuffer[sizeof(Message)];
        int n = recv(state->sock_right, rbuffer, sizeof(Message), 0);
        if (n <= 0) {
            fprintf(stderr, "[Driver %s] Pas de JOIN_ACK reçu\n", state->name);
            return -1;
        }
        Message ack;
        message_deserialize(rbuffer, &ack);
        if (ack.type != JOIN_ACK) {
            fprintf(stderr, "[Driver %s] Message inattendu au lieu de JOIN_ACK\n",
                    state->name);
            return -1;
        }

        /* Mettre à jour notre voisin droit avec les infos reçues */
        strncpy(state->right_ip,  ack.extra_ip,  MAX_IP_LEN);
        state->right_port = ack.extra_port;
        printf("[Driver %s] JOIN_ACK reçu — nouveau voisin droit : %s:%d\n",
               state->name, state->right_ip, state->right_port);

        /* Fermer la connexion temporaire vers B et se connecter vers A */
        close(state->sock_right);
        state->sock_right = -1;
        /* La reconnexion vers le vrai voisin droit se fera via driver_loop */
    }

    return 0;
}

/* Envoi d'un message sur anneausockd */
int driver_forward(DriverState *state, Message *msg) {
    if (state->sock_right < 0) {
        printf("[Driver %s] Pas de voisin droit\n", state->name);
        return -1;
    }
    char buffer[sizeof(Message)];
    message_serialize(msg, buffer);
    int n = send(state->sock_right, buffer, sizeof(Message), 0);
    if (n < 0) {
        perror("send anneausockd");
        close(state->sock_right);
        state->sock_right = -1;  /* marquer comme invalide */
        return -1;
    }
    return 0;
}

/* Envoi d'un message à Comm via localsock */
int driver_to_comm(DriverState *state, Message *msg) {
    if (state->sock_comm < 0) {
        fprintf(stderr, "[Driver] Comm non connecté\n");
        return -1;
    }
    char buffer[sizeof(Message)];
    message_serialize(msg, buffer);
    int n = send(state->sock_comm, buffer, sizeof(Message), 0);
    if (n < 0) { perror("send localsock→Comm"); return -1; }
    return 0;
}

/* Réception d'un message depuis Comm */
int driver_from_comm(DriverState *state, Message *msg) {
    char buffer[sizeof(Message)];
    int n = recv(state->sock_comm, buffer, sizeof(Message), 0);
    if (n <= 0) return -1;
    message_deserialize(buffer, msg);
    return 0;
}

/* Régénération du token*/
void driver_regenerate_token(DriverState *state) {
    if (state->sock_right < 0) {
        printf("[Driver %s] Pas de voisin droit — token en attente\n", state->name);
        return;
    }
    if (!state->is_first) {
        /* Seule la machine initiale régénère le token */
        return;
    }
    printf("[Driver %s] Token perdu — régénération\n", state->name);
    Message token;
    memset(&token, 0, sizeof(Message));
    token.type = TOKEN;
    strncpy(token.source_name, state->name, MAX_NAME_LEN);
    token.taille = 0;
    driver_forward(state, &token);
}

/* Traitement d'un message reçu depuis l'anneau */
void driver_handle_message(DriverState *state, Message *msg, int from_fd) {
    switch (msg->type) {

        case TOKEN:
        printf("[Driver %s] Token reçu — comm_wants=%d sock_comm=%d\n", 
        state->name, state->comm_wants_to_send, state->sock_comm);
        if (state->comm_wants_to_send) {
            driver_to_comm(state, msg);
            state->comm_wants_to_send = 0;
    }   else {
            usleep(500000);
            printf("[Driver %s] Forward token vers voisin droit\n", state->name);
            driver_forward(state, msg);
        }
        break;

        case MSG:
        case FILE_MSG:
            if (strcmp(msg->destination_name, state->name) == 0) {
                printf("[Driver %s] Message pour moi → envoi à Comm\n", state->name);
                driver_to_comm(state, msg);
            } else {
                driver_forward(state, msg);
            }
            break;

        case DIFFUSION:
            /* Envoyer à Comm si ce n'est pas notre propre diffusion */
            if (strcmp(msg->source_name, state->name) != 0) {
                driver_to_comm(state, msg);
            }
            /* Forwarder sauf si le message a fait le tour complet */
            if (strcmp(msg->source_name, state->name) != 0) {
                driver_forward(state, msg);
            } else {
                printf("[Driver %s] Diffusion revenue à la source — on l'arrête\n", state->name);
            }
            break;

            case JOIN:
            if (msg->taille == 1) {
                /* Notification simple, juste forwarder et notifier Comm */
                if (strcmp(msg->source_name, state->name) != 0) {
                    driver_to_comm(state, msg);
                    driver_forward(state, msg);
                }
            } else {
                /* Reconfiguration réseau */
                printf("[Driver %s] JOIN reçu de [%s] — insertion dans l'anneau\n",
                       state->name, msg->source_name);
        
                Message ack;
                memset(&ack, 0, sizeof(Message));
                ack.type = JOIN_ACK;
                strncpy(ack.source_name,      state->name,      MAX_NAME_LEN);
                strncpy(ack.destination_name, msg->source_name, MAX_NAME_LEN);
        
                if (state->sock_right < 0) {
                    strncpy(ack.extra_ip,   state->my_ip,    MAX_IP_LEN);
                    ack.extra_port = state->listen_port;
                } else {
                    strncpy(ack.extra_ip,   state->right_ip, MAX_IP_LEN);
                    ack.extra_port = state->right_port;
                }
        
                char buffer[sizeof(Message)];
                message_serialize(&ack, buffer);
                send(from_fd, buffer, sizeof(Message), 0);
        
                strncpy(state->right_ip,  msg->source_ip,   MAX_IP_LEN);
                state->right_port = msg->source_port;
                if (state->sock_right >= 0) {
                    close(state->sock_right);
                    state->sock_right = -1;
                    state->expecting_reconnect = 1;
                }
        
                if (state->sock_comm >= 0) {
                    driver_to_comm(state, msg);
                }
            }
            break;
        
        case JOIN_ACK:
            /* On reçoit les infos du voisin droit qu'on doit rejoindre */
            {
                strncpy(state->right_ip,  msg->extra_ip,  MAX_IP_LEN);
                state->right_port = msg->extra_port;
                /* Reconnecter sock_right vers le bon voisin */
                close(state->sock_right);
                state->sock_right = -1;
            }
            break;
        
            case LEAVE:
            if (msg->source_port == state->right_port &&
                strcmp(msg->source_ip, state->right_ip) == 0) {
                /* C'est notre voisin droit qui quitte */
                printf("[Driver %s] Voisin droit [%s] quitte — reconnexion vers %s:%d\n",
                       state->name, msg->source_name, msg->extra_ip, msg->extra_port);
                strncpy(state->right_ip,  msg->extra_ip,  MAX_IP_LEN);
                state->right_port = msg->extra_port;
                close(state->sock_right);
                state->sock_right = -1;
                /* Notifier Comm */
                if (state->sock_comm >= 0) {
                    driver_to_comm(state, msg);
                }
            } else {
                /* Pas notre voisin droit — forwarder */
                driver_forward(state, msg);
                /* Notifier Comm */
                if (state->sock_comm >= 0 &&
                    strcmp(msg->source_name, state->name) != 0) {
                    driver_to_comm(state, msg);
                }
            }
            break;

            case INFO:
            /* Répondre avec nos infos */
            {
                Message rep;
                memset(&rep, 0, sizeof(Message));
                rep.type = INFO_REP;
                strncpy(rep.source_name,      state->name,   MAX_NAME_LEN);
                strncpy(rep.destination_name, msg->source_name, MAX_NAME_LEN);
                strncpy(rep.source_ip,        state->my_ip,  MAX_IP_LEN);
                rep.source_port = state->listen_port;
                rep.taille = 0;
                driver_forward(state, &rep);
            }
            /* Forwarder INFO seulement si pas revenue à la source */
            if (strcmp(msg->source_name, state->name) != 0) {
                driver_forward(state, msg);
            } else {
                printf("[Driver %s] INFO revenue à la source — on l'arrête\n", state->name);
            }
            break;
        
        case INFO_REP:
            if (strcmp(msg->destination_name, state->name) == 0) {
                /* C'est pour nous → envoyer à Comm */
                driver_to_comm(state, msg);
            } else {
                /* Forwarder */
                driver_forward(state, msg);
            }
            break;
        
        case ACK:
            if (strcmp(msg->destination_name, state->name) == 0) {
                driver_to_comm(state, msg);
            } else {
                driver_forward(state, msg);
            }
            break;
         
    }
}

/* Boucle principale */
void driver_loop(DriverState *state) {
    fd_set readfds;
    struct timeval timeout;
    int accepted_left = -1;
    time_t last_token_time = time(NULL);  /* timestamp du dernier token vu */

    while (1) {
        FD_ZERO(&readfds);
        FD_SET(state->sock_left, &readfds);
        FD_SET(state->sock_local, &readfds);

        if (accepted_left >= 0)    FD_SET(accepted_left, &readfds);
        if (state->sock_comm >= 0) FD_SET(state->sock_comm, &readfds);

        int maxfd = state->sock_left;
        if (state->sock_local  > maxfd) maxfd = state->sock_local;
        if (accepted_left      > maxfd) maxfd = accepted_left;
        if (state->sock_comm   > maxfd) maxfd = state->sock_comm;

        /* Timeout court, on vérifie juste si le token est perdu */
        timeout.tv_sec  = 1;
        timeout.tv_usec = 0;

        int activity = select(maxfd + 1, &readfds, NULL, NULL, &timeout);
        if (activity < 0) { perror("select"); break; }

        /* Vérification token perdu */
        if (difftime(time(NULL), last_token_time) > TOKEN_TIMEOUT) {
            driver_regenerate_token(state);
            last_token_time = time(NULL);
            continue;
        }

        /* Tentative de reconnexion au voisin droit si perdu */
        if (state->sock_right < 0) {
            state->sock_right = socket(AF_INET, SOCK_STREAM, 0);
            struct sockaddr_in addr_right;
            memset(&addr_right, 0, sizeof(addr_right));
            addr_right.sin_family = AF_INET;
            addr_right.sin_port   = htons(state->right_port);
            inet_pton(AF_INET, state->right_ip, &addr_right.sin_addr);
            if (connect(state->sock_right,
                        (struct sockaddr*)&addr_right, sizeof(addr_right)) < 0) {
                close(state->sock_right);
                state->sock_right = -1;
            } else {
                printf("[Driver %s] Reconnecté au voisin droit %s:%d\n",
                       state->name, state->right_ip, state->right_port);
                last_token_time = time(NULL);
            }
        }

        if (activity == 0) continue;  /* pas d'activité, on reboucle */

        /* Nouvelle connexion depuis le voisin gauche */
        if (FD_ISSET(state->sock_left, &readfds)) {
            int new_conn = accept(state->sock_left, NULL, NULL);
            if (new_conn < 0) {
                perror("accept anneausockg");
            } else {
                if (accepted_left >= 0) {
                    close(accepted_left);
                }
                accepted_left = new_conn;
                printf("[Driver %s] Voisin gauche connecté\n", state->name);
            }
        }

        /* Nouvelle connexion depuis Comm */
        if (FD_ISSET(state->sock_local, &readfds)) {
            state->sock_comm = accept(state->sock_local, NULL, NULL);
            if (state->sock_comm < 0) perror("accept localsock");
            else printf("[Driver %s] Comm connecté\n", state->name);
        }

        /* Message reçu depuis l'anneau */
        if (accepted_left >= 0 && FD_ISSET(accepted_left, &readfds)) {
            char buffer[sizeof(Message)];
            int n = recv(accepted_left, buffer, sizeof(Message), 0);
            if (n <= 0) {
                if (state->expecting_reconnect) {
                    printf("[Driver %s] Reconnexion attendue — OK\n", state->name);
                    state->expecting_reconnect = 0;
                } else {
                    printf("[Driver %s] Voisin gauche déconnecté — attente d'un nouveau voisin\n",
                           state->name);
                }
                close(accepted_left);
                accepted_left = -1;
                last_token_time = time(NULL);
            } else {
                Message msg;
                message_deserialize(buffer, &msg);
                last_token_time = time(NULL);
                driver_handle_message(state, &msg, accepted_left);
            }
        }

        /* Message reçu depuis Comm */
        if (state->sock_comm >= 0 && FD_ISSET(state->sock_comm, &readfds)) {
            Message msg;
            if (driver_from_comm(state, &msg) < 0) {
                printf("[Driver %s] Comm déconnecté\n", state->name);
                close(state->sock_comm);
                state->sock_comm = -1;
            } else {
                    printf("[Driver %s] Message reçu depuis Comm — type=%d taille=%d\n",
                    state->name, msg.type, msg.taille);  /* DEBUG */
                    if (msg.type == TOKEN && msg.taille == -1) {
                        state->comm_wants_to_send = 1;
                        printf("[Driver %s] Comm veut émettre — attente du token\n", state->name);
                } else {
                    /* Si c'est un LEAVE, enrichir avec les infos du voisin droit */
                    if (msg.type == LEAVE) {
                        strncpy(msg.source_ip,  state->my_ip,   MAX_IP_LEN);
                        msg.source_port = state->listen_port;
                        strncpy(msg.extra_ip,   state->right_ip, MAX_IP_LEN);
                        msg.extra_port  = state->right_port;
                    }
                    driver_forward(state, &msg);
                }
            }
        }
    }
}

/* Main */
int main(int argc, char *argv[]) {
    signal(SIGPIPE, SIG_IGN);
    if (argc < 5) {
        fprintf(stderr, "Usage: %s <nom> <port_ecoute> <ip_voisin_droit> <port_voisin_droit>\n", argv[0]);
        fprintf(stderr, "Ex:    %s machineA 8001 192.168.1.2 8001\n", argv[0]);
        return 1;
    }

    DriverState state;
    const char *name       = argv[1];
    int         listen_port = atoi(argv[2]);
    const char *right_ip   = argv[3];
    int         right_port  = atoi(argv[4]);

    state.is_first = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--token") == 0) {
            state.is_first = 1;
            break;
        }
    }

    if (driver_init(&state, name, listen_port, right_ip, right_port) < 0) {
        fprintf(stderr, "[Driver] Erreur d'initialisation\n");
        return 1;
    }

    /* Connexion au voisin droit */
    if (!state.is_first || state.right_port != state.listen_port) {
        printf("[Driver %s] Connexion au voisin droit...\n", name);
        if (driver_connect_right(&state) < 0) {
            fprintf(stderr, "[Driver] Impossible de joindre le voisin droit\n");
            return 1;
        }
    } else {
        /* Première machine seule — pas de voisin droit pour l'instant */
        printf("[Driver %s] Premier nœud — en attente de connexions\n", name);
        strncpy(state.my_ip, "127.0.0.1", MAX_IP_LEN);
        state.right_ip[0] = '\0';
        state.right_port = 0;
        state.sock_right = -1;
    }

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--token") == 0) {
            printf("[Driver %s] Je génère le token initial\n", name);
            sleep(1); /* laisser le temps à la connexion de s'établir */
            driver_regenerate_token(&state);
            break;
        }
    }

    driver_loop(&state);

    close(state.sock_left);
    close(state.sock_right);
    close(state.sock_local);
    return 0;
}