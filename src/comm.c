#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/select.h>
#include <fcntl.h>
#include <sys/stat.h>
#include "comm.h"
#include "driver.h"
#include "message.h"

/* Initialisation : connexion au Driver */
int comm_init(CommState *state, const char *name, int driver_port) {
    strncpy(state->name, name, MAX_NAME_LEN);

    state->sock_driver = socket(AF_INET, SOCK_STREAM, 0);
    if (state->sock_driver < 0) { perror("socket comm→driver"); return -1; }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_port        = htons(LOCALSOCK_PORT_BASE + driver_port % 1000); /* port unique par Driver pour éviter conflits */
    addr.sin_addr.s_addr = inet_addr("127.0.0.1");

    if (connect(state->sock_driver, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        perror("connect comm→driver");
        return -1;
    }

    printf("[Comm %s] Connecté au Driver\n", name);
    return 0;
}

/* Envoi d'un message au Driver  */
int comm_to_driver(CommState *state, Message *msg) {
    char buffer[sizeof(Message)];
    message_serialize(msg, buffer);
    int n = send(state->sock_driver, buffer, sizeof(Message), 0);
    if (n < 0) { perror("send comm→driver"); return -1; }
    return 0;
}

/* Réception d'un message depuis le Driver */
int comm_from_driver(CommState *state, Message *msg) {
    char buffer[sizeof(Message)];
    int n = recv(state->sock_driver, buffer, sizeof(Message), 0);
    if (n <= 0) return -1;
    message_deserialize(buffer, msg);
    return 0;
}

/* Affichage d'un message reçu */
void comm_display_message(Message *msg) {
    switch (msg->type) {
        case MSG:
            printf("\n📨 Message de [%s] : %s\n", msg->source_name, msg->data);
            break;
        case DIFFUSION:
            printf("\n📢 Diffusion de [%s] : %s\n", msg->source_name, msg->data);
            break;
        case INFO_REP:
            printf("  %-20s %-16s %d\n",
                   msg->source_name, msg->source_ip, msg->source_port);
            break;
        case FILE_MSG:
            printf("\n📁 Fichier reçu de [%s] (%d octets)\n",
                   msg->source_name, msg->taille);
            break;
        case JOIN:
            printf("\n🔗 [%s] a rejoint l'anneau\n", msg->source_name);
            break;
        case LEAVE:
            printf("\n🔌 [%s] a quitté l'anneau\n", msg->source_name);
            break;
        case TOKEN:
            /* Le Driver nous cède le token,on peut émettre */
            printf("\n[Comm] Token reçu — émission autorisée\n");
            break;
        default:
            break;
    }
}

/* Envoyer un message unicast */
void comm_send_message(CommState *state) {
    Message msg;
    memset(&msg, 0, sizeof(Message));

    /* Signaler au Driver qu'on veut émettre */
    Message req;
    memset(&req, 0, sizeof(Message));
    req.type   = TOKEN;
    req.taille = -1;
    strncpy(req.source_name, state->name, MAX_NAME_LEN);
    comm_to_driver(state, &req);
    
    /* Attendre le token avec timeout */
    printf("[Comm] En attente du token...\n");
    fd_set fds;
    struct timeval tv;
    Message token;
    int got_token = 0;
    
    while (!got_token) {
        FD_ZERO(&fds);
        FD_SET(state->sock_driver, &fds);
        tv.tv_sec = 10; tv.tv_usec = 0;
        int r = select(state->sock_driver + 1, &fds, NULL, NULL, &tv);
        if (r <= 0) {
            printf("[Comm] Timeout — token non reçu\n");
            return;
        }
        comm_from_driver(state, &token);
        if (token.type == TOKEN) {
            got_token = 1;
        } else {
            /* C'est un autre message, l'afficher et continuer d'attendre */
            comm_display_message(&token);
        }
    }

    /* Demander destination et message */
    printf("Destination : ");
    fflush(stdout);
    char dest[MAX_NAME_LEN];
    fgets(dest, MAX_NAME_LEN, stdin);
    dest[strcspn(dest, "\n")] = 0;

    printf("Message : ");
    fflush(stdout);
    fgets(msg.data, MAX_DATA_SIZE, stdin);
    msg.data[strcspn(msg.data, "\n")] = 0;

    msg.type   = MSG;
    msg.taille = strlen(msg.data);
    strncpy(msg.source_name,      state->name, MAX_NAME_LEN);
    strncpy(msg.destination_name, dest,        MAX_NAME_LEN);

    comm_to_driver(state, &msg);

    /* Remettre le token dans l'anneau */
    Message new_token;
    memset(&new_token, 0, sizeof(Message));
    new_token.type = TOKEN;
    strncpy(new_token.source_name, state->name, MAX_NAME_LEN);
    comm_to_driver(state, &new_token);

    printf("[Comm] Message envoyé à [%s]\n", dest);
}

/* Diffuser un message */
void comm_broadcast(CommState *state) {
    Message msg;
    memset(&msg, 0, sizeof(Message));

    /* Signaler au Driver qu'on veut émettre */
    Message req;
    memset(&req, 0, sizeof(Message));
    req.type   = TOKEN;
    req.taille = -1;
    strncpy(req.source_name, state->name, MAX_NAME_LEN);
    comm_to_driver(state, &req);
    
    /* Attendre le token avec timeout */
    printf("[Comm] En attente du token...\n");
    fd_set fds;
    struct timeval tv;
    Message token;
    int got_token = 0;
    
    while (!got_token) {
        FD_ZERO(&fds);
        FD_SET(state->sock_driver, &fds);
        tv.tv_sec = 10; tv.tv_usec = 0;
        int r = select(state->sock_driver + 1, &fds, NULL, NULL, &tv);
        if (r <= 0) {
            printf("[Comm] Timeout — token non reçu\n");
            return;
        }
        comm_from_driver(state, &token);
        if (token.type == TOKEN) {
            got_token = 1;
        } else {
            /* C'est un autre message, l'afficher et continuer d'attendre */
            comm_display_message(&token);
        }
    }

    printf("Message à diffuser : ");
    fflush(stdout);
    fgets(msg.data, MAX_DATA_SIZE, stdin);
    msg.data[strcspn(msg.data, "\n")] = 0;

    msg.type   = DIFFUSION;
    msg.taille = strlen(msg.data);
    strncpy(msg.source_name,      state->name, MAX_NAME_LEN);
    strncpy(msg.destination_name, "ALL",       MAX_NAME_LEN);

    comm_to_driver(state, &msg);

    /* Remettre le token */
    Message new_token;
    memset(&new_token, 0, sizeof(Message));
    new_token.type = TOKEN;
    strncpy(new_token.source_name, state->name, MAX_NAME_LEN);
    comm_to_driver(state, &new_token);

    printf("[Comm] Diffusion envoyée\n");
}

/* Récupérer les infos des machines*/
void comm_get_info(CommState *state) {
    Message msg;
    memset(&msg, 0, sizeof(Message));

    /* Signaler au Driver qu'on veut émettre */
    Message req;
    memset(&req, 0, sizeof(Message));
    req.type   = TOKEN;
    req.taille = -1;
    strncpy(req.source_name, state->name, MAX_NAME_LEN);
    comm_to_driver(state, &req);

    /* Attendre le token avec timeout */
    printf("[Comm] En attente du token...\n");
    int got_token = 0;
    Message token;

    while (!got_token) {
        fd_set fds;
        struct timeval tv;
        FD_ZERO(&fds);
        FD_SET(state->sock_driver, &fds);
        tv.tv_sec = 10; tv.tv_usec = 0;
        int r = select(state->sock_driver + 1, &fds, NULL, NULL, &tv);
        if (r <= 0) {
            printf("[Comm] Timeout — token non reçu\n");
            return;
        }
        comm_from_driver(state, &token);
        if (token.type == TOKEN) {
            got_token = 1;
        } else {
            comm_display_message(&token);
        }
    }

    msg.type = INFO;
    strncpy(msg.source_name,      state->name, MAX_NAME_LEN);
    strncpy(msg.destination_name, "ALL",       MAX_NAME_LEN);
    msg.taille = 0;
    comm_to_driver(state, &msg);

    /* Remettre le token */
    Message new_token;
    memset(&new_token, 0, sizeof(Message));
    new_token.type = TOKEN;
    strncpy(new_token.source_name, state->name, MAX_NAME_LEN);
    comm_to_driver(state, &new_token);

    /* Attendre et afficher les réponses */
    printf("\n%-20s %-16s %s\n", "Machine", "Adresse", "Port");
    printf("─────────────────────────────────────────\n");

    while (1) {
        fd_set fds2;
        struct timeval tv2;
        FD_ZERO(&fds2);
        FD_SET(state->sock_driver, &fds2);
        tv2.tv_sec = 1; tv2.tv_usec = 0;
        if (select(state->sock_driver + 1, &fds2, NULL, NULL, &tv2) <= 0) break;
        Message rep;
        if (comm_from_driver(state, &rep) < 0) break;
        comm_display_message(&rep);
    }
}

/* Transfert de fichier */
void comm_send_file(CommState *state) {
    char dest[MAX_NAME_LEN];
    char filename[256];

    printf("Destination : ");
    fflush(stdout);
    fgets(dest, MAX_NAME_LEN, stdin);
    dest[strcspn(dest, "\n")] = 0;

    printf("Nom du fichier : ");
    fflush(stdout);
    fgets(filename, 256, stdin);
    filename[strcspn(filename, "\n")] = 0;

    /* Vérifier que le fichier existe */
    FILE *f = fopen(filename, "rb");
    if (!f) {
        printf("[Comm] Erreur : fichier '%s' introuvable\n", filename);
        return;
    }

    /* Signaler au Driver qu'on veut émettre */
    Message req;
    memset(&req, 0, sizeof(Message));
    req.type   = TOKEN;
    req.taille = -1;
    strncpy(req.source_name, state->name, MAX_NAME_LEN);
    comm_to_driver(state, &req);
    
    /* Attendre le token avec timeout */
    printf("[Comm] En attente du token...\n");
    fd_set fds;
    struct timeval tv;
    Message token;
    int got_token = 0;
    
    while (!got_token) {
        FD_ZERO(&fds);
        FD_SET(state->sock_driver, &fds);
        tv.tv_sec = 10; tv.tv_usec = 0;
        int r = select(state->sock_driver + 1, &fds, NULL, NULL, &tv);
        if (r <= 0) {
            printf("[Comm] Timeout — token non reçu\n");
            return;
        }
        comm_from_driver(state, &token);
        if (token.type == TOKEN) {
            got_token = 1;
        } else {
            /* C'est un autre message — l'afficher et continuer d'attendre */
            comm_display_message(&token);
        }
    }

    /* Envoyer le fichier en chunks */
    Message chunk;
    int total = 0, chunk_num = 0;

    while (!feof(f)) {
        memset(&chunk, 0, sizeof(Message));
        chunk.type = FILE_MSG;
        strncpy(chunk.source_name,      state->name, MAX_NAME_LEN);
        strncpy(chunk.destination_name, dest,        MAX_NAME_LEN);

        /* Stocker le nom de fichier dans les premiers octets de data */
        if (chunk_num == 0) {
            strncpy(chunk.data, filename, 255);
            chunk.taille = -1;  /* -1 = c'est le header avec le nom */
            comm_to_driver(state, &chunk);
            memset(&chunk, 0, sizeof(Message));
            chunk.type = FILE_MSG;
            strncpy(chunk.source_name,      state->name, MAX_NAME_LEN);
            strncpy(chunk.destination_name, dest,        MAX_NAME_LEN);
        }

        chunk.taille = fread(chunk.data, 1, MAX_DATA_SIZE, f);
        if (chunk.taille <= 0) break;

        total += chunk.taille;
        comm_to_driver(state, &chunk);
        chunk_num++;
    }

    fclose(f);

    /* Envoyer un chunk final taille=0 pour signaler la fin */
    memset(&chunk, 0, sizeof(Message));
    chunk.type   = FILE_MSG;
    chunk.taille = 0;
    strncpy(chunk.source_name,      state->name, MAX_NAME_LEN);
    strncpy(chunk.destination_name, dest,        MAX_NAME_LEN);
    comm_to_driver(state, &chunk);

    /* Remettre le token */
    Message new_token;
    memset(&new_token, 0, sizeof(Message));
    new_token.type = TOKEN;
    strncpy(new_token.source_name, state->name, MAX_NAME_LEN);
    comm_to_driver(state, &new_token);

    printf("[Comm] Fichier '%s' envoyé (%d octets, %d chunks)\n",
           filename, total, chunk_num);
}

/* Réception d'un fichier (appelée depuis comm_loop)*/
void comm_receive_file(CommState *state, Message *first_msg) {
    /* Le premier message contient le nom du fichier */
    char filename[256];
    char truncated[251];
    strncpy(truncated, first_msg->data, 250);
    truncated[250] = '\0';
    char *basename = strrchr(truncated, '/');
    if (basename) basename++;
    else basename = truncated;
    snprintf(filename, sizeof(filename), "recu_%s", basename);

    FILE *f = fopen(filename, "wb");
    if (!f) {
        printf("[Comm] Erreur : impossible de créer '%s'\n", filename);
        return;
    }

    printf("[Comm] Réception du fichier '%s'...\n", filename);
    int total = 0;

    while (1) {
        Message chunk;
        if (comm_from_driver(state, &chunk) < 0) {
            printf("[Comm] Erreur pendant la réception\n");
            break;
        }

        /* Fin du transfert */
        if (chunk.taille == 0) {
            printf("[Comm] Fichier reçu : '%s' (%d octets)\n", filename, total);
            break;
        }

        /* Écrire le chunk */
        fwrite(chunk.data, 1, chunk.taille, f);
        total += chunk.taille;

        
    }

    fclose(f);
}

/* Boucle principale avec menu */
void comm_loop(CommState *state) {
    fd_set readfds;

    /* Afficher le menu une première fois */
    printf("\n╔══════════════════════════════╗\n");
    printf("║  Anneau Token Ring — %s\n", state->name);
    printf("╠══════════════════════════════╣\n");
    printf("║  1. Envoyer un message       ║\n");
    printf("║  2. Diffuser                 ║\n");
    printf("║  3. Récupérer infos réseau   ║\n");
    printf("║  4. Transférer un fichier    ║\n");
    printf("║  0. Quitter l'anneau         ║\n");
    printf("╚══════════════════════════════╝\n");
    printf("Choix : ");
    fflush(stdout);

    while (1) {
        FD_ZERO(&readfds);
        FD_SET(STDIN_FILENO, &readfds);
        FD_SET(state->sock_driver, &readfds);
        int maxfd = state->sock_driver;

        select(maxfd + 1, &readfds, NULL, NULL, NULL);

        /* Message entrant depuis le Driver */
        if (FD_ISSET(state->sock_driver, &readfds)) {
            Message msg;
            if (comm_from_driver(state, &msg) < 0) {
                printf("[Comm] Driver déconnecté\n");
                break;
            }
            /* Traitement spécial pour les fichiers */
            if (msg.type == FILE_MSG && msg.taille == -1) {
                comm_receive_file(state, &msg);
            } else {
                comm_display_message(&msg);
            }
            printf("Choix : ");
            fflush(stdout);
            continue;
        }

        /* Entrée utilisateur */
        if (FD_ISSET(STDIN_FILENO, &readfds)) {
            char input[8];
            fgets(input, sizeof(input), stdin);
            int choix = atoi(input);

            switch (choix) {
                case 1: comm_send_message(state); break;
                case 2: comm_broadcast(state);    break;
                case 3: comm_get_info(state);     break;
                case 4: comm_send_file(state);    break;
                case 0: {
                    Message leave;
                    memset(&leave, 0, sizeof(Message));
                    leave.type = LEAVE;
                    strncpy(leave.source_name, state->name, MAX_NAME_LEN);
                    strncpy(leave.destination_name, "ALL", MAX_NAME_LEN);
                    comm_to_driver(state, &leave);
                    printf("[Comm] Déconnexion de l'anneau\n");
                    return;
                }
                default:
                    printf("Choix invalide\n");
            }

            /* Réafficher le menu après une action */
            printf("\n╔══════════════════════════════╗\n");
            printf("║  Anneau Token Ring — %s\n", state->name);
            printf("╠══════════════════════════════╣\n");
            printf("║  1. Envoyer un message       ║\n");
            printf("║  2. Diffuser                 ║\n");
            printf("║  3. Récupérer infos réseau   ║\n");
            printf("║  4. Transférer un fichier    ║\n");
            printf("║  0. Quitter l'anneau         ║\n");
            printf("╚══════════════════════════════╝\n");
            printf("Choix : ");
            fflush(stdout);
        }
    }
}

/*Main */
int main(int argc, char *argv[]) {
    if (argc != 3) {
        fprintf(stderr, "Usage: %s <nom>\n", argv[0]);
        fprintf(stderr, "Ex:    %s machineA\n", argv[0]);
        return 1;
    }

    int driver_port = atoi(argv[2]);

    CommState state;
    if (comm_init(&state, argv[1], driver_port) < 0) {
        fprintf(stderr, "[Comm] Erreur : le Driver doit être lancé avant Comm\n");
        return 1;
    }

    /* Annoncer l'arrivée dans l'anneau via notification */
    Message join;
    memset(&join, 0, sizeof(Message));
    join.type = JOIN;
    join.taille = 1;  /* taille=1 = notification, pas reconfiguration */
    strncpy(join.source_name,      state.name, MAX_NAME_LEN);
    strncpy(join.destination_name, "ALL",      MAX_NAME_LEN);
    comm_to_driver(&state, &join);

    comm_loop(&state);

    close(state.sock_driver);
    return 0;
}