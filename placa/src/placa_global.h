#ifndef PLACA_GLOBAL_H_
#define PLACA_GLOBAL_H_

#include <stdlib.h>
#include <stdint.h>
#include <stdio.h>
#include <commons/log.h>
#include <commons/config.h>
#include <commons/string.h>
#include <commons/collections/dictionary.h>
#include <commons/collections/list.h>

extern t_log* logger;
extern t_config* config;
extern t_dictionary* memoria_instrucciones;

void iniciar_logger_config(char* path_config);
void inicializar_estructuras_placa(void);
void finalizar_placa(void);

#endif 