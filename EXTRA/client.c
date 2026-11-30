#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <time.h>
#include "protocol.h"

int msqid;
long my_id = 0;
char my_name[NAME_LEN] = {0};
volatile int is_logged_in = 0;

// Переменные для синхронизации запроса ID собеседника у Арбитра
pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t cond = PTHREAD_COND_INITIALIZER;
long resolved_target_id = -2; // NOTE: -2: ожидание, -1: не найден, >0: найден

// Поток 1: Отправка heartbeat-сообщений каждые 10 секунд
void* heartbeat_thread(void* arg) {
    struct msg_packet ping_pkt;
    memset(&ping_pkt, 0, sizeof(ping_pkt));
    ping_pkt.mtype = ARBITER_MTYPE;
    ping_pkt.cmd = CMD_PING;

    while (1) {
        sleep(10);
        if (is_logged_in && my_id > 0) {
            ping_pkt.sender_id = my_id;
            msgsnd(msqid, &ping_pkt, MSG_PAYLOAD_SIZE, 0);
        }
    }
    return NULL;
}

// Поток 2: Приём сообщений, адресованных текущему клиенту
void* receiver_thread(void* arg) {
    struct msg_packet rcv_pkt;
    while (1) {
        if (!is_logged_in || my_id <= 0) {
            usleep(100000);
            continue;
        }

        if (msgrcv(msqid, &rcv_pkt, MSG_PAYLOAD_SIZE, my_id, 0) != -1) {
            if (rcv_pkt.cmd == CMD_CHAT_MSG) {
                printf("\n[%s]: %s\n> ", rcv_pkt.sender_name, rcv_pkt.text);
                fflush(stdout);
            } else if (rcv_pkt.cmd == CMD_ID_RES) {
                pthread_mutex_lock(&lock);
                resolved_target_id = rcv_pkt.sender_id;
                pthread_cond_signal(&cond);
                pthread_mutex_unlock(&lock);
            }
        }
    }
    return NULL;
}

// Функция регистрации
void do_register(const char* name) {
    if (is_logged_in) {
        printf("You are already logged in as '%s'. Type '##' to logout first.\n", my_name);
        return;
    }

    struct msg_packet req, res;
    memset(&req, 0, sizeof(req));
    req.mtype = ARBITER_MTYPE;
    req.cmd = CMD_REGISTER;
    req.temp_reply_id = (long)getpid() + 100000;
    strncpy(req.sender_name, name, NAME_LEN - 1);

    if (msgsnd(msqid, &req, MSG_PAYLOAD_SIZE, 0) == -1) {
        perror("msgsnd register");
        return;
    }

    // Ждем ответ на временный ID
    if (msgrcv(msqid, &res, MSG_PAYLOAD_SIZE, req.temp_reply_id, 0) != -1) {
        if (res.cmd == CMD_REG_OK) {
            my_id = res.sender_id;
            strncpy(my_name, name, NAME_LEN - 1);
            is_logged_in = 1;
            printf("Registered successfully! Your ID is %ld.\n", my_id);
        } else {
            printf("Registration failed: %s\n", res.text);
        }
    }
}

// Функция выхода
void do_logout() {
    if (!is_logged_in) {
        printf("You are not logged in.\n");
        return;
    }

    struct msg_packet req;
    memset(&req, 0, sizeof(req));
    req.mtype = ARBITER_MTYPE;
    req.cmd = CMD_LOGOUT;
    req.sender_id = my_id;
    msgsnd(msqid, &req, MSG_PAYLOAD_SIZE, 0);

    is_logged_in = 0;
    my_id = 0;
    memset(my_name, 0, NAME_LEN);
    printf("Logged out. Type #<Name> to login again.\n");
}

// Функция отправки сообщения
void send_message(const char* target, const char* text) {
    if (!is_logged_in) {
        printf("Please login first using #<Name>\n");
        return;
    }

    // 1. Запрашиваем у арбитра ID получателя
    pthread_mutex_lock(&lock);
    resolved_target_id = -2;
    pthread_mutex_unlock(&lock);

    struct msg_packet req;
    memset(&req, 0, sizeof(req));
    req.mtype = ARBITER_MTYPE;
    req.cmd = CMD_GET_ID;
    req.sender_id = my_id;
    strncpy(req.target_name, target, NAME_LEN - 1);
    msgsnd(msqid, &req, MSG_PAYLOAD_SIZE, 0);

    pthread_mutex_lock(&lock);
    while (resolved_target_id == -2) {
        pthread_cond_wait(&cond, &lock);
    }
    long target_id = resolved_target_id;
    pthread_mutex_unlock(&lock);

    if (target_id <= 0) {
        printf("User '%s' not found or offline.\n", target);
        return;
    }

    // 2. Отправляем сообщение напрямую на полученный ID
    struct msg_packet chat_pkt;
    memset(&chat_pkt, 0, sizeof(chat_pkt));
    chat_pkt.mtype = target_id;
    chat_pkt.cmd = CMD_CHAT_MSG;
    chat_pkt.sender_id = my_id;
    strncpy(chat_pkt.sender_name, my_name, NAME_LEN - 1);
    strncpy(chat_pkt.text, text, TEXT_LEN - 1);

    if (msgsnd(msqid, &chat_pkt, MSG_PAYLOAD_SIZE, 0) == -1) {
        perror("msgsnd chat");
    }
}

int main() {
    key_t key = ftok(FTOK_FILE, FTOK_ID);
    if (key == -1) {
        perror("ftok");
        exit(1);
    }

    msqid = msgget(key, 0666);
    if (msqid == -1) {
        perror("msgget (Is Arbiter running?)");
        exit(1);
    }

    pthread_t tid_hb, tid_rcv;
    pthread_create(&tid_hb, NULL, heartbeat_thread, NULL);
    pthread_create(&tid_rcv, NULL, receiver_thread, NULL);

    printf("=== Chat Client ===\n");
    printf("Commands:\n  #<Name>           - Register\n  <Name>#<Message>  - Send message\n  ##                - Logout\n\n");

    char input[TEXT_LEN + NAME_LEN + 5];
    while (1) {
        printf("> ");
        fflush(stdout);
        if (fgets(input, sizeof(input), stdin) == NULL) break;

        input[strcspn(input, "\n")] = 0;
        if (strlen(input) == 0) continue;

        if (strcmp(input, "##") == 0) {
            do_logout();
        } else if (input[0] == '#') {
            if (strlen(input) > 1) {
                do_register(input + 1);
            } else {
                printf("Invalid name.\n");
            }
        } else {
            char* sep = strchr(input, '#');
            if (sep != NULL) {
                *sep = '\0';
                char* target = input;
                char* msg = sep + 1;
                send_message(target, msg);
            } else {
                printf("Unknown format. Use #<Name>, <Name>#<Message>, or ##\n");
            }
        }
    }

    if (is_logged_in) do_logout();
    return 0;
}