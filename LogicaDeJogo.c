#include "LogicaDeJogo.h"
#include "conversor_naipe.h"

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#ifndef TRUCO_ENGINE_ONLY
#include <fcntl.h>
#include <io.h>
#endif

#ifndef TRUCO_ENGINE_ONLY
static int lerInteiro(const wchar_t *mensagem, int *valor)
{
    for (;;) {
        wprintf(L"%ls", mensagem);
        if (scanf("%d", valor) == 1) {
            return 1;
        }

        int caractere;
        do {
            caractere = getchar();
        } while (caractere != '\n' && caractere != EOF);

        if (caractere == EOF) {
            return 0;
        }
        wprintf(L"Entrada invalida. Digite um numero.\n");
    }
}
#endif

static int proximoValorAposta(int valorAtual)
{
    switch (valorAtual) {
        case 1: return 3;
        case 3: return 6;
        case 6: return 9;
        case 9: return 12;
        default: return 0;
    }
}

static int cartaValida(int carta)
{
    int rank = carta / 10;
    int naipe = carta % 10;
    return rank >= 1 && rank <= 10 && naipe >= 1 && naipe <= 4;
}

static int quantidadeJogadoresValida(size_t quantidade)
{
    return quantidade == 2 || quantidade == 4 || quantidade == 6;
}

static int rankManilha(int vira)
{
    int rank = vira / 10;
    return rank == 10 ? 1 : rank + 1;
}

static int compararCartas(int cartaA, int cartaB, int vira)
{
    int rankA = cartaA / 10;
    int rankB = cartaB / 10;
    int manilha = rankManilha(vira);
    int aEhManilha = rankA == manilha;
    int bEhManilha = rankB == manilha;

    if (aEhManilha != bEhManilha) {
        return aEhManilha ? 1 : -1;
    }
    if (aEhManilha) {
        int naipeA = cartaA % 10;
        int naipeB = cartaB % 10;
        return (naipeA > naipeB) - (naipeA < naipeB);
    }
    return (rankA > rankB) - (rankA < rankB);
}

#ifndef TRUCO_ENGINE_ONLY
static void imprimirCarta(int carta)
{
    wchar_t texto[5];
    alocar_carta_traduzida(texto, carta);
    wprintf(L"%ls", texto);
}
#endif

static void atualizarSituacaoPartida(EstadoJogo *estado)
{
    estado->partidaEncerrada = 0;
    estado->equipeVencedoraPartida = -1;
    if (estado->pontos[0] >= PONTOS_PARA_VENCER) {
        estado->partidaEncerrada = 1;
        estado->equipeVencedoraPartida = 0;
    } else if (estado->pontos[1] >= PONTOS_PARA_VENCER) {
        estado->partidaEncerrada = 1;
        estado->equipeVencedoraPartida = 1;
    }

    if (estado->partidaEncerrada) {
        estado->maoOnzePendente = 0;
        estado->maoDeFerro = 0;
        return;
    }

    int timeZeroEmOnze = estado->pontos[0] == 11;
    int timeUmEmOnze = estado->pontos[1] == 11;
    estado->maoDeFerro = timeZeroEmOnze && timeUmEmOnze;
    estado->maoOnzePendente = timeZeroEmOnze != timeUmEmOnze;
    if (estado->maoOnzePendente) {
        estado->equipeMaoOnze = timeZeroEmOnze ? 0 : 1;
    }
}

int iniciarMao(EstadoJogo *estado, int vira)
{
    if (estado == NULL || !cartaValida(vira) ||
        !quantidadeJogadoresValida(estado->quantidadeJogadores) ||
        estado->jogadorInicioProximaMao >= estado->quantidadeJogadores ||
        estado->partidaEncerrada ||
        estado->pontos[0] >= PONTOS_PARA_VENCER ||
        estado->pontos[1] >= PONTOS_PARA_VENCER) {
        return 0;
    }
    for (size_t i = 0; i < estado->quantidadeJogadores; i++) {
        if (estado->jogadores[i].team < 0 ||
            estado->jogadores[i].team > 1) {
            return 0;
        }
    }

    estado->vira = vira;
    estado->jogadorInicioMao = estado->jogadorInicioProximaMao;
    estado->jogadorInicioProximaMao =
        (estado->jogadorInicioMao + 1) % estado->quantidadeJogadores;
    estado->jogadorDaVez = estado->jogadorInicioMao;
    estado->numeroRodada = 1;
    estado->valorAposta = 1;
    estado->valorSolicitado = 0;
    estado->equipeQuePediu = 0;
    estado->jogadorQuePediu = 0;
    estado->trucoPendente = 0;
    estado->vazasGanhas[0] = 0;
    estado->vazasGanhas[1] = 0;
    estado->vencedorPrimeiraVaza = -1;
    estado->equipeVencedoraMao = -1;
    estado->jogadasNaVaza = 0;
    estado->maoEncerrada = 0;
    for (size_t i = 0; i < estado->quantidadeJogadores; i++) {
        estado->cartasNaMesa[i] = 0;
        estado->cartasEscondidas[i] = 0;
    }

    atualizarSituacaoPartida(estado);
    if (estado->maoOnzePendente) {
        for (size_t i = 0; i < estado->quantidadeJogadores; i++) {
            if (estado->jogadores[i].team == estado->equipeMaoOnze) {
                estado->jogadorDaVez = i;
                break;
            }
        }
    }
    return 1;
}

size_t alocarMemoria(int players)
{
    if (players <= 0) {
        return 0;
    }

    return (size_t)players * CARDS_PER_PLAYER + 1;
}

int sortear(const int cartas[], size_t quantidadeCartas, int players, int cartasSorteadas[])
{
    if (cartas == NULL || cartasSorteadas == NULL) {
        return 0;
    }

    size_t quantidadeSorteada = alocarMemoria(players);
    if (quantidadeSorteada == 0 || quantidadeSorteada > quantidadeCartas) {
        return 0;
    }

    unsigned char *jaSorteadas = calloc(quantidadeCartas, sizeof *jaSorteadas);
    if (jaSorteadas == NULL) {
        return 0;
    }

    for (size_t i = 0; i < quantidadeSorteada; i++) {
        size_t indice;
        do {
            indice = (size_t)rand() % quantidadeCartas;
        } while (jaSorteadas[indice]);

        jaSorteadas[indice] = 1;
        cartasSorteadas[i] = cartas[indice];
    }

    free(jaSorteadas);
    return 1;
}

int separarTimes(Player jogadores[], size_t quantidadeJogadores)
{
    if (jogadores == NULL ||
        (quantidadeJogadores != 2 &&
         quantidadeJogadores != 4 &&
         quantidadeJogadores != 6)) {
        return 0;
    }

    for (size_t i = 0; i < quantidadeJogadores; i++) {
        jogadores[i].team = (int)(i % 2);
    }

    return 1;
}

#ifndef TRUCO_ENGINE_ONLY
int escolhaJogador(const EstadoJogo *estado, ComandoJogador *comando)
{
    if (estado == NULL || comando == NULL ||
        !quantidadeJogadoresValida(estado->quantidadeJogadores) ||
        estado->jogadorDaVez >= estado->quantidadeJogadores ||
        estado->partidaEncerrada) {
        return 0;
    }

    comando->acao = ACAO_INVALIDA;
    comando->posicaoCarta = 0;

    if (estado->maoOnzePendente) {
        if (estado->jogadores[estado->jogadorDaVez].team !=
            estado->equipeMaoOnze) {
            return 0;
        }
        wprintf(L"Mao de onze: cartas da equipe:\n");
        for (size_t i = 0; i < estado->quantidadeJogadores; i++) {
            if (estado->jogadores[i].team == estado->equipeMaoOnze) {
                for (size_t j = 0; j < CARDS_PER_PLAYER; j++) {
                    if (estado->jogadores[i].hand[j] != 0) {
                        wprintf(L"Jogador %zu, carta %zu: ",
                                i + 1, j + 1);
                        imprimirCarta(estado->jogadores[i].hand[j]);
                        wprintf(L"\n");
                    }
                }
            }
        }

        int escolha;
        wprintf(L"A equipe quer jogar a mao?\n");
        wprintf(L"1: Sim.\n");
        wprintf(L"2: Recusar (a partida termina).\n");
        for (;;) {
            if (!lerInteiro(L"Escolha: ", &escolha)) {
                return 0;
            }
            if (escolha == 1) {
                comando->acao = ACAO_ACEITAR_MAO_ONZE;
                return 1;
            }
            if (escolha == 2) {
                comando->acao = ACAO_RECUSAR_MAO_ONZE;
                return 1;
            }
            wprintf(L"Opcao invalida.\n");
        }
    }

    if (estado->numeroRodada < 1 ||
        estado->numeroRodada > 3 ||
        estado->maoEncerrada ||
        estado->jogadasNaVaza >= estado->quantidadeJogadores) {
        return 0;
    }

    wprintf(L"Vez do jogador %zu.\n", estado->jogadorDaVez + 1);
    if (estado->maoDeFerro) {
        wprintf(L"Mao de ferro: escolha sem ver as cartas.\n");
    }

    if (estado->trucoPendente) {
        int podeAumentar = proximoValorAposta(estado->valorSolicitado) != 0;
        int escolha;

        wprintf(L"O que quer fazer?\n");
        wprintf(L"1: Aceitar o truco.\n");
        wprintf(L"2: Correr.\n");
        if (podeAumentar) {
            wprintf(L"3: Aumentar a aposta.\n");
        }

        for (;;) {
            if (!lerInteiro(L"Escolha: ", &escolha)) {
                return 0;
            }
            if (escolha == 1) {
                comando->acao = ACAO_ACEITAR_TRUCO;
                break;
            }
            if (escolha == 2) {
                comando->acao = ACAO_CORRER;
                break;
            }
            if (escolha == 3 && podeAumentar) {
                comando->acao = ACAO_AUMENTAR_TRUCO;
                break;
            }
            wprintf(L"Opcao invalida.\n");
        }
    } else {
        int podePedir = !estado->maoDeFerro &&
                        estado->numeroRodada > 1 &&
                        proximoValorAposta(estado->valorAposta) != 0;
        int escolha;

        wprintf(L"O que quer fazer?\n");
        wprintf(L"1: Jogar uma carta.\n");
        if (podePedir) {
            wprintf(L"2: Pedir truco.\n");
        }
        if (!estado->maoDeFerro && estado->numeroRodada > 1) {
            wprintf(L"3: Esconder uma carta.\n");
        }

        for (;;) {
            if (!lerInteiro(L"Escolha: ", &escolha)) {
                return 0;
            }
            if (escolha == 1) {
                comando->acao = ACAO_JOGAR_CARTA;
                break;
            }
            if (podePedir && escolha == 2) {
                comando->acao = ACAO_PEDIR_TRUCO;
                break;
            }
            if (!estado->maoDeFerro &&
                estado->numeroRodada > 1 &&
                escolha == 3) {
                comando->acao = ACAO_ESCONDER_CARTA;
                break;
            }
            wprintf(L"Opcao invalida.\n");
        }
    }

    if (comando->acao == ACAO_JOGAR_CARTA ||
        comando->acao == ACAO_ESCONDER_CARTA) {
        size_t jogador = estado->jogadorDaVez;
        for (size_t i = 0; i < CARDS_PER_PLAYER; i++) {
            if (estado->jogadores[jogador].hand[i] != 0) {
                if (estado->maoDeFerro) {
                    wprintf(L"%zu: carta fechada\n", i + 1);
                } else {
                    wprintf(L"%zu: ", i + 1);
                    imprimirCarta(estado->jogadores[jogador].hand[i]);
                    wprintf(L"\n");
                }
            }
        }

        for (;;) {
            int posicao;
            if (!lerInteiro(L"Qual carta? Digite a posicao: ", &posicao)) {
                return 0;
            }
            if (posicao >= 1 && posicao <= CARDS_PER_PLAYER &&
                estado->jogadores[jogador].hand[posicao - 1] != 0) {
                comando->posicaoCarta = posicao;
                break;
            }
            wprintf(L"Posicao invalida ou carta ja jogada.\n");
        }
    }

    return 1;
}
#endif

int acaoJogador(EstadoJogo *estado, const ComandoJogador *comando)
{
    if (estado == NULL || comando == NULL ||
        !quantidadeJogadoresValida(estado->quantidadeJogadores) ||
        estado->jogadorDaVez >= estado->quantidadeJogadores ||
        estado->partidaEncerrada) {
        return 0;
    }

    size_t jogador = estado->jogadorDaVez;
    Player *atual = &estado->jogadores[jogador];
    if (atual->team < 0 || atual->team > 1) {
        return 0;
    }

    if (comando->acao == ACAO_ACEITAR_MAO_ONZE) {
        if (!estado->maoOnzePendente ||
            atual->team != estado->equipeMaoOnze) {
            return 0;
        }
        estado->maoOnzePendente = 0;
        estado->jogadorDaVez = estado->jogadorInicioMao;
        return 1;
    }

    if (comando->acao == ACAO_RECUSAR_MAO_ONZE) {
        if (!estado->maoOnzePendente ||
            atual->team != estado->equipeMaoOnze) {
            return 0;
        }
        estado->pontos[1 - estado->equipeMaoOnze]++;
        estado->maoOnzePendente = 0;
        estado->maoEncerrada = 1;
        estado->partidaEncerrada = 1;
        estado->equipeVencedoraPartida = 1 - estado->equipeMaoOnze;
        return 1;
    }

    if (estado->maoOnzePendente) {
        return 0;
    }

    if (estado->numeroRodada < 1 ||
        estado->numeroRodada > 3 ||
        estado->jogadasNaVaza >= estado->quantidadeJogadores ||
        estado->maoEncerrada) {
        return 0;
    }

    if (estado->maoDeFerro &&
        (comando->acao == ACAO_PEDIR_TRUCO ||
         comando->acao == ACAO_AUMENTAR_TRUCO ||
         comando->acao == ACAO_ACEITAR_TRUCO ||
         comando->acao == ACAO_CORRER)) {
        return 0;
    }
    if (estado->maoDeFerro) {
        estado->valorAposta = 1;
    }

    switch (comando->acao) {
        case ACAO_JOGAR_CARTA:
        case ACAO_ESCONDER_CARTA: {
            if (estado->trucoPendente ||
                estado->jogadasNaVaza >= estado->quantidadeJogadores ||
                estado->cartasNaMesa[jogador] != 0 ||
                (estado->maoDeFerro &&
                 comando->acao == ACAO_ESCONDER_CARTA) ||
                (comando->acao == ACAO_ESCONDER_CARTA &&
                 estado->numeroRodada == 1) ||
                comando->posicaoCarta < 1 ||
                comando->posicaoCarta > CARDS_PER_PLAYER ||
                atual->hand[comando->posicaoCarta - 1] == 0) {
                return 0;
            }

            estado->cartasNaMesa[jogador] =
                atual->hand[comando->posicaoCarta - 1];
            estado->cartasEscondidas[jogador] =
                (unsigned char)(comando->acao == ACAO_ESCONDER_CARTA);
            atual->hand[comando->posicaoCarta - 1] = 0;
            estado->jogadasNaVaza++;
            estado->jogadorDaVez =
                (jogador + 1) % estado->quantidadeJogadores;
            return 1;
        }

        case ACAO_PEDIR_TRUCO: {
            int valor = proximoValorAposta(estado->valorAposta);
            if (estado->maoDeFerro || estado->trucoPendente ||
                estado->numeroRodada <= 1 ||
                estado->numeroRodada > 3 ||
                valor == 0) {
                return 0;
            }
            estado->trucoPendente = 1;
            estado->valorSolicitado = valor;
            estado->equipeQuePediu = atual->team;
            estado->jogadorQuePediu = jogador;
            estado->jogadorDaVez =
                (jogador + 1) % estado->quantidadeJogadores;
            return 1;
        }

        case ACAO_ACEITAR_TRUCO:
            if (!estado->trucoPendente ||
                atual->team == estado->equipeQuePediu) {
                return 0;
            }
            estado->valorAposta = estado->valorSolicitado;
            estado->trucoPendente = 0;
            estado->jogadorDaVez = estado->jogadorQuePediu;
            return 1;

        case ACAO_AUMENTAR_TRUCO: {
            int valor = proximoValorAposta(estado->valorSolicitado);
            if (!estado->trucoPendente ||
                atual->team == estado->equipeQuePediu ||
                valor == 0) {
                return 0;
            }
            estado->valorSolicitado = valor;
            estado->equipeQuePediu = atual->team;
            estado->jogadorQuePediu = jogador;
            estado->jogadorDaVez =
                (jogador + 1) % estado->quantidadeJogadores;
            return 1;
        }

        case ACAO_CORRER:
            if (!estado->trucoPendente ||
                atual->team == estado->equipeQuePediu) {
                return 0;
            }
            estado->pontos[estado->equipeQuePediu] += estado->valorAposta;
            estado->equipeVencedoraMao = estado->equipeQuePediu;
            estado->trucoPendente = 0;
            estado->maoEncerrada = 1;
            atualizarSituacaoPartida(estado);
            return 1;

        case ACAO_INVALIDA:
        default:
            return 0;
    }
}

static int vencedorVaza(const EstadoJogo *estado, size_t *jogadorVencedor)
{
    int maiorCarta = 0;
    int equipesNoTopo = 0;
    *jogadorVencedor = 0;

    for (size_t i = 0; i < estado->quantidadeJogadores; i++) {
        int carta = estado->cartasNaMesa[i];
        int equipe = estado->jogadores[i].team;
        if (!cartaValida(carta) || equipe < 0 || equipe > 1) {
            return -2;
        }

        if (maiorCarta == 0) {
            maiorCarta = carta;
            equipesNoTopo = 1 << equipe;
            *jogadorVencedor = i;
            continue;
        }

        int comparacao = compararCartas(carta, maiorCarta, estado->vira);
        if (comparacao > 0) {
            maiorCarta = carta;
            equipesNoTopo = 1 << equipe;
            *jogadorVencedor = i;
        } else if (comparacao == 0) {
            equipesNoTopo |= 1 << equipe;
        }
    }

    if (equipesNoTopo == 3) {
        return -1;
    }
    return equipesNoTopo == 1 ? 0 : 1;
}

/* Retorna 0 em erro, 1 se continua, 2 se a mao acabou, 3 se a partida acabou. */
int verificarPartida(EstadoJogo *estado)
{
    if (estado == NULL ||
        !quantidadeJogadoresValida(estado->quantidadeJogadores) ||
        estado->numeroRodada < 1 ||
        estado->numeroRodada > 3 ||
        !cartaValida(estado->vira) ||
        estado->jogadasNaVaza != estado->quantidadeJogadores ||
        estado->trucoPendente ||
        estado->maoEncerrada ||
        estado->partidaEncerrada) {
        return 0;
    }

    size_t jogadorVencedor;
    int equipeVencedoraVaza = vencedorVaza(estado, &jogadorVencedor);
    if (equipeVencedoraVaza == -2) {
        return 0;
    }

    if (estado->numeroRodada == 1) {
        estado->vencedorPrimeiraVaza = equipeVencedoraVaza;
    }

    if (equipeVencedoraVaza < 0) {
        estado->vazasGanhas[0]++;
        estado->vazasGanhas[1]++;
    } else {
        estado->vazasGanhas[equipeVencedoraVaza]++;
        estado->jogadorDaVez = jogadorVencedor;
    }

    int equipeVencedoraMao = -1;
    if (estado->numeroRodada < 3) {
        if (estado->vazasGanhas[0] >= 2 &&
            estado->vazasGanhas[1] < 2) {
            equipeVencedoraMao = 0;
        } else if (estado->vazasGanhas[1] >= 2 &&
                   estado->vazasGanhas[0] < 2) {
            equipeVencedoraMao = 1;
        }
    } else if (estado->vazasGanhas[0] != estado->vazasGanhas[1]) {
        equipeVencedoraMao =
            estado->vazasGanhas[0] > estado->vazasGanhas[1] ? 0 : 1;
    } else {
        equipeVencedoraMao = estado->vencedorPrimeiraVaza;
    }

    if (equipeVencedoraMao >= 0) {
        estado->equipeVencedoraMao = equipeVencedoraMao;
        estado->pontos[equipeVencedoraMao] +=
            estado->maoDeFerro ? 1 : estado->valorAposta;
        estado->maoEncerrada = 1;
    } else if (estado->numeroRodada == 3) {
        estado->equipeVencedoraMao = -1;
        estado->maoEncerrada = 1;
    }

    if (estado->maoEncerrada) {
        estado->trucoPendente = 0;
        atualizarSituacaoPartida(estado);
        if (estado->partidaEncerrada) {
            return 3;
        }
        return 2;
    }

    estado->numeroRodada++;

    for (size_t i = 0; i < estado->quantidadeJogadores; i++) {
        estado->cartasNaMesa[i] = 0;
        estado->cartasEscondidas[i] = 0;
    }
    estado->jogadasNaVaza = 0;
    return 1;
}

#ifndef TRUCO_ENGINE_ONLY
int main(void)
{
    _setmode(_fileno(stdout), _O_U16TEXT);
    _setmode(_fileno(stderr), _O_U16TEXT);

    const int cartas[DECK_SIZE] = {
        11, 12, 13, 14, 21, 22, 23, 24, 31, 32,
        33, 34, 41, 42, 43, 44, 51, 52, 53, 54,
        61, 62, 63, 64, 71, 72, 73, 74, 81, 82,
        83, 84, 91, 92, 93, 94, 101, 102, 103, 104
    };
    EstadoJogo estado = {0};
    int cartasSorteadas[CARDS_PER_PLAYER * MAX_PLAYERS + 1];
    int quantidadeJogadores;

    do {
        if (!lerInteiro(L"Numero de jogadores (2, 4 ou 6): ",
                        &quantidadeJogadores)) {
            return EXIT_FAILURE;
        }
        if (quantidadeJogadores != 2 &&
            quantidadeJogadores != 4 &&
            quantidadeJogadores != 6) {
            wprintf(L"Escolha 2, 4 ou 6 jogadores.\n");
        }
    } while (quantidadeJogadores != 2 &&
             quantidadeJogadores != 4 &&
             quantidadeJogadores != 6);

    estado.quantidadeJogadores = (size_t)quantidadeJogadores;
    estado.jogadorInicioProximaMao = 0;
    if (!separarTimes(estado.jogadores, estado.quantidadeJogadores)) {
        fwprintf(stderr, L"Nao foi possivel separar os times.\n");
        return EXIT_FAILURE;
    }

    srand((unsigned)time(NULL));
    size_t numeroMao = 1;
    while (!estado.partidaEncerrada) {
        if (!sortear(cartas, DECK_SIZE, quantidadeJogadores,
                     cartasSorteadas)) {
            fwprintf(stderr, L"Nao foi possivel sortear as cartas.\n");
            return EXIT_FAILURE;
        }

        for (size_t cartaDaMao = 0; cartaDaMao < CARDS_PER_PLAYER; cartaDaMao++) {
            for (size_t jogador = 0;
                 jogador < estado.quantidadeJogadores;
                 jogador++) {
                size_t indiceSorteada =
                    1 + cartaDaMao * estado.quantidadeJogadores + jogador;
                estado.jogadores[jogador].hand[cartaDaMao] =
                    cartasSorteadas[indiceSorteada];
            }
        }

        if (!iniciarMao(&estado, cartasSorteadas[0])) {
            fwprintf(stderr, L"Nao foi possivel iniciar a mao.\n");
            return EXIT_FAILURE;
        }

        wprintf(L"\nMao %zu | Placar: Branco %d - %d Preto\n",
                numeroMao, estado.pontos[0], estado.pontos[1]);
        wprintf(L"Vira: ");
        imprimirCarta(estado.vira);
        wprintf(L"\n");
        if (estado.maoDeFerro) {
            wprintf(L"Mao de ferro: cartas fechadas, sem truco, valendo 1 ponto.\n");
        }

        while (!estado.maoEncerrada && !estado.partidaEncerrada) {
            ComandoJogador comando;
            if (!escolhaJogador(&estado, &comando)) {
                fwprintf(stderr, L"Nao foi possivel obter a acao do jogador.\n");
                return EXIT_FAILURE;
            }

            size_t jogadorAtuando = estado.jogadorDaVez;
            int equipeAtuando = estado.jogadores[jogadorAtuando].team;
            if (!acaoJogador(&estado, &comando)) {
                fwprintf(stderr, L"A acao escolhida nao e valida neste estado.\n");
                return EXIT_FAILURE;
            }

            switch (comando.acao) {
                case ACAO_JOGAR_CARTA:
                case ACAO_ESCONDER_CARTA: {
                    int carta = estado.cartasNaMesa[jogadorAtuando];
                    if (estado.cartasEscondidas[jogadorAtuando]) {
                        wprintf(L"Jogador %zu jogou uma carta escondida.\n",
                                jogadorAtuando + 1);
                    } else {
                        wprintf(L"Jogador %zu jogou ", jogadorAtuando + 1);
                        imprimirCarta(carta);
                        wprintf(L"\n");
                    }

                    if (estado.jogadasNaVaza ==
                        estado.quantidadeJogadores) {
                        size_t jogadorVencedor;
                        int equipeVencedoraVaza =
                            vencedorVaza(&estado, &jogadorVencedor);
                        if (equipeVencedoraVaza == -2) {
                            fwprintf(stderr, L"Nao foi possivel comparar as cartas.\n");
                            return EXIT_FAILURE;
                        }

                        wprintf(L"Resultado da vaza %d: ",
                                estado.numeroRodada);
                        if (equipeVencedoraVaza == -1) {
                            wprintf(L"empate.\n");
                        } else {
                            wprintf(L"Equipe %hs venceu.\n",
                                    equipeVencedoraVaza == 0
                                        ? "Branco" : "Preto");
                        }
                        for (size_t i = 0;
                             i < estado.quantidadeJogadores;
                             i++) {
                            if (estado.cartasEscondidas[i]) {
                                wprintf(L"A carta escondida do jogador %zu era ",
                                        i + 1);
                                imprimirCarta(estado.cartasNaMesa[i]);
                                wprintf(L"\n");
                            }
                        }

                        int resultado = verificarPartida(&estado);
                        if (resultado == 0) {
                            fwprintf(stderr, L"Nao foi possivel verificar a partida.\n");
                            return EXIT_FAILURE;
                        }
                        if (resultado == 1) {
                            wprintf(L"Jogador %zu comeca a proxima vaza.\n",
                                    estado.jogadorDaVez + 1);
                        }
                    }
                    break;
                }

                case ACAO_PEDIR_TRUCO:
                case ACAO_AUMENTAR_TRUCO:
                    wprintf(L"Equipe %hs pediu %d pontos.\n",
                            equipeAtuando == 0 ? "Branco" : "Preto",
                            estado.valorSolicitado);
                    break;

                case ACAO_ACEITAR_TRUCO:
                    wprintf(L"Truco aceito. A mao vale %d pontos.\n",
                            estado.valorAposta);
                    break;

                case ACAO_CORRER:
                    wprintf(L"Equipe %hs correu. Equipe %hs recebe %d ponto(s).\n",
                            equipeAtuando == 0 ? "Branco" : "Preto",
                            estado.equipeQuePediu == 0 ? "Branco" : "Preto",
                            estado.valorAposta);
                    break;

                case ACAO_ACEITAR_MAO_ONZE:
                    wprintf(L"A equipe decidiu jogar a mao de onze.\n");
                    break;

                case ACAO_RECUSAR_MAO_ONZE:
                    wprintf(L"A equipe recusou. Equipe %hs vence a partida.\n",
                            estado.equipeVencedoraPartida == 0
                                ? "Branco" : "Preto");
                    break;

                case ACAO_INVALIDA:
                default:
                    fwprintf(stderr, L"Acao inesperada.\n");
                    return EXIT_FAILURE;
            }
        }

        if (estado.maoEncerrada &&
            (!estado.partidaEncerrada ||
             estado.equipeVencedoraMao >= 0)) {
            if (estado.equipeVencedoraMao >= 0) {
                wprintf(L"Equipe %hs venceu a mao.\n",
                        estado.equipeVencedoraMao == 0
                            ? "Branco" : "Preto");
            } else {
                wprintf(L"A mao terminou empatada; nenhum time pontuou.\n");
            }
            wprintf(L"Placar: Branco %d - %d Preto\n",
                    estado.pontos[0], estado.pontos[1]);
        }
        numeroMao++;
    }

    wprintf(L"\nPartida encerrada. Vencedor: Equipe %hs.\n",
            estado.equipeVencedoraPartida == 0 ? "Branco" : "Preto");
    wprintf(L"Placar final: Branco %d - %d Preto\n",
            estado.pontos[0], estado.pontos[1]);
    return EXIT_SUCCESS;
}
#endif
