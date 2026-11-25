#ifndef LOGGER_SERVICE_H_
#define LOGGER_SERVICE_H_

#include <stdint.h>
#include <commons/collections/list.h>
#include <utils/buffer.h>
#include <semaphore.h>

typedef struct {
    uint32_t direccion_fisica;
    uint32_t tamanio;
} t_tramo_logger;

typedef struct {
    int32_t jid;
    uint32_t tamanio_total;
    int32_t cantidad_tramos;
    t_tramo_logger* tramos;
} t_solicitud_logger;

extern t_list* cola_logger_service;
extern sem_t semaforo_logger_service;
extern sem_t mutex_cola_logger_service;

void logger_service_iniciar(void);
void logger_encolar(int32_t jid, t_buffer* buffer);
void* logger_procesar_pedidos(void* arg);
void logger_service_detener(void);
void logger_service_finalizar(void);

#endif