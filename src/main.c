#include "ftp_client.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

void sigchld_handler(int sig) {
    int status;
    while (waitpid(-1, &status, WNOHANG) > 0);
}

int main(int argc, char *argv[]) {
    if (argc != 3) {
        fprintf(stderr, "Uso: %s <servidor> <puerto>\n", argv[0]);
        exit(1);
    }

    struct sigaction sa;
    sa.sa_handler = sigchld_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART | SA_NOCLDSTOP;
    sigaction(SIGCHLD, &sa, NULL);

    int sockfd = ftp_connect(argv[1], argv[2]);

    char user[64], pass[64];
    printf("Nombre de usuario: ");
    fgets(user, sizeof(user), stdin);
    user[strcspn(user, "\n")] = 0;

    printf("Contraseña: ");
    fgets(pass, sizeof(pass), stdin);
    pass[strcspn(pass, "\n")] = 0;

    if (ftp_login(sockfd, user, pass) < 0) {
        fprintf(stderr, "Error de autenticación\n");
        close(sockfd);
        exit(1);
    }

    printf("\n=== Cliente FTP Concurrente ===\n");
    printf("Comandos: PWD | CWD <dir> | LIST | RETR <archivo> | STOR <archivo> | QUIT\n\n");

    char cmd[MAX_COMMAND];
    while (1) {
        printf("ftp> ");
        fflush(stdout);
        
        if (!fgets(cmd, MAX_COMMAND, stdin)) break;
        cmd[strcspn(cmd, "\n")] = 0;
        if (strlen(cmd) == 0) continue;

        // Separar comando de argumentos
        char *args = strchr(cmd, ' ');
        if (args) {
            *args = '\0';
            args++;
        } else {
            args = "";
        }

        // Convertir a mayúsculas para comparación
        for (int i = 0; cmd[i]; i++) cmd[i] = toupper(cmd[i]);

        if (strcmp(cmd, "QUIT") == 0) {
            ftp_send_command(sockfd, "QUIT");
            char response[MAX_RESPONSE];
            ftp_read_response(sockfd, response, MAX_RESPONSE);
            break;
        }
        else if (strcmp(cmd, "PWD") == 0) {
            char response[MAX_RESPONSE];
            ftp_send_command(sockfd, "PWD");
            ftp_read_response(sockfd, response, MAX_RESPONSE);
            printf("%s", response);
        }
        else if (strcmp(cmd, "CWD") == 0) {
            if (strlen(args) == 0) {
                printf("Uso: CWD <directorio>\n");
                continue;
            }
            char cmd_full[MAX_COMMAND];
            snprintf(cmd_full, MAX_COMMAND, "CWD %s", args);
            ftp_send_command(sockfd, cmd_full);
            char response[MAX_RESPONSE];
            ftp_read_response(sockfd, response, MAX_RESPONSE);
            printf("%s", response);
        }
        else if (strcmp(cmd, "LIST") == 0) {
            char response[MAX_RESPONSE];
            int data_sock = ftp_pasv_connect(sockfd);
            if (data_sock < 0) {
                printf("Error al conectar puerto de datos\n");
                continue;
            }
            ftp_send_command(sockfd, "LIST");
            int code = ftp_read_response(sockfd, response, MAX_RESPONSE);
            printf("%s", response);
            
            if (code == 150 || code == 125) {
                char buffer[4096];
                ssize_t bytes;
                while ((bytes = read(data_sock, buffer, sizeof(buffer) - 1)) > 0) {
                    buffer[bytes] = '\0';
                    printf("%s", buffer);
                }
                close(data_sock);
                ftp_read_response(sockfd, response, MAX_RESPONSE);
                printf("%s", response);
            } else {
                close(data_sock);
            }
        }
        else if (strcmp(cmd, "RETR") == 0) {
            if (strlen(args) == 0) {
                printf("Uso: RETR <archivo>\n");
                continue;
            }
            pid_t pid = fork();
            if (pid == 0) {
                ftp_retr(sockfd, args);
                exit(0);
            } else if (pid > 0) {
                printf("[Proceso hijo %d] Descargando %s\n", pid, args);
            } else {
                perror("fork");
            }
        }
        else if (strcmp(cmd, "STOR") == 0) {
            if (strlen(args) == 0) {
                printf("Uso: STOR <archivo>\n");
                continue;
            }
            // Verificar que el archivo existe localmente
            FILE *test_fp = fopen(args, "rb");
            if (!test_fp) {
                printf("Error: Archivo local '%s' no encontrado\n", args);
                continue;
            }
            fclose(test_fp);
            
            pid_t pid = fork();
            if (pid == 0) {
                ftp_stor(sockfd, args);
                exit(0);
            } else if (pid > 0) {
                printf("[Proceso hijo %d] Subiendo %s\n", pid, args);
            } else {
                perror("fork");
            }
        }
        else {
            printf("Comando no reconocido: '%s'\n", cmd);
        }
    }

    close(sockfd);
    printf("Bye\n");
    return 0;
}
