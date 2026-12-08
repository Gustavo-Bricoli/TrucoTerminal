#include "conversor_naipe.h"

void alocar_carta_traduzida(wchar_t carta[5], int valor_carta)
{
    int rank = valor_carta / 10;
    int suit = valor_carta % 10;

    if (carta == NULL || rank < 1 || rank > 10 || suit < 1 || suit > 4) {
        if (carta != NULL) {
            carta[0] = L'?';
            carta[1] = L'?';
            carta[2] = L'\0';
        }
        return;
    }

    switch (rank) {
        case 1: carta[0] = L'4'; break;
        case 2: carta[0] = L'5'; break;
        case 3: carta[0] = L'6'; break;
        case 4: carta[0] = L'7'; break;
        case 5: carta[0] = L'Q'; break;
        case 6: carta[0] = L'J'; break;
        case 7: carta[0] = L'K'; break;
        case 8: carta[0] = L'A'; break;
        case 9: carta[0] = L'2'; break;
        case 10: carta[0] = L'3'; break;
    }

    switch (suit) {
        case 1: carta[1] = L'♦'; break;
        case 2: carta[1] = L'♠'; break;
        case 3: carta[1] = L'♥'; break;
        case 4: carta[1] = L'♣'; break;
    }
    carta[2] = L'\0';
}
