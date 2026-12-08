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

#define BUFFER_SIZE 1024
#define LINE_SIZE 4096

typedef struct {
    SOCKET socket;
    volatile LONG connected;
} ReceiverContext;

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

static DWORD WINAPI receiveMessages(LPVOID parameter)
{
    ReceiverContext *context = (ReceiverContext *)parameter;
    char buffer[BUFFER_SIZE];
    char line[LINE_SIZE];
    size_t lineLength = 0;

    while (InterlockedCompareExchange(&context->connected, 1, 1)) {
        int received = recv(context->socket, buffer, sizeof buffer, 0);
        if (received == 0) {
            puts("\nO servidor encerrou a conexao.");
            break;
        }
        if (received == SOCKET_ERROR) {
            if (InterlockedCompareExchange(&context->connected, 1, 1)) {
                printf("\nErro ao receber dados do servidor: %d\n",
                       WSAGetLastError());
            }
            break;
        }

        for (int i = 0; i < received; i++) {
            if (buffer[i] == '\n') {
                if (lineLength > 0 && line[lineLength - 1] == '\r') {
                    lineLength--;
                }
                line[lineLength] = '\0';
                printf("\r[servidor] %s\n> ", line);
                fflush(stdout);
                lineLength = 0;
            } else if (lineLength < sizeof line - 1) {
                line[lineLength++] = buffer[i];
            } else {
                fputs("\nMensagem do servidor excedeu o limite da linha.\n",
                      stderr);
                InterlockedExchange(&context->connected, 0);
                shutdown(context->socket, SD_BOTH);
                return 0;
            }
        }
    }

    if (lineLength > 0) {
        line[lineLength] = '\0';
        printf("\r[servidor] %s\n", line);
        fflush(stdout);
    }

    InterlockedExchange(&context->connected, 0);
    return 0;
}

static SOCKET connectToServer(const char *host, const char *port)
{
    struct addrinfo hints;
    struct addrinfo *addresses = NULL;
    struct addrinfo *address;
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

    for (address = addresses; address != NULL; address = address->ai_next) {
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

    ReceiverContext context;
    context.socket = socket;
    context.connected = 1;

    HANDLE receiverThread = CreateThread(
        NULL, 0, receiveMessages, &context, 0, NULL);
    if (receiverThread == NULL) {
        fprintf(stderr, "Nao foi possivel iniciar a recepcao de mensagens.\n");
        shutdown(socket, SD_BOTH);
        closesocket(socket);
        WSACleanup();
        return EXIT_FAILURE;
    }

    printf("Conectado a %s:%s. Digite mensagens para enviar.\n",
           argv[1], argv[2]);
    puts("Encerre a entrada com Ctrl+Z e Enter.");

    char input[LINE_SIZE];
    while (InterlockedCompareExchange(&context.connected, 1, 1)) {
        fputs("> ", stdout);
        fflush(stdout);

        if (fgets(input, sizeof input, stdin) == NULL) {
            break;
        }

        size_t length = strlen(input);
        if (length == 0) {
            continue;
        }

        if (input[length - 1] != '\n') {
            if (!feof(stdin)) {
                int character;
                do {
                    character = getchar();
                } while (character != '\n' && character != EOF);
                puts("Entrada muito longa; mensagem descartada.");
                continue;
            }
            if (length == sizeof input - 1) {
                fputs("Entrada muito longa; mensagem descartada.\n", stderr);
                break;
            }
            input[length++] = '\n';
        }

        if (!InterlockedCompareExchange(&context.connected, 1, 1)) {
            break;
        }
        if (!sendAll(socket, input, length)) {
            fprintf(stderr, "Erro ao enviar dados: %d\n", WSAGetLastError());
            break;
        }
    }

    InterlockedExchange(&context.connected, 0);
    shutdown(socket, SD_BOTH);
    WaitForSingleObject(receiverThread, INFINITE);
    CloseHandle(receiverThread);
    closesocket(socket);
    WSACleanup();
    return EXIT_SUCCESS;
}
