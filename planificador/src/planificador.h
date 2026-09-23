#ifndef PLANIFICADOR_H_
#define PLANIFICADOR_H_

#include "planificador_global.h"
#include "planificador_to_placa.h"
#include "planificador_to_storage.h"
#include "planificador_to_core.h"
#include <utils/conexion.h>
#include <pthread.h>
#include <utils/estructuras.h>
#include <stdio.h>
#include <stdlib.h>

extern int contadorJID=0;

//queues
t_list *cola_new;
t_list *cola_ready;
t_list *cola_exec;
t_list *cola_blocked;

//planificadores
void corto_plazo();
void planificar_fifo_corto_plazo();
void planificar_rr_corto_plazo();
void planificar_hrrn_corto_plazo();

#endif /* PLANIFICADOR_H_ */