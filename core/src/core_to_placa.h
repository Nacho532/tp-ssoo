#ifndef CORE_TO_PLACA_H_
#define CORE_TO_PLACA_H_

#include <stdbool.h>
#include <stdint.h>

int conectar_con_placa(void);
bool probar_comunicacion_placa(int socket_fd);

char* fetch(int socket, int jid, uint32_t pc);

#endif /* CORE_TO_PLACA_H_ */