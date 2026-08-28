#ifndef CORE_TO_PLANIFICADOR_H_
#define CORE_TO_PLANIFICADOR_H_

#include <stdbool.h>

int conectar_con_planificador(void);
bool probar_comunicacion_planificador(int socket_fd);

#endif /* CORE_TO_PLANIFICADOR_H_ */