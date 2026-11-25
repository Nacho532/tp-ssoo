#ifndef PLANIFICADOR_GLOBAL_H_
#define PLANIFICADOR_GLOBAL_H_

#include <commons/log.h>
#include <commons/config.h>
#include <commons/collections/list.h>
#include <commons/temporal.h>
#include <commons/string.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdatomic.h>
#include <string.h>
#include <pthread.h>
#include <semaphore.h>
#include <utils/conexion.h>
#include <planificador.h>

//logger y config
extern t_log* logger;
extern t_config* config;

//sockets con placa y storage
extern int socket_placa;
extern int socket_storage;

//sockets de escucha
extern int fd_escucha_dispatch;
extern int fd_escucha_interrupt;

//Jobs admitidos y no finalizados (grado de multiprogramación). Se accede con __atomic_*
extern int32_t jobs_en_memoria;

//colas de estados
extern t_list* cola_new;
extern t_list* cola_ready;
extern t_list* cola_exec;
extern t_list* cola_blocked;

// Lista de CPUs conectadas
extern t_list* cpu_list;

// Mutex
extern sem_t mutex_new;
extern sem_t mutex_ready;
extern sem_t mutex_exec;
extern sem_t mutex_blocked;
extern sem_t mutex_cpu_list;
extern sem_t mutex_placa;
extern sem_t mutex_storage;

// Semáforos
extern sem_t sem_corto_plazo;
extern sem_t sem_largo_plazo;

// Flag de vida
extern atomic_bool inicio_modulo;

void iniciar_logger_config(char* path_config);
void finalizar_planificador(void);


#endif