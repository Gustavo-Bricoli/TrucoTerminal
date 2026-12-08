#define WIN32_LEAN_AND_MEAN

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <process.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _MSC_VER
#pragma comment(lib, "Ws2_32.lib")
#endif

#define MAX_CLIENTS 6
#define BUFFER_SIZE 1024
#define LINE_SIZE 4096

typedef struct ClientInfo ClientInfo;

struct ClientInfo {
    SOCKET socket;
    LONG id;
    ClientInfo *next;
};

static ClientInfo *clients = NULL;
static size_t clientCount = 0;
static CRITICAL_SECTION clientsLock;
static CRITICAL_SECTION outputLock;
static volatile LONG nextClientId = 0;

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

static int sendLine(SOCKET socket, const char *text)
{
    size_t length = strlen(text);
    if (length >= LINE_SIZE - 1) {
        return 0;
    }

    char framedLine[LINE_SIZE];
    memcpy(framedLine, text, length);
    framedLine[length] = '\n';
    return sendAll(socket, framedLine, length + 1);
}

static void logMessage(const char *message)
{
    EnterCriticalSection(&outputLock);
    puts(message);
    LeaveCriticalSection(&outputLock);
}

static void broadcastLine(const char *line, size_t length)
{
    EnterCriticalSection(&clientsLock);
    for (ClientInfo *client = clients; client != NULL; client = client->next) {
        if (!sendAll(client->socket, line, length)) {
            shutdown(client->socket, SD_BOTH);
        }
    }
    LeaveCriticalSection(&clientsLock);
}

static void removeClient(ClientInfo *client)
{
    int wasConnected = 0;

    EnterCriticalSection(&clientsLock);
    ClientInfo **current = &clients;
    while (*current != NULL) {
        if (*current == client) {
            *current = client->next;
            clientCount--;
            wasConnected = 1;
            break;
        }
        current = &(*current)->next;
    }
    LeaveCriticalSection(&clientsLock);

    if (!wasConnected) {
        return;
    }

    shutdown(client->socket, SD_BOTH);
    closesocket(client->socket);

    char log[128];
    snprintf(log, sizeof log, "Jogador %ld desconectou.", client->id);
    logMessage(log);

    char message[128];
    snprintf(message, sizeof message, "Jogador %ld saiu da sala.", client->id);
    size_t length = strlen(message);
    message[length++] = '\n';
    broadcastLine(message, length);
    free(client);
}

static int broadcastPlayerMessage(ClientInfo *client,
                                  const char *line,
                                  size_t lineLength)
{
    char message[LINE_SIZE];
    int prefixLength = snprintf(message, sizeof message,
                                "[Jogador %ld] ", client->id);
    if (prefixLength < 0 ||
        (size_t)prefixLength + lineLength + 1 > sizeof message) {
        sendLine(client->socket, "ERRO: mensagem muito longa.");
        return 1;
    }

    memcpy(message + prefixLength, line, lineLength);
    message[prefixLength + lineLength] = '\n';
    broadcastLine(message, (size_t)prefixLength + lineLength + 1);
    return 1;
}

static unsigned __stdcall handleClient(void *parameter)
{
    ClientInfo *client = (ClientInfo *)parameter;
    char buffer[BUFFER_SIZE];
    char line[LINE_SIZE];
    size_t lineLength = 0;

    for (;;) {
        int received = recv(client->socket, buffer, sizeof buffer, 0);
        if (received == 0) {
            break;
        }
        if (received == SOCKET_ERROR) {
            break;
        }

        for (int i = 0; i < received; i++) {
            if (buffer[i] == '\0') {
                sendLine(client->socket, "ERRO: mensagens devem ser texto.");
                removeClient(client);
                return 0;
            }

            if (buffer[i] == '\n') {
                if (lineLength > 0 && line[lineLength - 1] == '\r') {
                    lineLength--;
                }
                broadcastPlayerMessage(client, line, lineLength);
                lineLength = 0;
            } else if (lineLength < sizeof line - 1) {
                line[lineLength++] = buffer[i];
            } else {
                sendLine(client->socket, "ERRO: mensagem excedeu o limite.");
                removeClient(client);
                return 0;
            }
        }
    }

    removeClient(client);
    return 0;
}

static SOCKET createListener(const char *port)
{
    struct addrinfo hints;
    struct addrinfo *addresses = NULL;
    struct addrinfo *address;
    SOCKET listener = INVALID_SOCKET;

    ZeroMemory(&hints, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    hints.ai_flags = AI_PASSIVE;

    int result = getaddrinfo(NULL, port, &hints, &addresses);
    if (result != 0) {
        fprintf(stderr, "Nao foi possivel preparar o endereco: %d\n", result);
        return INVALID_SOCKET;
    }

    for (address = addresses; address != NULL; address = address->ai_next) {
        SOCKET candidate = socket(address->ai_family,
                                  address->ai_socktype,
                                  address->ai_protocol);
        if (candidate == INVALID_SOCKET) {
            continue;
        }

        BOOL reuseAddress = TRUE;
        setsockopt(candidate, SOL_SOCKET, SO_REUSEADDR,
                   (const char *)&reuseAddress, sizeof reuseAddress);

        if (bind(candidate, address->ai_addr,
                 (int)address->ai_addrlen) == 0 &&
            listen(candidate, SOMAXCONN) == 0) {
            listener = candidate;
            break;
        }

        closesocket(candidate);
    }

    freeaddrinfo(addresses);
    return listener;
}

int main(int argc, char *argv[])
{
    if (argc != 2) {
        fprintf(stderr, "Uso: %s <porta>\n", argv[0]);
        return EXIT_FAILURE;
    }

    WSADATA winsockData;
    int startupResult = WSAStartup(MAKEWORD(2, 2), &winsockData);
    if (startupResult != 0) {
        fprintf(stderr, "WSAStartup falhou: %d\n", startupResult);
        return EXIT_FAILURE;
    }

    SOCKET listener = createListener(argv[1]);
    if (listener == INVALID_SOCKET) {
        fprintf(stderr, "Nao foi possivel iniciar o servidor (Winsock %d).\n",
                WSAGetLastError());
        WSACleanup();
        return EXIT_FAILURE;
    }

    InitializeCriticalSection(&clientsLock);
    InitializeCriticalSection(&outputLock);

    printf("Servidor ouvindo na porta %s. Maximo de %d clientes.\n",
           argv[1], MAX_CLIENTS);
    puts("Pressione Ctrl+C para encerrar.");

    for (;;) {
        struct sockaddr_storage clientAddress;
        int addressLength = sizeof clientAddress;
        SOCKET clientSocket = accept(
            listener, (struct sockaddr *)&clientAddress, &addressLength);
        if (clientSocket == INVALID_SOCKET) {
            fprintf(stderr, "accept falhou: %d\n", WSAGetLastError());
            continue;
        }

        EnterCriticalSection(&clientsLock);
        int salaCheia = clientCount >= MAX_CLIENTS;
        LeaveCriticalSection(&clientsLock);
        if (salaCheia) {
            sendLine(clientSocket, "Sala cheia; tente novamente mais tarde.");
            closesocket(clientSocket);
            continue;
        }

        ClientInfo *client = (ClientInfo *)malloc(sizeof *client);
        if (client == NULL) {
            sendLine(clientSocket, "Servidor sem memoria disponivel.");
            closesocket(clientSocket);
            continue;
        }

        client->socket = clientSocket;
        client->id = InterlockedIncrement(&nextClientId);
        LONG clientId = client->id;
        DWORD sendTimeout = 5000;
        if (setsockopt(clientSocket, SOL_SOCKET, SO_SNDTIMEO,
                       (const char *)&sendTimeout,
                       sizeof sendTimeout) == SOCKET_ERROR) {
            fprintf(stderr, "Nao foi possivel configurar timeout: %d\n",
                    WSAGetLastError());
            closesocket(clientSocket);
            free(client);
            continue;
        }
        if (!sendLine(clientSocket, "Conectado ao servidor.")) {
            closesocket(clientSocket);
            free(client);
            continue;
        }

        EnterCriticalSection(&clientsLock);
        client->next = clients;
        clients = client;
        clientCount++;
        LeaveCriticalSection(&clientsLock);

        char joinedMessage[128];
        snprintf(joinedMessage, sizeof joinedMessage,
                 "Jogador %ld entrou na sala.", clientId);
        size_t joinedLength = strlen(joinedMessage);
        joinedMessage[joinedLength++] = '\n';
        broadcastLine(joinedMessage, joinedLength);

        uintptr_t thread = _beginthreadex(
            NULL, 0, handleClient, client, 0, NULL);
        if (thread == 0) {
            logMessage("Nao foi possivel criar a thread do cliente.");
            removeClient(client);
            continue;
        }
        CloseHandle((HANDLE)thread);

        char log[128];
        snprintf(log, sizeof log, "Jogador %ld conectou.", clientId);
        logMessage(log);
    }
}
