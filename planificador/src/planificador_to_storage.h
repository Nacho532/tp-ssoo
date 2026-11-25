#ifndef PLANIFICADOR_TO_STORAGE_H_
#define PLANIFICADOR_TO_STORAGE_H_

#include "planificador_global.h"
#include <utils/estructuras.h>

int conectar_con_storage(void);

t_resultado_storage storage_guardar_checkpoint(char* nombre, void* contenido, uint32_t tamanio);
// Si devuelve STORAGE_OK, *contenido queda reservado y lo libera quien llama
t_resultado_storage storage_cargar_checkpoint(char* nombre, void** contenido, uint32_t* tamanio);
t_resultado_storage storage_eliminar_checkpoint(char* nombre);

#endif