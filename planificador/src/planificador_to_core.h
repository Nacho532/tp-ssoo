#ifndef PLANIFICADOR_TO_CORE_H_
#define PLANIFICADOR_TO_CORE_H_

#include "planificador_global.h"

void* administrar_cpus_dispatch(void* arg);
void* administrar_cpus_interrupt(void* arg);
void agregar_cpu_dispatch(int32_t* socket_ptr);
void agregar_cpu_interrupt(int32_t* socket_ptr);



#endif