#ifndef ESTRUCTURAS_H_
#define ESTRUCTURAS_H_

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <commons/string.h>
#include "buffer.h"
#include <semaphore.h>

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

#endif