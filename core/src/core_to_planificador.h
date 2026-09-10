#ifndef CORE_TO_PLANIFICADOR_H_
#define CORE_TO_PLANIFICADOR_H_

#include <stdbool.h>
#include <utils/estructuras.h>

int conectar_con_planificador(void);
bool probar_comunicacion_planificador(int socket_fd);

void* escuchar_interrupciones(void* args);
void enviar_devolucion_contexto(int socket, int jid, t_registros* registros, t_motivo_devolucion motivo);

int conectar_con_planificador_interrupciones(void);

void enviar_handshake_core(int32_t fd_conexion, char* p_identificador, int codigo_operacion);

#endif /* CORE_TO_PLANIFICADOR_H_ */