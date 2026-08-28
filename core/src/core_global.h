#ifndef CORE_GLOBAL_H_
#define CORE_GLOBAL_H_

#include <commons/log.h>
#include <commons/config.h>
#include <commons/string.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdio.h>

extern t_log* logger;
extern t_config* config;
extern char* id_core;
extern int socket_planificador;
extern int socket_placa;

void iniciar_logger_config(char* path_config, char* identificador);
void finalizar_core(void);

#endif /* CORE_GLOBAL_H_ */