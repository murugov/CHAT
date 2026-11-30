#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <sys/types.h>
#include <sys/ipc.h>
#include <sys/msg.h>

#define FTOK_FILE "protocol.h"
#define FTOK_ID 42

#define ARBITER_MTYPE 1
#define MAX_CLIENTS 50
#define NAME_LEN 32
#define TEXT_LEN 256
#define TIMEOUT_SEC 15 // NOTE Удаляем клиента, если не было пинга 15 сек

// Типы команд
enum Command {
    CMD_REGISTER = 1,   // Клиент -> Арбитр: регистрация нового имени
    CMD_REG_OK,         // Арбитр -> Клиент: успешная регистрация, выдача ID
    CMD_REG_ERR,        // Арбитр -> Клиент: имя занято или нет мест
    CMD_PING,           // Клиент -> Арбитр: подтверждение активности (раз в 10 сек)
    CMD_GET_ID,         // Клиент -> Арбитр: запрос ID по имени собеседника
    CMD_ID_RES,         // Арбитр -> Клиент: ответ с ID собеседника (или -1)
    CMD_LOGOUT,         // Клиент -> Арбитр: выход из учетной записи (##)
    CMD_CHAT_MSG        // Клиент -> Клиент: обычное текстовое сообщение
};

struct msg_packet {
    long mtype;                 // Адрес назначения в очереди (1 - Арбитр, >=100 - Клиенты)
    int cmd;                    // Код команды из enum Command
    long sender_id;             // ID отправителя (для обратного ответа)
    long temp_reply_id;         // Временный случайный ID для получения ответа при регистрации
    char sender_name[NAME_LEN]; // Имя отправителя
    char target_name[NAME_LEN]; // Имя получателя (для поиска ID)
    char text[TEXT_LEN];        // Текст сообщения
};

#define MSG_PAYLOAD_SIZE (sizeof(struct msg_packet) - sizeof(long))

#endif
