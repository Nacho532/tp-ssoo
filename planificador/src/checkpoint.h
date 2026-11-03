#ifndef CHECKPOINT_H_
#define CHECKPOINT_H_

#include <stdint.h>
#include <stdbool.h>
#include <commons/collections/list.h>
#include <utils/buffer.h>
#include <semaphore.h>

typedef struct {
    uint32_t direccion_fisica;
    uint32_t tamanio;
} t_tramo_checkpoint;

typedef struct {
    int32_t jid;
    char* nombre_checkpoint;
    uint32_t tam_total;
    int32_t cantidad_tramos;
    t_tramo_checkpoint* tramos;
} t_solicitud_checkpoint;

typedef bool (*t_storage_guardar_checkpoint_fn)(
    int32_t jid,
    const char* nombre_checkpoint,
    uint32_t tam_total,
    const void* contenido
);

void checkpoint_iniciar(void);

void solicitud_checkpoint_encolar(int32_t jid, t_buffer* buffer);

void checkpoint_storage_guardar(
    t_storage_guardar_checkpoint_fn funcion
);

#endif