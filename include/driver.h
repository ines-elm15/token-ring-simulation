#ifndef DRIVER_H
#define DRIVER_H

#include "message.h"

/*  Constantes*/
#define TOKEN_TIMEOUT   5    /* secondes avant régénération du token  */
#define LOCALSOCK_PORT_BASE  9000 /* port fixe pour la communication interne Driver↔Comm */

/*Structure représentant l'état de la machine dans l'anneau*/
typedef struct {
    char name[MAX_NAME_LEN];   /* nom de cette machine ex: "machineA" */
    char my_ip[MAX_IP_LEN];    /* IP de cette machine                 */
    int  listen_port;          /* port d'écoute anneausockg           */

    char right_ip[MAX_IP_LEN]; /* IP du voisin droit                  */
    int  right_port;           /* port d'écoute du voisin droit       */

    int  sock_left;            /* fd socket écoute voisin gauche      */
    int  sock_right;           /* fd socket envoi voisin droit        */
    int  sock_local;           /* fd socket communication avec Comm   */
    int  sock_comm;            /* fd connexion acceptée depuis Comm   */

    int  has_token;            /* 1 si cette machine a le token       */
    int  comm_wants_to_send;   /* 1 si Comm a un message en attente   */
    int is_first;             /* 1 si c'est la première machine de l'anneau */
    int expecting_reconnect;      /* 1 si on attend une reconnexion du voisin droit (après JOIN/LEAVE) */
} DriverState;

/*Prototypes*/

/* Initialise les sockets et remplit la DriverState */
int  driver_init(DriverState *state, const char *name,
                 int listen_port, const char *right_ip, int right_port);

/* Boucle principale : select() sur les 3 sockets */
void driver_loop(DriverState *state);

/* Envoie un message sur anneausockd (voisin droit) */
int  driver_forward(DriverState *state, Message *msg);

/* Envoie un message à Comm via localsock */
int  driver_to_comm(DriverState *state, Message *msg);

void driver_handle_message(DriverState *state, Message *msg, int from_fd) ;

/* Reçoit un message depuis Comm via localsock */
int  driver_from_comm(DriverState *state, Message *msg);

/* Régénère un token et l'envoie dans l'anneau */
void driver_regenerate_token(DriverState *state);

#endif /* DRIVER_H */