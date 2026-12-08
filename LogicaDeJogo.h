#ifndef LOGICA_DE_JOGO_H
#define LOGICA_DE_JOGO_H

#include <stddef.h>

#define DECK_SIZE 40
#define CARDS_PER_PLAYER 3
#define MAX_PLAYERS 6
#define PONTOS_PARA_VENCER 12

typedef struct {
    char name[32];
    int team;
    int hand[CARDS_PER_PLAYER];
} Player;

typedef enum {
    ACAO_INVALIDA = 0,
    ACAO_JOGAR_CARTA,
    ACAO_PEDIR_TRUCO,
    ACAO_ESCONDER_CARTA,
    ACAO_CORRER,
    ACAO_ACEITAR_TRUCO,
    ACAO_AUMENTAR_TRUCO,
    ACAO_ACEITAR_MAO_ONZE,
    ACAO_RECUSAR_MAO_ONZE
} AcaoJogador;

typedef struct {
    AcaoJogador acao;
    int posicaoCarta;
} ComandoJogador;

typedef struct {
    Player jogadores[MAX_PLAYERS];
    size_t quantidadeJogadores;
    size_t jogadorDaVez;
    size_t jogadorInicioMao;
    size_t jogadorInicioProximaMao;
    int numeroRodada;
    int vira;
    int valorAposta;
    int valorSolicitado;
    int equipeQuePediu;
    size_t jogadorQuePediu;
    int trucoPendente;
    int pontos[2];
    int vazasGanhas[2];
    int vencedorPrimeiraVaza;
    int equipeVencedoraMao;
    int maoDeFerro;
    int maoOnzePendente;
    int equipeMaoOnze;
    int partidaEncerrada;
    int equipeVencedoraPartida;
    int cartasNaMesa[MAX_PLAYERS];
    unsigned char cartasEscondidas[MAX_PLAYERS];
    size_t jogadasNaVaza;
    int maoEncerrada;
} EstadoJogo;

size_t alocarMemoria(int players);
int sortear(const int cartas[], size_t quantidadeCartas,
            int players, int cartasSorteadas[]);
int separarTimes(Player jogadores[], size_t quantidadeJogadores);
int iniciarMao(EstadoJogo *estado, int vira);
int acaoJogador(EstadoJogo *estado, const ComandoJogador *comando);
int verificarPartida(EstadoJogo *estado);
void formatarCarta(int carta, char *buffer, size_t capacidade);

#endif
