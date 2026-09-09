#ifndef PLANIFICADOR_H_
#define PLANIFICADOR_H_

#include "planificador_global.h"
#include "planificador_to_placa.h"
#include "planificador_to_storage.h"
#include "planificador_to_core.h"
#include <utils/conexion.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>


typedef enum{
    NEW,
    READY,
    EXEC,
    BLOCKED,
    EXIT
}STATE;

typedef struct{
    int JID;
    char* path;
    STATE estado;
}t_job;

#endif /* PLANIFICADOR_H_ */