#ifndef COMM_H
#define COMM_H

#include "message.h"

/* Constantes */
#define COMM_DRIVER_PORT LOCALSOCK_PORT  /* port pour rejoindre le Driver */

/* État de Comm  */
typedef struct {
    char name[MAX_NAME_LEN];  /* nom de cette machine */
    int  sock_driver;         /* fd socket vers le Driver */
} CommState;

/* Prototypes */
int  comm_init(CommState *state, const char *name, int driver_port);
void comm_loop(CommState *state);

/* Actions utilisateur */
void comm_send_message(CommState *state);
void comm_broadcast(CommState *state);
void comm_get_info(CommState *state);
void comm_send_file(CommState *state);

/* Envoie un message au Driver */
int  comm_to_driver(CommState *state, Message *msg);

/* Reçoit un message du Driver */
int  comm_from_driver(CommState *state, Message *msg);

/* Affiche un message reçu */
void comm_display_message(Message *msg);

#endif /* COMM_H */