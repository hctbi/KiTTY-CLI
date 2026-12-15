#ifndef KITTY_SYNTAX_H
    #define KITTY_SYNTAX_H

    #include "putty.h"

    /* Estrutura para representar uma regra de destaque */
    typedef struct {
        const char *keyword;        /* Palavra a ser destacada (ex: "ERROR") */
        int len;                    /* Comprimento da palavra */
        unsigned long color;        /* Cor do PuTTY (ex: OSC4_COLOUR_red_bold) */
        bool bold;                  /* Se deve aplicar negrito */
    } SyntaxKeyword;

     /* Declaração prévia da estrutura de caractere do PuTTY */
    typedef struct termchar termchar;

    /* Função principal chamada pelo motor de desenho do terminal */
    
    void kitty_syntax_highlight(termchar *line, int cols);
    /* Função principal chamada pelo motor de desenho do terminal */
    void kitty_syntax_highlight(termchar *line, int cols);

    #endif /* KITTY_SYNTAX_H */