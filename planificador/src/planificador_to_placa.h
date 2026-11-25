#ifndef PLANIFICADOR_TO_PLACA_H_
#define PLANIFICADOR_TO_PLACA_H_

#include "planificador_global.h"

int conectar_con_placa(void);
bool placa_crear_job(int32_t jid, char* path);
bool placa_terminar_job(int32_t jid);
bool placa_cargar_pagina(int32_t jid, uint32_t pagina);
bool placa_liberar_memoria(int32_t jid, uint32_t direccion_logica);
bool placa_escribir_memoria(int32_t jid,uint32_t direccion_fisica,uint32_t tamanio,const void* bytes);
bool placa_deslockear_paginas(int32_t jid);
bool placa_leer_memoria(int32_t jid, uint32_t direccion_fisica, uint32_t tamanio, void* destino);

#endif