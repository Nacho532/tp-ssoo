#ifndef CICLO_INSTRUCCION_H_
#define CICLO_INSTRUCCION_H_

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <utils/paquete.h>
#include <utils/buffer.h>
#include <utils/estructuras.h>

#include "core_global.h"

//char* fetch(uint32_t jid, uint32_t pc);

void ejecutar_exit(
    uint32_t jid,
    t_contexto* contexto
);

#endif
