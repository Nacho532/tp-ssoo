#ifndef PLACA_GLOBAL_H_
#define PLACA_GLOBAL_H_

#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <commons/log.h>
#include <commons/config.h>
#include <commons/string.h>
#include <commons/collections/dictionary.h>
#include <commons/collections/list.h>
#include <pthread.h>

typedef struct {
    uint32_t pagina;
    int32_t marco;
    bool presente;
    bool asignada;
    bool modificada;
    bool lockeada;
    uint64_t ultimo_acceso;
    uint32_t pagina_offload;
} t_pagina_placa;

typedef struct {
    uint32_t inicio;
    uint32_t paginas;
} t_reserva_placa;

typedef struct {
    int32_t jid;
    uint32_t paginas_totales;
    t_list* paginas;
    t_list* reservas;
    uint32_t proxima_direccion;
    uint32_t proximo_offload;
} t_job_placa;

typedef struct {
    int32_t jid;
    uint32_t pagina;
    bool ocupado;
} t_marco_placa;

typedef enum {
    ACCESO_MEMORIA_OK,
    ACCESO_MEMORIA_PAGE_FAULT,
    ACCESO_MEMORIA_INVALIDO,
    ACCESO_MEMORIA_ERROR
} t_resultado_acceso_memoria;

/*
 * Estos códigos fueron agregados al contrato después de la versión actual de
 * utils. Se mantienen al final de t_operacion para interoperar sin tocar otros
 * módulos en esta rama.
 */
#define PLACA_OP_PEDIR_TAM_PAGINA 27
#define PLACA_OP_DESLOCKEAR_PAGINAS 28

extern t_log* logger;
extern t_config* config;
extern t_dictionary* memoria_instrucciones;
extern t_dictionary* jobs_placa;
extern t_marco_placa* marcos_placa;
extern uint32_t cantidad_marcos_placa;
extern pthread_mutex_t mutex_memoria_placa;

void iniciar_logger_config(char* path_config);
void inicializar_estructuras_placa(void);
void finalizar_placa(void);
void inicializar_memoria_placa(void);
void finalizar_memoria_placa(void);
void destruir_job_placa(void* elemento);

bool crear_job_memoria(int32_t jid);
bool terminar_job_memoria(int32_t jid);
int32_t asignar_espacio_memoria(int32_t jid, uint32_t tamanio);
bool liberar_espacio_memoria(int32_t jid, uint32_t direccion);
int32_t consultar_marco_memoria(int32_t jid, uint32_t pagina);
bool cargar_pagina_memoria(int32_t jid, uint32_t pagina);
bool desbloquear_paginas_memoria(int32_t jid);
bool leer_memoria(int32_t jid, uint32_t direccion, uint32_t tamanio, void* destino);
bool escribir_memoria(int32_t jid, uint32_t direccion, uint32_t tamanio, const void* origen);
t_resultado_acceso_memoria leer_memoria_resultado(int32_t jid, uint32_t direccion, uint32_t tamanio, void* destino);
t_resultado_acceso_memoria escribir_memoria_resultado(int32_t jid, uint32_t direccion, uint32_t tamanio, const void* origen);
bool leer_memoria_fisica(int32_t jid, uint32_t direccion_fisica, uint32_t tamanio, void* destino);
bool escribir_memoria_fisica(int32_t jid, uint32_t direccion_fisica, uint32_t tamanio, const void* origen);
uint32_t cantidad_paginas_job(int32_t jid);
void imprimir_info_memoria(void);
void imprimir_tls_memoria(void);

#endif