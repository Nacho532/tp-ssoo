#ifndef LOADER_SERVICE_H_
#define LOADER_SERVICE_H_

#include "planificador.h"
#include <semaphore.h>

typedef struct {
    uint32_t direccion_fisica;
    uint32_t tamanio;
} t_tramo_fisico;

typedef struct {
    char* nombre_archivo;
    uint32_t tamanio_total;
    uint32_t cantidad_tramos;
    t_tramo_fisico* tramos;
} t_solicitud_load_batch;

typedef struct {
    int32_t jid;
    t_solicitud_load_batch solicitud;
} t_pedido_load_batch;

void loader_iniciar(void);
void loader_encolar(int32_t jid, t_buffer* buffer);
void loader_detener(void);
void loader_finalizar(void);

#endif