#ifndef LABELER_SERVICE_H_
#define LABELER_SERVICE_H_
#include <stdint.h>
#include <commons/collections/list.h>
#include <utils/buffer.h>
#include <semaphore.h>

typedef struct {
    uint32_t direccion_fisica;
    uint32_t tamanio;
} t_tramo_labeler;

typedef struct {
    int32_t jid;
    uint32_t tamanio_total;
    int32_t cantidad_tramos;
    t_tramo_labeler* tramos;
} t_solicitud_labeler;

extern t_list* cola_labeler;
extern sem_t semaforo_labeler;
extern sem_t mutex_cola_labeler;

void labeler_iniciar(void);
void labeler_encolar(int32_t jid, t_buffer* buffer);
void* labeler_procesar_pedidos(void* arg);
void labeler_detener(void);
void labeler_finalizar(void);

#endif