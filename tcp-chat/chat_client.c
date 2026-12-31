#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/socket.h>

#define PORT 1320
#define BUFFER_SIZE 1024

int main(void) {
    int sock_fd;
    struct sockaddr_in server_address;
    char buffer[BUFFER_SIZE];

    sock_fd = socket(AF_INET, SOCK_STREAM, 0);

    server_address.sin_family = AF_INET;
    server_address.sin_port = htons(PORT);

    inet_pton(AF_INET, "127.0.0.1",
              &server_address.sin_addr);

    connect(sock_fd,
            (struct sockaddr *)&server_address,
            sizeof(server_address));

    while (1) {
        int n = read(sock_fd, buffer, BUFFER_SIZE - 1);

        if (n <= 0) {
            break;
        }

        buffer[n] = '\0';
        printf("Server: %s", buffer);

        if (strncmp(buffer, "EXIT", 4) == 0) {
            break;
        }

        printf("Client: ");
        fgets(buffer, BUFFER_SIZE, stdin);

        write(sock_fd, buffer, strlen(buffer));

        if (strncmp(buffer, "EXIT", 4) == 0) {
            break;
        }
    }

    close(sock_fd);

    return 0;
}
