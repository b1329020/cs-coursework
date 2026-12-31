#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/socket.h>

#define PORT 1320
#define BUFFER_SIZE 1024

int main(void) {
    int server_fd, client_fd;
    struct sockaddr_in address;
    char buffer[BUFFER_SIZE];

    server_fd = socket(AF_INET, SOCK_STREAM, 0);

    address.sin_family = AF_INET;
    address.sin_addr.s_addr = INADDR_ANY;
    address.sin_port = htons(PORT);

    bind(server_fd, (struct sockaddr *)&address, sizeof(address));
    listen(server_fd, 1);

    printf("Server waiting on port %d...\n", PORT);

    client_fd = accept(server_fd, NULL, NULL);

    while (1) {
        printf("Server: ");
        fgets(buffer, BUFFER_SIZE, stdin);

        write(client_fd, buffer, strlen(buffer));

        if (strncmp(buffer, "EXIT", 4) == 0) {
            break;
        }

        int n = read(client_fd, buffer, BUFFER_SIZE - 1);

        if (n <= 0) {
            break;
        }

        buffer[n] = '\0';
        printf("Client: %s", buffer);

        if (strncmp(buffer, "EXIT", 4) == 0) {
            break;
        }
    }

    close(client_fd);
    close(server_fd);

    return 0;
}
