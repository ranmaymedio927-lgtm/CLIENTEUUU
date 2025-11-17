#include "ftp_client.h"
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/wait.h>

extern void errexit(const char *format, ...);
extern int connectsock(const char *host, const char *service, const char *transport);

// Conectar al servidor FTP
int ftp_connect(const char *host, const char *port) {
    int sockfd = connectTCP(host, port);
    char response[MAX_RESPONSE];
    if (ftp_read_response(sockfd, response, MAX_RESPONSE) != 220) {
        close(sockfd);
        errexit("No se recibió el mensaje de bienvenida 220");
    }
    printf("Conectado: %s", response);
    return sockfd;
}

// Leer respuesta del servidor
int ftp_read_response(int sockfd, char *buffer, int bufsize) {
    int n = read(sockfd, buffer, bufsize - 1);
    if (n <= 0) return -1;
    buffer[n] = '\0';
    int code = (buffer[0] - '0') * 100 + (buffer[1] - '0') * 10 + (buffer[2] - '0');
    return code;
}

// Enviar comando
void ftp_send_command(int sockfd, const char *cmd) {
    char buffer[MAX_COMMAND];
    snprintf(buffer, MAX_COMMAND, "%s\r\n", cmd);
    write(sockfd, buffer, strlen(buffer));
}

// Autenticación
int ftp_login(int sockfd, const char *user, const char *pass) {
    char cmd[MAX_COMMAND], response[MAX_RESPONSE];
    // USER
    snprintf(cmd, MAX_COMMAND, "USER %s", user);
    ftp_send_command(sockfd, cmd);
    int code = ftp_read_response(sockfd, response, MAX_RESPONSE);
    if (code != 331) return -1;
    // PASS
    snprintf(cmd, MAX_COMMAND, "PASS %s", pass);
    ftp_send_command(sockfd, cmd);
    code = ftp_read_response(sockfd, response, MAX_RESPONSE);
    if (code != 230) return -1;
    printf("Autenticación exitosa\n");
    return 0;
}

// Modo PASV
int ftp_pasv_connect(int sockfd, char *ip, int *port) {
    char response[MAX_RESPONSE];
    ftp_send_command(sockfd, "PASV");
    int code = ftp_read_response(sockfd, response, MAX_RESPONSE);
    if (code != 227) return -1;
    // Parsear respuesta (ej: 227 Entering Passive Mode (x,x,x,x,p1,p2))
    int h1, h2, h3, h4, p1, p2;
    if (sscanf(response, "%*d Entering Passive Mode (%d,%d,%d,%d,%d,%d)", &h1, &h2, &h3, &h4, &p1, &p2) != 6)
        return -1;
    snprintf(ip, 16, "%d.%d.%d.%d", h1, h2, h3, h4);
    *port = (p1 * 256) + p2;
    return connectTCP(ip, "0");
}

// Transferencia RETR (modo PASV)
void ftp_retr(int sockfd, const char *filename) {
    char cmd[MAX_COMMAND], response[MAX_RESPONSE];
    snprintf(cmd, MAX_COMMAND, "PASV");
    ftp_send_command(sockfd, cmd);
    char ip[16];
    int port, data_sock = ftp_pasv_connect(sockfd, ip, &port);
    if (data_sock < 0) {
        printf("PASV failed\n");
        exit(1);
    }
    snprintf(cmd, MAX_COMMAND, "RETR %s", filename);
    ftp_send_command(sockfd, cmd);
    int code = ftp_read_response(sockfd, response, MAX_RESPONSE);
    if (code != 150) {
        printf("RETR failed\n");
        exit(1);
    }
    FILE *fp = fopen(filename, "wb");
    if (!fp) {
        printf("Error al abrir archivo local\n");
        exit(1);
    }
    char buffer[MAX_RESPONSE];
    ssize_t bytes;
    while ((bytes = read(data_sock, buffer, MAX_RESPONSE)) > 0) {
        fwrite(buffer, 1, bytes, fp);
    }
    fclose(fp);
    close(data_sock);
    ftp_read_response(sockfd, response, MAX_RESPONSE);
    printf("Descarga completada: %s\n", filename);
    exit(0);
}

// Transferencia STOR (modo PORT)
void ftp_stor(int sockfd, const char *filename) {
    char cmd[MAX_COMMAND], response[MAX_RESPONSE];
    struct sockaddr_in addr;
    socklen_t len = sizeof(addr);
    getsockname(sockfd, (struct sockaddr *)&addr, &len);
    unsigned char *ip = (unsigned char *)&addr.sin_addr.s_addr;
    int data_server_sock = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in local_addr;
    memset(&local_addr, 0, sizeof(local_addr));
    local_addr.sin_family = AF_INET;
    local_addr.sin_addr.s_addr = INADDR_ANY;
    local_addr.sin_port = 0;
    if (bind(data_server_sock, (struct sockaddr *)&local_addr, sizeof(local_addr)) < 0) {
        perror("bind");
        exit(1);
    }
    if (listen(data_server_sock, 1) < 0) {
        perror("listen");
        exit(1);
    }
    int data_server_port = ntohs(local_addr.sin_port);
    int p1 = data_server_port / 256;
    int p2 = data_server_port % 256;
    snprintf(cmd, MAX_COMMAND, "PORT %d,%d,%d,%d,%d,%d", ip[0], ip[1], ip[2], ip[3], p1, p2);
    ftp_send_command(sockfd, cmd);
    ftp_read_response(sockfd, response, MAX_RESPONSE);
    snprintf(cmd, MAX_COMMAND, "STOR %s", filename);
    ftp_send_command(sockfd, cmd);
    ftp_read_response(sockfd, response, MAX_RESPONSE);
    struct sockaddr_in client_addr;
    int data_sock = accept(data_server_sock, (struct sockaddr *)&client_addr, &len);
    close(data_server_sock);
    if (data_sock < 0) {
        perror("accept");
        exit(1);
    }
    FILE *fp = fopen(filename, "rb");
    if (!fp) {
        perror("fopen");
        exit(1);
    }
    char buffer[MAX_RESPONSE];
    size_t bytes;
    while ((bytes = fread(buffer, 1, MAX_RESPONSE, fp)) > 0) {
        write(data_sock, buffer, bytes);
    }
    fclose(fp);
    close(data_sock);
    ftp_read_response(sockfd, response, MAX_RESPONSE);
    printf("Subida completada: %s\n", filename);
    exit(0);
}
