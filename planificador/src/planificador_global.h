#ifndef PLANIFICADOR_GLOBAL_H_
#define PLANIFICADOR_GLOBAL_H_

#include <commons/log.h>
#include <commons/config.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

extern t_log* logger;
extern t_config* config;
extern int socket_placa;
extern int socket_storage;

void iniciar_logger_config(char* path_config);
void finalizar_planificador(void);

#endif