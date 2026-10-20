#ifndef PLACA_OFFLOAD_H_
#define PLACA_OFFLOAD_H_

#include <stdbool.h>
#include <stdint.h>

bool inicializar_offload_placa(void);
void finalizar_offload_placa(void);
bool leer_pagina_offload(uint32_t pagina_offload, void* destino);
bool escribir_pagina_offload(uint32_t pagina_offload, const void* origen);

#endif
