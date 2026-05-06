#include <stdio.h>
#include <string.h>
#include "message.h"

void message_serialize(const Message *msg, char *buffer) {
    memcpy(buffer, msg, sizeof(Message));
}

void message_deserialize(const char *buffer, Message *msg) {
    memcpy(msg, buffer, sizeof(Message));
}

void message_print(const Message *msg) {
    const char *types[] = {
        "TOKEN", "MSG", "DIFFUSION", "JOIN", "JOIN_ACK", "LEAVE",
        "INFO", "INFO_REP", "FILE_MSG", "ACK"
    };
    printf("[%s] %s → %s | taille=%d\n",
        types[msg->type],
        msg->source_name,
        msg->destination_name,
        msg->taille);
}