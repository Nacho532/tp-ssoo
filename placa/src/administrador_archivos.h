#ifndef ADMINISTRADOR_ARCHIVOS_H_
#define ADMINISTRADOR_ARCHIVOS_H_

#include "placa_global.h"
#include <commons/collections/list.h>

void crear_memoria_instrucciones_job(int jid, char* nombre_archivo);
char* obtener_instruccion(int jid, int pc);

#endif