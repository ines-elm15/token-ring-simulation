#ifndef MESSAGE_H
#define MESSAGE_H

#define MAX_DATA_SIZE 4096
#define MAX_IP_LEN    16
#define MAX_NAME_LEN  32

/*Types de messages*/
typedef enum {
    TOKEN,      /* jeton qui circule dans l'anneau              */
    MSG,        /* message unicast (une machine → une autre)    */
    DIFFUSION,  /* broadcast à toutes les machines              */
    JOIN,       /* une machine rejoint l'anneau                 */
    JOIN_ACK,   /* réponse au JOIN avec infos du voisin droit    */
    LEAVE,      /* une machine quitte l'anneau                  */
    INFO,       /* demande d'infos réseau (fonction Récupérer)  */
    INFO_REP,   /* réponse à une demande INFO                   */
    FILE_MSG,   /* chunk de transfert de fichier                */
    ACK         /* accusé de réception (fiabilité fichier)      */
} MessageType;

/*Structure d'un message*/
typedef struct {
    MessageType type;

    char source_name[MAX_NAME_LEN];
    char source_ip[MAX_IP_LEN];
    int  source_port;

    char destination_name[MAX_NAME_LEN];

    /* Champs extra utilisés pour JOIN/LEAVE */
    char extra_ip[MAX_IP_LEN];    /* IP du voisin droit (pour LEAVE) */
    int  extra_port;              /* port du voisin droit (pour LEAVE) */

    int  taille;
    char data[MAX_DATA_SIZE];
} Message;

/* ─── Fonctions utilitaires ─── */

/* Sérialise un Message en buffer brut pour envoi sur socket */
void message_serialize(const Message *msg, char *buffer);

/* Désérialise un buffer reçu depuis socket en Message */
void message_deserialize(const char *buffer, Message *msg);

/* Affiche un message (debug) */
void message_print(const Message *msg);

#endif /* MESSAGE_H */