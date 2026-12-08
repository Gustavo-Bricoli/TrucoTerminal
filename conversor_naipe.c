#include <stdio.h>
#include <fcntl.h>
#include <io.h>

static void alocar_carta_traduzida(wchar_t retorno_carta[5], int valor_carta) {
    // ♠ (spade), ♥ (heart), ♦ (diamond), ♣ (club)

    int comeco = valor_carta/10;

    if (comeco >= 9) {
        if (comeco == 9) retorno_carta[0] = '2';
        else retorno_carta[0] = '3';
    }
    else {
        if (comeco >= 5 && comeco <= 8) {
            switch (comeco) {
                case 5:
                    retorno_carta[0] = 'Q';
                    break;
                case 6:
                    retorno_carta[0] = 'J';
                    break;
                case 7:
                    retorno_carta[0] = 'K';
                    break;
                case 8:
                    retorno_carta[0] = 'A';
                    break;
            }
        }
        else {
            retorno_carta[0] = (comeco+3) + L'0';
        }
    }

    int fim = valor_carta%10;

    switch(fim) {
        case 1:
            retorno_carta[1] = L'♦';
            break;
        case 2:
            retorno_carta[1] = L'♠';
            break;
        case 3:
            retorno_carta[1] = L'♥';
            break;
        case 4:
            retorno_carta[1] = L'♣';
            break;
    }

    retorno_carta[2] = L'\0';

}

int traduzir_carta(int num) {
    _setmode(_fileno(stdout), _O_U16TEXT);

    wchar_t memoria_carta[5];
    alocar_carta_traduzida(memoria_carta, num);

    wprintf(L"Resultado: %ls\n", memoria_carta);
    return 0;
}

int main(void) {
    traduzir_carta(62); // 62 = J♠
    return 0;
}

// debug function
/* int main(void) {
    for (int i = 10; i<=100; i+=10) {
        for (int j = 1; j<=4; j++) {
            traduzir_carta(i+j);
        }
    }
    return 0;
} */