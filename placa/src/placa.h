#ifndef PLACA_H_
#define PLACA_H_

#include "placa_global.h"
#include "placa_to_core.h"
#include "placa_to_planificador.h"
#include <utils/conexion.h>
#include <utils/paquete.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void* enrutador_clientes(void* arg);

#endif /* PLACA_H_ */