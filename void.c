/* 
 * Devrait etre vide en temps normal
 * Sert juste a reussir la compilation en phase de debug
 */

#include <stdlib.h>
#include "putty.h"
#ifdef MOD_PERSO

#endif 

 #include <stdio.h>
    #include <stdlib.h>

    /* Ponte de compatibilidade UCRT para bibliotecas antigas (MSVCRT) */
    static FILE * __cdecl _compat_iob_func(void) {
        static FILE streams[3];
        streams[0] = *stdin;
        streams[1] = *stdout;
        streams[2] = *stderr;
        return _iob;
    }
    typedef FILE * (__cdecl *iob_func_t)(void);
    iob_func_t __imp___iob_func = _compat_iob_func;

    static int _compat_mb_cur_max = 2;
    int * __imp___mb_cur_max = &_compat_mb_cur_max;
