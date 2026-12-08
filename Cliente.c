#define WIN32_LEAN_AND_MEAN

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#ifdef _MSC_VER
#pragma comment(lib, "Ws2_32.lib")
#endif

#define LINE_SIZE 1024

typedef struct {
    char data[LINE_SIZE];
    size_t start;
    size_t end;
} LineReader;

typedef struct {
    HANDLE pipe;
    HANDLE process;
} Viewer;

static void writeConsoleError(const wchar_t *message)
{
    HANDLE errorHandle = GetStdHandle(STD_ERROR_HANDLE);
    if (errorHandle != INVALID_HANDLE_VALUE) {
        DWORD written;
        WriteConsoleW(errorHandle, message, (DWORD)wcslen(message),
                      &written, NULL);
    }
}

static int configureWideConsole(void)
{
    if (_setmode(_fileno(stderr), _O_U16TEXT) == -1) {
        writeConsoleError(L"Nao foi possivel configurar a saida de erro Unicode.\n");
        return 0;
    }
    if (_setmode(_fileno(stdout), _O_U16TEXT) == -1) {
        fwprintf(stderr, L"Nao foi possivel configurar a saida Unicode.\n");
        return 0;
    }
    return 1;
}

static int printUtf8Line(const char *text)
{
    wchar_t wideText[LINE_SIZE];
    int converted = MultiByteToWideChar(
        CP_UTF8, MB_ERR_INVALID_CHARS, text, -1,
        wideText, (int)(sizeof wideText / sizeof wideText[0]));
    if (converted == 0) {
        fwprintf(stderr, L"Nao foi possivel converter uma mensagem UTF-8.\n");
        return 0;
    }
    wprintf(L"%ls\n", wideText);
    fflush(stdout);
    return 1;
}

static int writePipeAll(HANDLE pipe, const char *data, size_t length)
{
    size_t writtenTotal = 0;
    while (writtenTotal < length) {
        DWORD written = 0;
        DWORD remaining = (DWORD)(length - writtenTotal);
        if (!WriteFile(pipe, data + writtenTotal, remaining,
                       &written, NULL) || written == 0) {
            return 0;
        }
        writtenTotal += written;
    }
    return 1;
}

static int sendViewerLine(const Viewer *viewer, const char *line)
{
    return writePipeAll(viewer->pipe, line, strlen(line)) &&
           writePipeAll(viewer->pipe, "\n", 1);
}

static int runViewer(const char *pipeName)
{
    SetConsoleTitleW(L"Truco - Estado da partida");
    HANDLE pipe = CreateFileA(pipeName, GENERIC_READ, 0, NULL,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (pipe == INVALID_HANDLE_VALUE) {
        fwprintf(stderr, L"Nao foi possivel conectar a tela de estado.\n");
        return EXIT_FAILURE;
    }

    wprintf(L"Estado publico da partida\n\n");
    char chunk[LINE_SIZE];
    char line[LINE_SIZE];
    size_t lineLength = 0;
    DWORD received;
    while (ReadFile(pipe, chunk, sizeof chunk, &received, NULL) &&
           received > 0) {
        for (DWORD i = 0; i < received; i++) {
            if (chunk[i] == '\n') {
                if (lineLength > 0 && line[lineLength - 1] == '\r') {
                    lineLength--;
                }
                line[lineLength] = '\0';
                if (!printUtf8Line(line)) {
                    CloseHandle(pipe);
                    return EXIT_FAILURE;
                }
                lineLength = 0;
            } else if (lineLength < sizeof line - 1) {
                line[lineLength++] = chunk[i];
            } else {
                fwprintf(stderr, L"Uma mensagem excedeu o limite da linha.\n");
                CloseHandle(pipe);
                return EXIT_FAILURE;
            }
        }
    }

    CloseHandle(pipe);
    wprintf(L"\nTela de estado encerrada. Pressione Enter para fechar.\n");
    getchar();
    return EXIT_SUCCESS;
}

static int startViewer(Viewer *viewer)
{
    wchar_t pipeName[128];
    wchar_t executable[MAX_PATH];
    wchar_t commandLine[MAX_PATH + 192];
    STARTUPINFOW startupInfo;
    PROCESS_INFORMATION processInfo;

    swprintf(pipeName, sizeof pipeName / sizeof pipeName[0],
             L"\\\\.\\pipe\\TrucoTerminalView_%lu",
             (unsigned long)GetCurrentProcessId());
    HANDLE pipe = CreateNamedPipeW(
        pipeName, PIPE_ACCESS_OUTBOUND,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
        1, LINE_SIZE * 4, LINE_SIZE * 4, 0, NULL);
    if (pipe == INVALID_HANDLE_VALUE) {
        fwprintf(stderr, L"Nao foi possivel criar a comunicacao da tela.\n");
        return 0;
    }

    DWORD pathLength = GetModuleFileNameW(
        NULL, executable, (DWORD)(sizeof executable / sizeof executable[0]));
    if (pathLength == 0 ||
        pathLength >= sizeof executable / sizeof executable[0]) {
        fwprintf(stderr, L"Nao foi possivel localizar o executavel do cliente.\n");
        CloseHandle(pipe);
        return 0;
    }

    int commandLength = swprintf(
        commandLine, sizeof commandLine / sizeof commandLine[0],
        L"\"%ls\" --display \"%ls\"", executable, pipeName);
    if (commandLength < 0 ||
        (size_t)commandLength >=
            sizeof commandLine / sizeof commandLine[0]) {
        fwprintf(stderr, L"Nao foi possivel preparar a segunda tela.\n");
        CloseHandle(pipe);
        return 0;
    }

    ZeroMemory(&startupInfo, sizeof startupInfo);
    startupInfo.cb = sizeof startupInfo;
    ZeroMemory(&processInfo, sizeof processInfo);
    if (!CreateProcessW(executable, commandLine, NULL, NULL, FALSE,
                        CREATE_NEW_CONSOLE, NULL, NULL,
                        &startupInfo, &processInfo)) {
        fwprintf(stderr, L"Nao foi possivel abrir a segunda janela (%lu).\n",
                 (unsigned long)GetLastError());
        CloseHandle(pipe);
        return 0;
    }
    CloseHandle(processInfo.hThread);

    BOOL connected = ConnectNamedPipe(pipe, NULL);
    if (!connected && GetLastError() != ERROR_PIPE_CONNECTED) {
        fwprintf(stderr, L"Nao foi possivel conectar a segunda janela (%lu).\n",
                 (unsigned long)GetLastError());
        CloseHandle(pipe);
        CloseHandle(processInfo.hProcess);
        return 0;
    }

    viewer->pipe = pipe;
    viewer->process = processInfo.hProcess;
    return sendViewerLine(viewer, "Aguardando conexao com o servidor.");
}

static void closeViewer(Viewer *viewer)
{
    if (viewer->pipe != INVALID_HANDLE_VALUE) {
        CloseHandle(viewer->pipe);
        viewer->pipe = INVALID_HANDLE_VALUE;
    }
    if (viewer->process != NULL) {
        CloseHandle(viewer->process);
        viewer->process = NULL;
    }
}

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
        fwprintf(stderr, L"Nao foi possivel resolver o servidor: %d\n", result);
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

static int readChoice(const wchar_t *prompt, int minimum, int maximum)
{
    char input[64];
    for (;;) {
        wprintf(L"%ls", prompt);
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
        wprintf(L"Opcao invalida.\n");
    }
}

static int sendCardCommand(SOCKET socket, const char *action)
{
    char command[64];
    int position = readChoice(L"Posicao da carta (1 a 3): ", 1, 3);
    if (position == 0) {
        return 0;
    }
    snprintf(command, sizeof command, "%s %d", action, position);
    return sendLine(socket, command);
}

static int handleInput(SOCKET socket, const char *prompt)
{
    if (strcmp(prompt, "INPUT|ELEVEN") == 0) {
        wprintf(L"\nSua equipe esta com mao de onze:\n");
        wprintf(L"1: Aceitar jogar.\n");
        wprintf(L"2: Recusar (o adversario vence a partida).\n");
        int choice = readChoice(L"Escolha: ", 1, 2);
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
        wprintf(L"\nO adversario pediu truco:\n");
        wprintf(L"1: Aceitar.\n");
        wprintf(L"2: Correr.\n");
        if (canRaise) {
            wprintf(L"3: Aumentar.\n");
        }
        int choice = readChoice(L"Escolha: ", 1, canRaise ? 3 : 2);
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
        wprintf(L"\nSua vez:\n");
        int nextOption = 2;
        int trucoOption = 0;
        int hideOption = 0;
        wprintf(L"1: Jogar uma carta.\n");
        if (canTruco) {
            trucoOption = nextOption;
            wprintf(L"%d: Pedir truco.\n", nextOption++);
        }
        if (canHide) {
            hideOption = nextOption;
            wprintf(L"%d: Esconder uma carta.\n", nextOption++);
        }

        int maximum = nextOption - 1;
        int choice = readChoice(L"Escolha: ", 1, maximum);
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

    fwprintf(stderr, L"O servidor enviou um pedido de entrada invalido.\n");
    return 0;
}

int main(int argc, char *argv[])
{
    if (!configureWideConsole()) {
        return EXIT_FAILURE;
    }
    if (argc == 3 && strcmp(argv[1], "--display") == 0) {
        return runViewer(argv[2]);
    }

    SetConsoleTitleW(L"Truco - Mao e escolhas");
    if (argc != 3) {
        fwprintf(stderr, L"Uso: %hs <ip-ou-host-do-servidor> <porta>\n",
                 argv[0]);
        return EXIT_FAILURE;
    }

    WSADATA winsockData;
    int startupResult = WSAStartup(MAKEWORD(2, 2), &winsockData);
    if (startupResult != 0) {
        fwprintf(stderr, L"WSAStartup falhou: %d\n", startupResult);
        return EXIT_FAILURE;
    }

    SOCKET socket = connectToServer(argv[1], argv[2]);
    if (socket == INVALID_SOCKET) {
        fwprintf(stderr,
                 L"Nao foi possivel conectar ao servidor (Winsock %d).\n",
                 WSAGetLastError());
        WSACleanup();
        return EXIT_FAILURE;
    }

    Viewer viewer = {INVALID_HANDLE_VALUE, NULL};
    if (!startViewer(&viewer)) {
        shutdown(socket, SD_BOTH);
        closesocket(socket);
        closeViewer(&viewer);
        WSACleanup();
        return EXIT_FAILURE;
    }

    wprintf(L"Conectado. Sua mao e suas escolhas aparecem aqui.\n");
    LineReader reader = {0};
    char line[LINE_SIZE];
    int success = 1;
    for (;;) {
        int result = receiveLine(&reader, socket, line, sizeof line);
        if (result == 0) {
            wprintf(L"\nConexao encerrada pelo servidor.\n");
            sendViewerLine(&viewer, "Conexao encerrada pelo servidor.");
            break;
        }
        if (result < 0) {
            fwprintf(stderr, L"Mensagem do servidor excedeu o limite.\n");
            success = 0;
            break;
        }

        if (strncmp(line, "INPUT|", 6) == 0) {
            if (!handleInput(socket, line)) {
                shutdown(socket, SD_BOTH);
                success = 0;
                break;
            }
        } else if (strncmp(line, "HAND|", 5) == 0) {
            if (!printUtf8Line(line + 5)) {
                success = 0;
                break;
            }
        } else {
            const char *viewLine =
                strncmp(line, "VIEW|", 5) == 0 ? line + 5 : line;
            if (!sendViewerLine(&viewer, viewLine)) {
                fwprintf(stderr, L"A janela de estado foi fechada.\n");
                success = 0;
                break;
            }
        }
    }

    shutdown(socket, SD_BOTH);
    closesocket(socket);
    closeViewer(&viewer);
    WSACleanup();
    return success ? EXIT_SUCCESS : EXIT_FAILURE;
}
