#include <sys/types.h>
#include <sys/ipc.h>
#include <sys/msg.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <signal.h>

#define MESSAGE_LENGTH 255

struct mymsgbuf {
    long mtype;
    char mtext[MESSAGE_LENGTH];
};

int main(int argc, char* argv[]) {
    // Проверка передачи двух параметров
    if (argc < 3) {
        printf("Usage: %s <my_id> <target_id>\n", argv[0]);
        exit(1);
    }

    long my_id = atol(argv[1]);
    long target_id = atol(argv[2]);

    if (my_id <= 0 || target_id <= 0) {
        printf("IDs must be positive integers.\n");
        exit(1);
    }

    int msqid;
    // Проверка, что файл 2_Q.c существует в текущей директории
    char pathname[] = "2_Q.c"; 
    key_t key = ftok(pathname, 0);
    
    if (key < 0) {
        perror("ftok");
        exit(1);
    }

    if ((msqid = msgget(key, 0666 | IPC_CREAT)) < 0) {
        perror("msgget");
        exit(1);
    }

    pid_t pid = fork();

    if (pid < 0) {
        perror("fork");
        exit(1);
    } else if (pid == 0) {
        // Дочерний процесс: чтение сообщений, адресованных my_id
        struct mymsgbuf rcvbuf;
        while (1) {
            // 4-й параметр (my_id) заставляет msgrcv читать только сообщения с mtype == my_id
            if (msgrcv(msqid, &rcvbuf, MESSAGE_LENGTH, my_id, 0) < 0) {
                perror("msgrcv");
                exit(1);
            }
            printf("\n[Received]: %s", rcvbuf.mtext);
            fflush(stdout);
        }
    } else {
        // Родительский процесс: чтение с клавиатуры и отправка на target_id
        struct mymsgbuf sndbuf;
        sndbuf.mtype = target_id;

        printf("Chat started (My ID: %ld, Target ID: %ld). Type message:\n", my_id, target_id);
        while (fgets(sndbuf.mtext, MESSAGE_LENGTH, stdin) != NULL) {
            int len = strlen(sndbuf.mtext) + 1;
            if (msgsnd(msqid, &sndbuf, len, 0) < 0) {
                perror("msgsnd");
                kill(pid, SIGTERM);
                exit(1);
            }
        }
        // При нажатии Ctrl+D завершаем дочерний процесс
        kill(pid, SIGTERM);
    }

    return 0;
}