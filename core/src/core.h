#ifndef CORE_H_
#define CORE_H_

#include "core_global.h"
#include "core_to_planificador.h"
#include "core_to_placa.h"
#include "mmu.h"
#include <utils/conexion.h>
#include <utils/paquete.h>
#include <utils/buffer.h>
#include <utils/estructuras.h>
#include <commons/string.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>




typedef enum {
    OP_NOOP,
    OP_SET,
    OP_SUM,
    OP_SUB,
    OP_JNZ,
    OP_FORWARD,
    OP_BACKWARD,
    OP_UPDATE,
    OP_INIT_JOB,
    OP_ALLOC,
    OP_FREE,
    OP_LOAD_BATCH,
    OP_LABEL,
    OP_REPORT,
    OP_SAVE_CHECKPOINT,
    OP_LOAD_CHECKPOINT,
    OP_DELETE_CHECKPOINT,
    OP_EXIT,
    OP_DESCONOCIDA
} t_codigo_instruccion;



typedef struct {
    t_codigo_instruccion operacion;
    char* parametro1;
    char* parametro2;
    char* parametro3;
    char* parametro4;
} t_instruccion;

typedef struct {
    bool sigue_ejecutando;
    bool modifico_pc;
    bool cede_paginas; 
    t_motivo_devolucion motivo;
    t_buffer* datos_extra;  
} t_resultado_execute;



t_instruccion decode(char* instruccion_cruda);

t_resultado_execute execute(t_instruccion* instruccion, t_registros* registros, int jid);

void liberar_instruccion(t_instruccion* instruccion);


uint32_t get_registro(t_registros* regs, char* nombre);

void set_registro(t_registros* regs, char* nombre, uint32_t valor);

uint32_t resolver_valor(t_registros* registros, char* parametro);


bool hay_interrupcion(int jid_actual, uint32_t rafaga_actual);

#endif /* CORE_H_ */