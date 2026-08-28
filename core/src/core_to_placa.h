#ifndef CORE_TO_PLACA_H_
#define CORE_TO_PLACA_H_

#include <stdbool.h>

int conectar_con_placa(void);
bool probar_comunicacion_placa(int socket_fd);

#endif /* CORE_TO_PLACA_H_ */