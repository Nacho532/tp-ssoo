#ifndef CHECKPOINT_H_
#define CHECKPOINT_H_

#include <stdint.h>
#include <commons/collections/list.h>
#include <utils/buffer.h>
#include <utils/estructuras.h>
#include <semaphore.h>

typedef struct {
    uint32_t direccion_fisica;
    uint32_t tamanio;
} t_tramo_checkpoint;

typedef struct {
    int32_t jid;
    t_syscall operacion; // SC_SAVE_CHECKPOINT, SC_LOAD_CHECKPOINT o SC_DELETE_CHECKPOINT
    char* nombre_checkpoint;
    uint32_t tam_total; // solo SAVE y LOAD
    int32_t cantidad_tramos; // solo SAVE y LOAD
    t_tramo_checkpoint* tramos;
} t_solicitud_checkpoint;

void checkpoint_iniciar(void);
void checkpoint_encolar(int32_t jid, t_syscall operacion, t_buffer* buffer);
void checkpoint_detener(void);
void checkpoint_finalizar(void);

#endif
