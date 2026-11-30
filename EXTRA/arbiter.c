#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <errno.h>
#include <signal.h>
#include "protocol.h"

struct ClientInfo {
    int active;
    long id;
    char name[NAME_LEN];
    time_t last_seen;
};

struct ClientInfo clients[MAX_CLIENTS];
int msqid;
long next_client_id = 100; // NOTE Клиентские ID начинаются со 100

// Очистка очереди от непрочитанных сообщений, адресованных конкретному ID
void flush_client_queue(long client_id) {
    struct msg_packet dummy;
    while (msgrcv(msqid, &dummy, MSG_PAYLOAD_SIZE, client_id, IPC_NOWAIT) != -1) {
        // NOTE: Просто вычитываем и отбрасываем старые сообщения
    }
}

// Удаление клиента и очистка его очереди
void remove_client(int index, const char *reason) {
    if (!clients[index].active) return;
    printf("[Arbiter] Client '%s' (ID: %ld) removed. Reason: %s\n",
           clients[index].name, clients[index].id, reason);
    flush_client_queue(clients[index].id);
    clients[index].active = 0;
}

// Проверка таймаутов
void check_timeouts() {
    time_t now = time(NULL);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].active && (now - clients[i].last_seen > TIMEOUT_SEC)) {
            remove_client(i, "Heartbeat timeout");
        }
    }
}

// Корректное завершение работы Арбитра по Ctrl+C
void handle_sigint(int sig) {
    printf("\n[Arbiter] Shutting down and removing message queue...\n");
    msgctl(msqid, IPC_RMID, NULL);
    exit(0);
}

int main() {
    signal(SIGINT, handle_sigint);
    memset(clients, 0, sizeof(clients));

    key_t key = ftok(FTOK_FILE, FTOK_ID);
    if (key == -1) {
        perror("ftok (make sure protocol.h exists)");
        exit(1);
    }

    msqid = msgget(key, 0666 | IPC_CREAT);
    if (msqid == -1) {
        perror("msgget");
        exit(1);
    }

    printf("[Arbiter] Started. Listening on mtype = %d...\n", ARBITER_MTYPE);

    struct msg_packet pkt, reply;
    while (1) {
        // NOTE: Неблокирующее чтение (IPC_NOWAIT), чтобы успевать проверять таймауты
        ssize_t res = msgrcv(msqid, &pkt, MSG_PAYLOAD_SIZE, ARBITER_MTYPE, IPC_NOWAIT);
        
        if (res == -1) {
            if (errno == ENOMSG) {
                check_timeouts();
                usleep(100000);
                continue;
            } else {
                perror("msgrcv");
                break;
            }
        }

        memset(&reply, 0, sizeof(reply));

        switch (pkt.cmd) {
            case CMD_REGISTER: {
                int slot = -1;
                int name_taken = 0;
                for (int i = 0; i < MAX_CLIENTS; i++) {
                    if (clients[i].active) {
                        if (strcmp(clients[i].name, pkt.sender_name) == 0) {
                            name_taken = 1;
                            break;
                        }
                    } else if (slot == -1) {
                        slot = i;
                    }
                }

                reply.mtype = pkt.temp_reply_id;
                if (name_taken) {
                    reply.cmd = CMD_REG_ERR;
                    strcpy(reply.text, "Name is already taken.");
                } else if (slot == -1) {
                    reply.cmd = CMD_REG_ERR;
                    strcpy(reply.text, "Server is full.");
                } else {
                    clients[slot].active = 1;
                    clients[slot].id = next_client_id++;
                    strncpy(clients[slot].name, pkt.sender_name, NAME_LEN - 1);
                    clients[slot].last_seen = time(NULL);

                    reply.cmd = CMD_REG_OK;
                    reply.sender_id = clients[slot].id;
                    printf("[Arbiter] Registered '%s' with ID %ld\n", clients[slot].name, clients[slot].id);
                }
                msgsnd(msqid, &reply, MSG_PAYLOAD_SIZE, 0);
                break;
            }

            case CMD_PING: {
                for (int i = 0; i < MAX_CLIENTS; i++) {
                    if (clients[i].active && clients[i].id == pkt.sender_id) {
                        clients[i].last_seen = time(NULL);
                        break;
                    }
                }
                break;
            }

            case CMD_GET_ID: {
                long found_id = -1;
                for (int i = 0; i < MAX_CLIENTS; i++) {
                    if (clients[i].active && strcmp(clients[i].name, pkt.target_name) == 0) {
                        found_id = clients[i].id;
                        break;
                    }
                }
                reply.mtype = pkt.sender_id;
                reply.cmd = CMD_ID_RES;
                reply.sender_id = found_id;
                strncpy(reply.target_name, pkt.target_name, NAME_LEN - 1);
                msgsnd(msqid, &reply, MSG_PAYLOAD_SIZE, 0);
                break;
            }

            case CMD_LOGOUT: {
                for (int i = 0; i < MAX_CLIENTS; i++) {
                    if (clients[i].active && clients[i].id == pkt.sender_id) {
                        remove_client(i, "Client logged out (##)");
                        break;
                    }
                }
                break;
            }
        }
        check_timeouts();
    }

    return 0;
}