#ifndef ESTRUCTURAS_H_
#define ESTRUCTURAS_H_

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <commons/string.h>
#include "buffer.h"
#include <semaphore.h>

//ESTRUCTURAS PLANIFICADOR
//El contexto lo dejo aca porque por ejempllo la CPU tiene que saber conocer como es el struct del contexto.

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

#endif