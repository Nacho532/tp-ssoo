#ifndef PLANIFICADOR_TO_PLACA_H_
#define PLANIFICADOR_TO_PLACA_H_

#include "planificador_global.h"

int conectar_con_placa(void);
void enviar_crear_job_a_placa(int32_t jid, char* path);

#endif