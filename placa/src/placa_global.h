#ifndef PLACA_GLOBAL_H_
#define PLACA_GLOBAL_H_

#include <commons/log.h>
#include <commons/config.h>
#include <commons/string.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdio.h>

extern t_log* logger;
extern t_config* config;

void iniciar_logger_config(char* path_config);
void finalizar_placa(void);

#endif /* PLACA_GLOBAL_H_ */