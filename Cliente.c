#define WIN32_LEAN_AND_MEAN

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _MSC_VER
#pragma comment(lib, "Ws2_32.lib")
#endif

#define LINE_SIZE 1024

typedef struct {
    char data[LINE_SIZE];
    size_t start;
    size_t end;
} LineReader;

static int sendAll(SOCKET socket, const char *data, size_t length)
{
    size_t sentTotal = 0;
    while (sentTotal < length) {
        int sent = send(socket, data + sentTotal,
                        (int)(length - sentTotal), 0);
        if (sent == SOCKET_ERROR || sent == 0) {
            return 0;
        }
        sentTotal += (size_t)sent;
    }
    return 1;
}

static int sendLine(SOCKET socket, const char *line)
{
    size_t length = strlen(line);
    return length < LINE_SIZE - 1 &&
           sendAll(socket, line, length) &&
           sendAll(socket, "\n", 1);
}

static int receiveLine(LineReader *reader, SOCKET socket,
                       char *line, size_t capacity)
{
    for (;;) {
        for (size_t i = reader->start; i < reader->end; i++) {
            if (reader->data[i] == '\n') {
                size_t length = i - reader->start;
                if (length > 0 && reader->data[i - 1] == '\r') {
                    length--;
                }
                if (length >= capacity) {
                    return -1;
                }
                memcpy(line, reader->data + reader->start, length);
                line[length] = '\0';
                reader->start = i + 1;
                return 1;
            }
        }

        if (reader->start > 0) {
            size_t remaining = reader->end - reader->start;
            memmove(reader->data, reader->data + reader->start, remaining);
            reader->start = 0;
            reader->end = remaining;
        }
        if (reader->end == sizeof reader->data) {
            return -1;
        }

        int received = recv(socket, reader->data + reader->end,
                            (int)(sizeof reader->data - reader->end), 0);
        if (received <= 0) {
            return 0;
        }
        reader->end += (size_t)received;
    }
}

static SOCKET connectToServer(const char *host, const char *port)
{
    struct addrinfo hints;
    struct addrinfo *addresses = NULL;
    SOCKET connectedSocket = INVALID_SOCKET;

    ZeroMemory(&hints, sizeof hints);
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;

    int result = getaddrinfo(host, port, &hints, &addresses);
    if (result != 0) {
        fprintf(stderr, "Nao foi possivel resolver o servidor: %d\n", result);
        return INVALID_SOCKET;
    }

    for (struct addrinfo *address = addresses;
         address != NULL;
         address = address->ai_next) {
        SOCKET candidate = socket(address->ai_family,
                                  address->ai_socktype,
                                  address->ai_protocol);
        if (candidate == INVALID_SOCKET) {
            continue;
        }
        if (connect(candidate, address->ai_addr,
                    (int)address->ai_addrlen) == 0) {
            connectedSocket = candidate;
            break;
        }
        closesocket(candidate);
    }

    freeaddrinfo(addresses);
    return connectedSocket;
}

static int readChoice(const char *prompt, int minimum, int maximum)
{
    char input[64];
    for (;;) {
        fputs(prompt, stdout);
        fflush(stdout);
        if (fgets(input, sizeof input, stdin) == NULL) {
            return 0;
        }
        char *end;
        long value = strtol(input, &end, 10);
        while (*end == ' ' || *end == '\t' || *end == '\r' || *end == '\n') {
            end++;
        }
        if (end != input && *end == '\0' &&
            value >= minimum && value <= maximum) {
            return (int)value;
        }
        puts("Opcao invalida.");
    }
}

static int sendCardCommand(SOCKET socket, const char *action)
{
    char command[64];
    int position = readChoice("Posicao da carta (1 a 3): ", 1, 3);
    if (position == 0) {
        return 0;
    }
    snprintf(command, sizeof command, "%s %d", action, position);
    return sendLine(socket, command);
}

static int handleInput(SOCKET socket, const char *prompt)
{
    if (strcmp(prompt, "INPUT|ELEVEN") == 0) {
        puts("\nSua equipe esta com mao de onze:");
        puts("1: Aceitar jogar.");
        puts("2: Recusar (o adversario vence a partida).");
        int choice = readChoice("Escolha: ", 1, 2);
        if (choice == 0) {
            return 0;
        }
        return sendLine(socket, choice == 1
            ? "ACEITAR_MAO_ONZE" : "RECUSAR_MAO_ONZE");
    }

    int canRaise;
    char extra;
    if (sscanf(prompt, "INPUT|PENDING|%d%c", &canRaise, &extra) == 1 &&
        (canRaise == 0 || canRaise == 1)) {
        puts("\nO adversario pediu truco:");
        puts("1: Aceitar.");
        puts("2: Correr.");
        if (canRaise) {
            puts("3: Aumentar.");
        }
        int choice = readChoice("Escolha: ", 1, canRaise ? 3 : 2);
        if (choice == 0) {
            return 0;
        }
        if (choice == 1) {
            return sendLine(socket, "ACEITAR");
        }
        if (choice == 2) {
            return sendLine(socket, "CORRER");
        }
        return sendLine(socket, "AUMENTAR");
    }

    int canTruco;
    int canHide;
    if (sscanf(prompt, "INPUT|NORMAL|%d|%d%c",
               &canTruco, &canHide, &extra) == 2 &&
        (canTruco == 0 || canTruco == 1) &&
        (canHide == 0 || canHide == 1)) {
        puts("\nSua vez:");
        int nextOption = 2;
        int trucoOption = 0;
        int hideOption = 0;
        puts("1: Jogar uma carta.");
        if (canTruco) {
            trucoOption = nextOption;
            printf("%d: Pedir truco.\n", nextOption++);
        }
        if (canHide) {
            hideOption = nextOption;
            printf("%d: Esconder uma carta.\n", nextOption++);
        }

        int maximum = nextOption - 1;
        int choice = readChoice("Escolha: ", 1, maximum);
        if (choice == 0) {
            return 0;
        }
        if (choice == 1) {
            return sendCardCommand(socket, "JOGAR");
        }
        if (choice == trucoOption && trucoOption != 0) {
            return sendLine(socket, "TRUCO");
        }
        if (choice == hideOption && hideOption != 0) {
            return sendCardCommand(socket, "ESCONDER");
        }
    }

    fputs("\nO servidor enviou um pedido de entrada invalido.\n", stderr);
    return 0;
}

int main(int argc, char *argv[])
{
    if (argc != 3) {
        fprintf(stderr, "Uso: %s <ip-ou-host-do-servidor> <porta>\n",
                argv[0]);
        return EXIT_FAILURE;
    }

    WSADATA winsockData;
    int startupResult = WSAStartup(MAKEWORD(2, 2), &winsockData);
    if (startupResult != 0) {
        fprintf(stderr, "WSAStartup falhou: %d\n", startupResult);
        return EXIT_FAILURE;
    }

    SOCKET socket = connectToServer(argv[1], argv[2]);
    if (socket == INVALID_SOCKET) {
        fprintf(stderr, "Nao foi possivel conectar ao servidor (Winsock %d).\n",
                WSAGetLastError());
        WSACleanup();
        return EXIT_FAILURE;
    }

    printf("Conectado ao servidor %s:%s. Aguardando a partida...\n",
           argv[1], argv[2]);
    LineReader reader = {0};
    char line[LINE_SIZE];
    for (;;) {
        int result = receiveLine(&reader, socket, line, sizeof line);
        if (result == 0) {
            puts("\nConexao encerrada pelo servidor.");
            break;
        }
        if (result < 0) {
            fputs("\nMensagem do servidor excedeu o limite.\n", stderr);
            break;
        }

        if (strncmp(line, "INPUT|", 6) == 0) {
            if (!handleInput(socket, line)) {
                shutdown(socket, SD_BOTH);
                break;
            }
        } else {
            puts(line);
        }
    }

    shutdown(socket, SD_BOTH);
    closesocket(socket);
    WSACleanup();
    return EXIT_SUCCESS;
}
