#ifndef CORE_TO_PLANIFICADOR_H_
#define CORE_TO_PLANIFICADOR_H_

#include <stdbool.h>
#include <stdint.h>
#include <commons/collections/list.h>
#include <utils/buffer.h>
#include <utils/estructuras.h>
#include <string.h>
#include "mmu.h"

int conectar_con_planificador(void);
int conectar_con_planificador_interrupciones(void);
void enviar_handshake_core(int32_t fd_conexion, char* p_identificador, int codigo_operacion);

void* escuchar_interrupciones(void* args);

void enviar_devolucion_contexto(int socket, int jid, t_registros* registros, t_motivo_devolucion motivo, t_buffer* datos_extra);

bool planificador_syscall_init_job(int socket, int jid, char* archivo);
bool planificador_syscall_alloc(int socket, int jid, uint32_t tamanio, uint32_t* dir_logica);
bool planificador_syscall_free(int socket, int jid, uint32_t dir_logica);

t_buffer* armar_page_fault(uint32_t pagina);
t_buffer* armar_fin_job(t_motivo_fin motivo);
t_buffer* armar_syscall_memoria(t_syscall codigo, char* nombre, uint32_t tamanio, t_list* segmentos);
t_buffer* armar_syscall_delete_checkpoint(char* nombre);

#endif /* CORE_TO_PLANIFICADOR_H_ */