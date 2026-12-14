#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <string.h>
#ifndef _WIN32
#include <regex.h>
#endif
#include "putty.h"
#include "terminal.h"
#include "kitty_syntax.h"

/* Protótipo para o compilador conhecer a função antes de usá-la */
void highlight_cisco_ports(termchar *line, int cols);

/* Tabela de palavras-chave padrão (estilo MobaXterm) */
static const SyntaxKeyword default_rules[] = {
    /* Erros - Vermelho*/
    { "ERROR",    5, OSC4_COLOUR_red_bold,     true },
    { "down",    4, OSC4_COLOUR_red,     true },
    { "FATAL",    5, OSC4_COLOUR_red_bold,     true },
    { "FAILED",   6, OSC4_COLOUR_red_bold,     true },
    { "CRITICAL", 8, OSC4_COLOUR_red_bold,     true },
    { "err-disabled", 12, OSC4_COLOUR_red,     true },
    { "disabled", 8, OSC4_COLOUR_red,     true },

    /* Alertas - Amarelo*/
    { "WARNING",  7, OSC4_COLOUR_yellow_bold,  true },
    { "WARN",     4, OSC4_COLOUR_yellow_bold,  true },
    { "notconnect",     10, OSC4_COLOUR_yellow,  true },

    /* Sucesso - Verde*/
    { "SUCCESS",  7, OSC4_COLOUR_green,   true },
    { "PASSED",   6, OSC4_COLOUR_green,   true },
    { "OK",       2, OSC4_COLOUR_green,   true },
    { "up",       2, OSC4_COLOUR_green,   true },
    { "connected",       9, OSC4_COLOUR_green,   true },

    /* Informações - Ciano brilhante */
    { "INFO",     4, OSC4_COLOUR_cyan_bold,    false },

    /* Status de portas - varias */

    { "trunk",     5, OSC4_COLOUR_magenta,    false },
};

static inline bool is_word_char(char c) {
        return isalnum((unsigned char)c) || c == '_';
    }

#define NUM_DEFAULT_RULES (sizeof(default_rules) / sizeof(default_rules[0]))

int kitty_syntax_rule_count(void) { return NUM_DEFAULT_RULES+1; }
const char *kitty_syntax_rule_name(int i) {
    return i < NUM_DEFAULT_RULES ? default_rules[i].keyword : "Interfaces Cisco";
}
void kitty_syntax_highlight_mask(termchar *line, int cols, unsigned disabled)
{
    int j, r, k;

    for (r = 0; r < NUM_DEFAULT_RULES; r++) {
        if(disabled & (1u << r)) continue;
        const SyntaxKeyword *rule = &default_rules[r];

        /* Varre cada coluna da linha procurando a palavra */
        for (j = 0; j + rule->len <= cols; j++) {
            
            /* 1. Verifica se a palavra está isolada (Word Boundary) */
            bool boundary_before = (j == 0) || !is_word_char((char)(line[j - 1].chr & 0xFF));
            bool boundary_after  = (j + rule->len >= cols) || !is_word_char((char)(line[j +
            rule->len].chr & 0xFF));

            /* Se estiver colado em outra letra (ex: o "up" dentro de "Duplex"), pula! */
            if (!boundary_before || !boundary_after) {
                continue;
            }

            bool match = true;
            for (k = 0; k < rule->len; k++) {
                char c = (char)(line[j + k].chr & 0xFF);
                /* Compara em maiúsculo (case-insensitive: pega ERROR, Error e error!) */
                if (toupper((unsigned char)c) != toupper((unsigned char)rule->keyword[k])) {
                    match = false;
                    break;
                }
            }

            if (match) {
                /* Aplica as cores nas células correspondentes */
                for (k = 0; k < rule->len; k++) {
                    line[j + k].attr &= ~ATTR_FGMASK;
                    line[j + k].attr |= (rule->color << ATTR_FGSHIFT);
                    if (rule->bold) {
                        line[j + k].attr |= ATTR_BOLD;
                    }
                    line[j + k].truecolour.fg = optionalrgb_none;
                }
                /* Pula para o final da palavra encontrada */
                j += rule->len - 1;
            }
        }
    }
    /* Executa o realce das portas Cisco na linha atual */
    if(!(disabled & (1u << NUM_DEFAULT_RULES))) highlight_cisco_ports(line, cols);
}

void kitty_syntax_highlight(termchar *line, int cols) {
    kitty_syntax_highlight_mask(line, cols, 0);
}


/* Função para destacar portas Cisco em Azul Claro (Ciano) */
void highlight_cisco_ports(termchar *line, int cols)
{
#ifdef _WIN32
    /* Equivalent to (Gi|GigabitEthernet|Fa|FastEthernet|Ten|Twe|Te|Eth)[0-9]+(/[0-9]+)+ (case-insensitive) */
    static const char *const prefixes[] = {
        "GigabitEthernet", "FastEthernet", "Ten", "Twe", "Eth", "Gi", "Fa", "Te"
    };
    int max_len = (cols < 511) ? cols : 511;
    for (int pos = 0; pos < max_len; ) {
        int matched_prefix = 0;
        for (size_t p = 0; p < sizeof(prefixes) / sizeof(prefixes[0]); p++) {
            const char *pref = prefixes[p];
            int plen = (int)strlen(pref);
            if (pos + plen >= max_len) continue;
            int ok = 1;
            for (int k = 0; k < plen; k++) {
                char c = (char)(line[pos + k].chr & 0xFF);
                if (tolower((unsigned char)c) != tolower((unsigned char)pref[k])) { ok = 0; break; }
            }
            if (ok) { matched_prefix = plen; break; }
        }
        if (!matched_prefix) { pos++; continue; }
        int cur = pos + matched_prefix;
        int d1 = 0;
        while (cur < max_len && isdigit((unsigned char)(line[cur].chr & 0xFF))) { cur++; d1++; }
        if (!d1) { pos++; continue; }
        int slashes = 0;
        while (cur < max_len && (char)(line[cur].chr & 0xFF) == '/') {
            int next = cur + 1, d2 = 0;
            while (next < max_len && isdigit((unsigned char)(line[next].chr & 0xFF))) { next++; d2++; }
            if (!d2) break;
            cur = next;
            slashes++;
        }
        if (!slashes) { pos++; continue; }
        for (int k = pos; k < cur; k++) {
            line[k].attr &= ~ATTR_FGMASK;
            line[k].attr |= (OSC4_COLOUR_cyan << ATTR_FGSHIFT);
            line[k].attr &= ~ATTR_BOLD;
            line[k].truecolour.fg = optionalrgb_none;
        }
        pos = cur;
    }
#else
    static regex_t regex_cisco;
    static bool regex_compiled = false;

    /* 1. Compila a regex apenas na primeira vez que a função rodar */
    if (!regex_compiled) {
        /* REG_EXTENDED = regex moderna, REG_ICASE = não diferencia maiúsculas de minúsculas */
        regcomp(&regex_cisco, "(Gi|GigabitEthernet|Fa|FastEthernet|Ten|Twe|Te|Eth)[0-9]+(/[0-9]+)+", REG_EXTENDED | REG_ICASE);
        regex_compiled = true;
    }

    /* 2. Extrai o texto da linha atual para uma string C normal */
    char buffer[512];
    int max_len = (cols < 511) ? cols : 511;
    for (int j = 0; j < max_len; j++) {
        buffer[j] = (char)(line[j].chr & 0xFF);
    }
    buffer[max_len] = '\0';

    /* 3. Procura todas as ocorrências de portas Cisco na linha */
    regmatch_t match;
    int offset = 0;

    while (offset < max_len && regexec(&regex_cisco, buffer + offset, 1, &match, 0) == 0) {
        int start = offset + match.rm_so;
        int end   = offset + match.rm_eo;

        /* 4. Pinta cada letra da porta encontrada em AZUL CLARO (Ciano) */
        for (int k = start; k < end; k++) {
            /* Limpa a cor antiga */
            line[k].attr &= ~ATTR_FGMASK;
            /* Aplica Azul Claro (Ciano) */
            line[k].attr |= (OSC4_COLOUR_cyan << ATTR_FGSHIFT);
            /* Garante texto normal (sem negrito) */
            line[k].attr &= ~ATTR_BOLD;
            /* Desativa TrueColor */
            line[k].truecolour.fg = optionalrgb_none;
        }

        /* Avança para procurar se há mais portas na mesma linha */
        offset = end;
    }
#endif
}

    
