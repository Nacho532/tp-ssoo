#ifndef ESTRUCTURAS_H_
#define ESTRUCTURAS_H_

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <commons/string.h>
#include "buffer.h"
#include <semaphore.h>
#include <commons/collections/list.h>


typedef struct {
    uint32_t PC;
    uint32_t P0, P1, P2, P3, P4, P5;
    uint32_t AX, BX, CX, DX;
    uint32_t E1, E2, E3;
} t_registros;

t_buffer* empaquetar_registros(t_registros* regs);

t_registros* desempaquetar_registros(t_buffer* buffer);

typedef enum {
    SC_INIT_JOB,
    SC_ALLOC,
    SC_FREE,
    SC_LOAD_BATCH,
    SC_LABEL,
    SC_REPORT,
    SC_SAVE_CHECKPOINT,
    SC_LOAD_CHECKPOINT,
    SC_DELETE_CHECKPOINT
} t_syscall;

typedef enum {
    SIN_MOTIVO,
    PAGE_FAULT,
    INTERRUPCION,
    SYSCALL_BLOQUEANTE,
    FIN_QUANTUM,
    FIN_JOB
} t_motivo_devolucion;

// Con motivo FIN_JOB el Core agrega [t_motivo_fin] después de los registros.
typedef enum {
    FIN_POR_EXIT,               // el Job ejecutó EXIT
    FIN_POR_OUT_OF_MEMORY,      // ALLOC rechazado (sin lugar en el offload)
    FIN_POR_ERROR_SYSCALL,      // INIT_JOB o FREE rechazados por el Planificador
    FIN_POR_ERROR_MEMORIA,      // la Placa respondió ERROR a una lectura/escritura
    FIN_POR_INSTRUCCION_INVALIDA
} t_motivo_fin;

const char* motivo_fin_to_string(t_motivo_fin motivo);

// Resultado de una operación del Storage. Con ERROR viaja como [int32].
typedef enum {
    STORAGE_OK,
    STORAGE_SIN_ESPACIO,       // Guardar: no alcanzan los bloques libres  -> el Planificador finaliza el Job
    STORAGE_DIRECTORIO_LLENO,  // Guardar: no hay entradas libres          -> el Planificador finaliza el Job
    STORAGE_NO_EXISTE,         // Cargar -> finaliza el Job; Eliminar -> solo se informa
    STORAGE_NOMBRE_INVALIDO,   // vacío o de más de 22 caracteres
    STORAGE_ERROR_INTERNO      // falla de disco o pedido mal formado
} t_resultado_storage;

const char* resultado_storage_to_string(t_resultado_storage resultado);

//ESTRUCTURAS PLANIFICADOR


typedef enum{
    NEW,
    READY,
    EXEC,
    BLOCKED,
    EXIT
}STATE;


typedef struct{
    uint64_t tiempo_total;
    uint64_t tiempo_en_ready;
    uint64_t tiempo_en_new;
    uint32_t memoria_dinamica_maxima;
    uint32_t memoria_dinamica_actual;
    uint32_t cantidad_syscalls;
    uint32_t cantidad_page_faults;
    uint32_t cantidad_transiciones;

}t_estadisticas;

typedef struct{
    uint32_t pc;

    uint32_t p0;
    uint32_t p1;
    uint32_t p2;
    uint32_t p3;
    uint32_t p4;
    uint32_t p5;

    uint32_t ax;
    uint32_t bx;
    uint32_t cx;
    uint32_t dx;

    uint32_t e1;
    uint32_t e2;
    uint32_t e3;
}t_contexto;

typedef struct{
    int JID;
    char* path;
    t_contexto contexto;
    t_estadisticas estadisticas;
    STATE estado;
}t_job;

extern t_list * colaNew;
extern sem_t semaforo_elementos_new;

t_buffer* empaquetar_contexto(t_contexto* contexto);
t_contexto desempaquetar_contexto(t_buffer* buffer);

#endif