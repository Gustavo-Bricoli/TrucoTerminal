#define WIN32_LEAN_AND_MEAN

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include "LogicaDeJogo.h"
#include "conversor_naipe.h"

#include <fcntl.h>
#include <io.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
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

static SOCKET clientes[MAX_PLAYERS];
static LineReader leitores[MAX_PLAYERS];

static const int baralho[DECK_SIZE] = {
    11, 12, 13, 14, 21, 22, 23, 24, 31, 32,
    33, 34, 41, 42, 43, 44, 51, 52, 53, 54,
    61, 62, 63, 64, 71, 72, 73, 74, 81, 82,
    83, 84, 91, 92, 93, 94, 101, 102, 103, 104
};

static int configureWideConsole(void)
{
    if (_setmode(_fileno(stderr), _O_U16TEXT) == -1) {
        HANDLE errorHandle = GetStdHandle(STD_ERROR_HANDLE);
        if (errorHandle != INVALID_HANDLE_VALUE) {
            const wchar_t message[] =
                L"Nao foi possivel configurar a saida de erro Unicode.\n";
            DWORD written;
            WriteConsoleW(errorHandle, message,
                          (DWORD)(sizeof message / sizeof message[0] - 1),
                          &written, NULL);
        }
        return 0;
    }
    if (_setmode(_fileno(stdout), _O_U16TEXT) == -1) {
        fwprintf(stderr, L"Nao foi possivel configurar a saida Unicode.\n");
        return 0;
    }
    return 1;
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

static int sendToPlayer(size_t player, const char *line)
{
    return sendLine(clientes[player], line);
}

static int broadcast(const char *line, size_t playerCount)
{
    for (size_t i = 0; i < playerCount; i++) {
        if (!sendToPlayer(i, line)) {
            fwprintf(stderr, L"Jogador %zu desconectou ou nao respondeu.\n",
                     i + 1);
            return 0;
        }
    }
    return 1;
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

static const char *teamName(int team)
{
    return team == 0 ? "Branco" : "Preto";
}

static int formatCard(int card, char *buffer, size_t capacity)
{
    wchar_t translated[5];
    alocar_carta_traduzida(translated, card);
    return WideCharToMultiByte(CP_UTF8, 0, translated, -1,
                               buffer, (int)capacity, NULL, NULL) > 0;
}

static int formatAndSend(size_t player, const char *format, ...)
{
    char message[LINE_SIZE];
    va_list arguments;
    va_start(arguments, format);
    int length = vsnprintf(message, sizeof message, format, arguments);
    va_end(arguments);
    return length >= 0 && (size_t)length < sizeof message &&
           sendToPlayer(player, message);
}

static int formatAndBroadcast(size_t playerCount,
                              const char *format, ...)
{
    char message[LINE_SIZE];
    char taggedMessage[LINE_SIZE];
    va_list arguments;
    va_start(arguments, format);
    int length = vsnprintf(message, sizeof message, format, arguments);
    va_end(arguments);
    if (length < 0 || (size_t)length >= sizeof message) {
        return 0;
    }
    int taggedLength = snprintf(taggedMessage, sizeof taggedMessage,
                                "VIEW|%s", message);
    return taggedLength >= 0 &&
           (size_t)taggedLength < sizeof taggedMessage &&
           broadcast(taggedMessage, playerCount);
}

static int sendHandToPlayer(const EstadoJogo *estado, size_t recipient,
                            size_t owner)
{
    for (size_t slot = 0; slot < CARDS_PER_PLAYER; slot++) {
        int card = estado->jogadores[owner].hand[slot];
        if (card == 0) {
            continue;
        }

        if (estado->maoDeFerro) {
            if (!formatAndSend(recipient, "HAND|  Posicao %zu: carta fechada",
                               slot + 1)) {
                return 0;
            }
        } else {
            char cardText[64];
            if (!formatCard(card, cardText, sizeof cardText) ||
                !formatAndSend(recipient, "HAND|  Posicao %zu: %s",
                               slot + 1, cardText)) {
                return 0;
            }
        }
    }
    return 1;
}

static int sendState(const EstadoJogo *estado, size_t mao)
{
    char cardText[64];
    for (size_t recipient = 0;
         recipient < estado->quantidadeJogadores;
         recipient++) {
        if (!formatAndSend(recipient,
                           "VIEW|\n=== Mao %zu | Placar: Branco %d - %d Preto ===",
                           mao, estado->pontos[0], estado->pontos[1])) {
            return 0;
        }
        if (!formatCard(estado->vira, cardText, sizeof cardText) ||
            !formatAndSend(recipient,
                           "VIEW|Vira: %s | Vaza %d | Aposta: %d ponto(s)",
                           cardText, estado->numeroRodada,
                           estado->valorAposta)) {
            return 0;
        }
        if (!formatAndSend(recipient, "VIEW|Vez: Jogador %zu (Time %s)",
                           estado->jogadorDaVez + 1,
                           teamName(estado->jogadores[
                               estado->jogadorDaVez].team))) {
            return 0;
        }

        if (estado->maoDeFerro &&
            !sendToPlayer(recipient,
                          "VIEW|Mao de ferro: cartas fechadas e sem truco.")) {
            return 0;
        }
        if (estado->maoOnzePendente &&
            estado->jogadores[recipient].team == estado->equipeMaoOnze &&
            !sendToPlayer(recipient,
                          "VIEW|Mao de onze: sua equipe pode ver as cartas.")) {
            return 0;
        }

        if (!sendToPlayer(recipient, "VIEW|Mesa:")) {
            return 0;
        }
        for (size_t seat = 0;
             seat < estado->quantidadeJogadores;
             seat++) {
            int card = estado->cartasNaMesa[seat];
            if (card == 0) {
                if (!formatAndSend(recipient, "VIEW|  Jogador %zu: --",
                                   seat + 1)) {
                    return 0;
                }
            } else if (estado->cartasEscondidas[seat]) {
                if (!formatAndSend(recipient,
                                   "VIEW|  Jogador %zu: carta escondida",
                                   seat + 1)) {
                    return 0;
                }
            } else {
                if (!formatCard(card, cardText, sizeof cardText) ||
                    !formatAndSend(recipient, "VIEW|  Jogador %zu: %s",
                                   seat + 1, cardText)) {
                    return 0;
                }
            }
        }

        if (estado->maoOnzePendente &&
            estado->jogadores[recipient].team == estado->equipeMaoOnze) {
            for (size_t owner = 0;
                 owner < estado->quantidadeJogadores;
                 owner++) {
                if (estado->jogadores[owner].team != estado->equipeMaoOnze) {
                    continue;
                }
                if (!formatAndSend(recipient, "HAND|Cartas do Jogador %zu:",
                                   owner + 1) ||
                    !sendHandToPlayer(estado, recipient, owner)) {
                    return 0;
                }
            }
        } else {
            if (!sendToPlayer(recipient, "HAND|Sua mao:") ||
                !sendHandToPlayer(estado, recipient, recipient)) {
                return 0;
            }
        }
    }

    size_t active = estado->jogadorDaVez;
    if (estado->maoOnzePendente) {
        return sendToPlayer(active, "INPUT|ELEVEN");
    }
    if (estado->trucoPendente) {
        return formatAndSend(active, "INPUT|PENDING|%d",
                             estado->valorSolicitado < 12);
    }

    int canTruco = !estado->maoDeFerro &&
                   estado->numeroRodada > 1 &&
                   estado->valorAposta < 12;
    int canHide = !estado->maoDeFerro &&
                  estado->numeroRodada > 1;
    return formatAndSend(active, "INPUT|NORMAL|%d|%d",
                         canTruco, canHide);
}

static int parseCommand(const char *line, ComandoJogador *command)
{
    int position;
    char extra;
    command->posicaoCarta = 0;

    if (strcmp(line, "TRUCO") == 0) {
        command->acao = ACAO_PEDIR_TRUCO;
    } else if (strcmp(line, "ACEITAR") == 0) {
        command->acao = ACAO_ACEITAR_TRUCO;
    } else if (strcmp(line, "AUMENTAR") == 0) {
        command->acao = ACAO_AUMENTAR_TRUCO;
    } else if (strcmp(line, "CORRER") == 0) {
        command->acao = ACAO_CORRER;
    } else if (strcmp(line, "ACEITAR_MAO_ONZE") == 0) {
        command->acao = ACAO_ACEITAR_MAO_ONZE;
    } else if (strcmp(line, "RECUSAR_MAO_ONZE") == 0) {
        command->acao = ACAO_RECUSAR_MAO_ONZE;
    } else if (sscanf(line, "JOGAR %d%c", &position, &extra) == 1) {
        command->acao = ACAO_JOGAR_CARTA;
        command->posicaoCarta = position;
    } else if (sscanf(line, "ESCONDER %d%c", &position, &extra) == 1) {
        command->acao = ACAO_ESCONDER_CARTA;
        command->posicaoCarta = position;
    } else {
        command->acao = ACAO_INVALIDA;
    }
    return command->acao != ACAO_INVALIDA;
}

static int requestPlayerAction(EstadoJogo *estado, size_t mao,
                               ComandoJogador *command)
{
    size_t active = estado->jogadorDaVez;
    char line[LINE_SIZE];

    for (;;) {
        if (!sendState(estado, mao)) {
            return 0;
        }
        int result = receiveLine(&leitores[active], clientes[active],
                                line, sizeof line);
        if (result != 1) {
            fwprintf(stderr, L"Conexao perdida com o Jogador %zu.\n",
                     active + 1);
            return 0;
        }
        if (!parseCommand(line, command) ||
            !acaoJogador(estado, command)) {
            if (!sendToPlayer(
                    active,
                    "HAND|Acao invalida para este momento. Tente novamente.")) {
                return 0;
            }
            continue;
        }
        return 1;
    }
}

static int announceTrick(EstadoJogo *estado, int round,
                         const int cards[MAX_PLAYERS],
                         const unsigned char hidden[MAX_PLAYERS],
                         const int previousWins[2])
{
    if (!formatAndBroadcast(estado->quantidadeJogadores,
                            "\nResultado da vaza %d:", round)) {
        return 0;
    }
    for (size_t i = 0; i < estado->quantidadeJogadores; i++) {
        char cardText[64];
        if (!formatCard(cards[i], cardText, sizeof cardText)) {
            return 0;
        }
        if (hidden[i]) {
            if (!formatAndBroadcast(estado->quantidadeJogadores,
                                    "Jogador %zu revelou: %s",
                                    i + 1, cardText)) {
                return 0;
            }
        } else if (!formatAndBroadcast(estado->quantidadeJogadores,
                                       "Jogador %zu jogou %s",
                                       i + 1, cardText)) {
            return 0;
        }
    }

    int wonWhite = estado->vazasGanhas[0] > previousWins[0];
    int wonBlack = estado->vazasGanhas[1] > previousWins[1];
    if (wonWhite && wonBlack) {
        return formatAndBroadcast(estado->quantidadeJogadores,
                                  "A vaza empatou.");
    }
    if (wonWhite || wonBlack) {
        return formatAndBroadcast(estado->quantidadeJogadores,
                                  "Time %s venceu a vaza.",
                                  wonWhite ? "Branco" : "Preto");
    }
    return 0;
}

static int playGame(EstadoJogo *estado)
{
    size_t mao = 1;
    int drawn[CARDS_PER_PLAYER * MAX_PLAYERS + 1];

    while (!estado->partidaEncerrada) {
        if (!sortear(baralho, DECK_SIZE,
                     (int)estado->quantidadeJogadores, drawn)) {
            fwprintf(stderr, L"Nao foi possivel sortear as cartas.\n");
            return 0;
        }
        for (size_t cardNumber = 0;
             cardNumber < CARDS_PER_PLAYER;
             cardNumber++) {
            for (size_t player = 0;
                 player < estado->quantidadeJogadores;
                 player++) {
                size_t drawnIndex =
                    1 + cardNumber * estado->quantidadeJogadores + player;
                estado->jogadores[player].hand[cardNumber] =
                    drawn[drawnIndex];
            }
        }
        if (!iniciarMao(estado, drawn[0])) {
            fwprintf(stderr, L"Nao foi possivel iniciar a mao.\n");
            return 0;
        }

        if (!formatAndBroadcast(estado->quantidadeJogadores,
                                "\n--- Nova mao %zu; comeca o Jogador %zu ---",
                                mao, estado->jogadorDaVez + 1)) {
            return 0;
        }

        while (!estado->maoEncerrada && !estado->partidaEncerrada) {
            ComandoJogador command;
            size_t player = estado->jogadorDaVez;
            if (!requestPlayerAction(estado, mao, &command)) {
                return 0;
            }

            switch (command.acao) {
                case ACAO_JOGAR_CARTA:
                case ACAO_ESCONDER_CARTA: {
                    int card = estado->cartasNaMesa[player];
                    if (estado->cartasEscondidas[player]) {
                        if (!formatAndBroadcast(
                                estado->quantidadeJogadores,
                                "Jogador %zu jogou uma carta escondida.",
                                player + 1)) {
                            return 0;
                        }
                    } else {
                        char cardText[64];
                        if (!formatCard(card, cardText, sizeof cardText)) {
                            return 0;
                        }
                        if (!formatAndBroadcast(
                                estado->quantidadeJogadores,
                                "Jogador %zu jogou %s.",
                                player + 1, cardText)) {
                            return 0;
                        }
                    }

                    if (estado->jogadasNaVaza ==
                        estado->quantidadeJogadores) {
                        int cards[MAX_PLAYERS] = {0};
                        unsigned char hidden[MAX_PLAYERS] = {0};
                        int previousWins[2] = {
                            estado->vazasGanhas[0],
                            estado->vazasGanhas[1]
                        };
                        int round = estado->numeroRodada;
                        for (size_t i = 0;
                             i < estado->quantidadeJogadores;
                             i++) {
                            cards[i] = estado->cartasNaMesa[i];
                            hidden[i] = estado->cartasEscondidas[i];
                        }

                        int result = verificarPartida(estado);
                        if (result == 0 ||
                            !announceTrick(estado, round, cards,
                                           hidden, previousWins)) {
                            fwprintf(stderr, L"Falha ao resolver a vaza.\n");
                            return 0;
                        }
                        if (result == 1 &&
                            !formatAndBroadcast(
                                estado->quantidadeJogadores,
                                "Jogador %zu comeca a proxima vaza.",
                                estado->jogadorDaVez + 1)) {
                            return 0;
                        }
                    }
                    break;
                }

                case ACAO_PEDIR_TRUCO:
                case ACAO_AUMENTAR_TRUCO:
                    if (!formatAndBroadcast(
                            estado->quantidadeJogadores,
                            "Time %s pediu %d ponto(s).",
                            teamName(estado->equipeQuePediu),
                            estado->valorSolicitado)) {
                        return 0;
                    }
                    break;

                case ACAO_ACEITAR_TRUCO:
                    if (!formatAndBroadcast(
                            estado->quantidadeJogadores,
                            "Truco aceito. A mao vale %d ponto(s).",
                            estado->valorAposta)) {
                        return 0;
                    }
                    break;

                case ACAO_CORRER:
                    if (!formatAndBroadcast(
                            estado->quantidadeJogadores,
                            "Time %s correu. Time %s recebe %d ponto(s).",
                            teamName(estado->jogadores[player].team),
                            teamName(estado->equipeQuePediu),
                            estado->valorAposta)) {
                        return 0;
                    }
                    break;

                case ACAO_ACEITAR_MAO_ONZE:
                    if (!formatAndBroadcast(
                            estado->quantidadeJogadores,
                            "Time %s aceitou jogar a mao de onze.",
                            teamName(estado->equipeMaoOnze))) {
                        return 0;
                    }
                    break;

                case ACAO_RECUSAR_MAO_ONZE:
                    if (!formatAndBroadcast(
                            estado->quantidadeJogadores,
                            "Time %s recusou. Time %s venceu a partida.",
                            teamName(estado->equipeMaoOnze),
                            teamName(estado->equipeVencedoraPartida))) {
                        return 0;
                    }
                    break;

                case ACAO_INVALIDA:
                default:
                    return 0;
            }
        }

        if (estado->equipeVencedoraMao >= 0) {
            if (!formatAndBroadcast(
                    estado->quantidadeJogadores,
                    "Time %s venceu a mao.",
                    teamName(estado->equipeVencedoraMao))) {
                return 0;
            }
        } else if (!estado->partidaEncerrada &&
                   !formatAndBroadcast(
                       estado->quantidadeJogadores,
                       "A mao terminou empatada; nenhum time pontuou.")) {
            return 0;
        }
        if (!formatAndBroadcast(estado->quantidadeJogadores,
                                "Placar: Branco %d - %d Preto",
                                estado->pontos[0], estado->pontos[1])) {
            return 0;
        }
        mao++;
    }

    return formatAndBroadcast(
        estado->quantidadeJogadores,
        "\nPARTIDA ENCERRADA. Time %s venceu. Placar final: Branco %d - %d Preto",
        teamName(estado->equipeVencedoraPartida),
        estado->pontos[0], estado->pontos[1]);
}

static SOCKET createListener(const char *port)
{
    struct addrinfo hints;
    struct addrinfo *addresses = NULL;
    SOCKET listener = INVALID_SOCKET;

    ZeroMemory(&hints, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    hints.ai_flags = AI_PASSIVE;

    int result = getaddrinfo(NULL, port, &hints, &addresses);
    if (result != 0) {
        fwprintf(stderr, L"Nao foi possivel preparar o endereco: %d\n", result);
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

static int parsePlayerCount(const char *text, int *playerCount)
{
    char *end;
    long value = strtol(text, &end, 10);
    if (*text == '\0' || *end != '\0' ||
        (value != 2 && value != 4 && value != 6)) {
        return 0;
    }
    *playerCount = (int)value;
    return 1;
}

int main(int argc, char *argv[])
{
    if (!configureWideConsole()) {
        return EXIT_FAILURE;
    }

    if (argc != 3) {
        fwprintf(stderr, L"Uso: %hs <porta> <jogadores: 2, 4 ou 6>\n",
                 argv[0]);
        return EXIT_FAILURE;
    }

    int playerCount;
    if (!parsePlayerCount(argv[2], &playerCount)) {
        fwprintf(stderr, L"A quantidade de jogadores deve ser 2, 4 ou 6.\n");
        return EXIT_FAILURE;
    }

    WSADATA winsockData;
    int startupResult = WSAStartup(MAKEWORD(2, 2), &winsockData);
    if (startupResult != 0) {
        fwprintf(stderr, L"WSAStartup falhou: %d\n", startupResult);
        return EXIT_FAILURE;
    }

    SOCKET listener = createListener(argv[1]);
    if (listener == INVALID_SOCKET) {
        fwprintf(stderr,
                 L"Nao foi possivel iniciar o servidor (Winsock %d).\n",
                 WSAGetLastError());
        WSACleanup();
        return EXIT_FAILURE;
    }

    wprintf(L"Aguardando %d jogadores na porta %hs.\n",
            playerCount, argv[1]);
    for (int i = 0; i < playerCount; i++) {
        struct sockaddr_storage address;
        int addressLength = sizeof address;
        SOCKET client = accept(
            listener, (struct sockaddr *)&address, &addressLength);
        if (client == INVALID_SOCKET) {
            fwprintf(stderr, L"accept falhou: %d\n", WSAGetLastError());
            for (int j = 0; j < i; j++) {
                closesocket(clientes[j]);
            }
            closesocket(listener);
            WSACleanup();
            return EXIT_FAILURE;
        }

        DWORD sendTimeout = 5000;
        if (setsockopt(client, SOL_SOCKET, SO_SNDTIMEO,
                       (const char *)&sendTimeout,
                       sizeof sendTimeout) == SOCKET_ERROR) {
            fwprintf(stderr, L"Nao foi possivel configurar timeout: %d\n",
                     WSAGetLastError());
            closesocket(client);
            for (int j = 0; j < i; j++) {
                closesocket(clientes[j]);
            }
            closesocket(listener);
            WSACleanup();
            return EXIT_FAILURE;
        }

        clientes[i] = client;
        char message[128];
        snprintf(message, sizeof message,
                 "Conectado como Jogador %d, Time %s.",
                 i + 1, teamName(i % 2));
        if (!sendToPlayer((size_t)i, message)) {
            fwprintf(stderr, L"Nao foi possivel enviar a mensagem de entrada.\n");
            for (int j = 0; j <= i; j++) {
                closesocket(clientes[j]);
            }
            closesocket(listener);
            WSACleanup();
            return EXIT_FAILURE;
        }
        wprintf(L"Jogador %d conectado (%d/%d).\n",
                i + 1, i + 1, playerCount);
        for (int j = 0; j <= i; j++) {
            snprintf(message, sizeof message,
                     "Sala: %d de %d jogadores conectados.",
                     i + 1, playerCount);
            if (!sendToPlayer((size_t)j, message)) {
                fwprintf(stderr, L"Um jogador desconectou durante a espera.\n");
                for (int k = 0; k <= i; k++) {
                    closesocket(clientes[k]);
                }
                closesocket(listener);
                WSACleanup();
                return EXIT_FAILURE;
            }
        }
    }
    closesocket(listener);

    EstadoJogo estado = {0};
    estado.quantidadeJogadores = (size_t)playerCount;
    estado.jogadorInicioProximaMao = 0;
    if (!separarTimes(estado.jogadores, estado.quantidadeJogadores)) {
        fwprintf(stderr, L"Nao foi possivel separar os times.\n");
        for (int i = 0; i < playerCount; i++) {
            closesocket(clientes[i]);
        }
        WSACleanup();
        return EXIT_FAILURE;
    }

    srand((unsigned)time(NULL));
    int success = playGame(&estado);
    for (int i = 0; i < playerCount; i++) {
        shutdown(clientes[i], SD_BOTH);
        closesocket(clientes[i]);
    }
    WSACleanup();
    return success ? EXIT_SUCCESS : EXIT_FAILURE;
}
