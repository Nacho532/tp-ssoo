#include "planificador_to_placa.h"
#include "planificador_global.h"
#include <utils/conexion.h>
#include <utils/paquete.h>
#include <utils/buffer.h>

int conectar_con_placa(void) {
    char* ip = config_get_string_value(config, "IP_PLACA");
    char* puerto = config_get_string_value(config, "PUERTO_PLACA");

    log_info(logger, "Intentando conectar a Placa en %s:%s", ip, puerto);
    int socket_fd = crear_socket_cliente(ip, puerto);

    if (socket_fd != -1) {
        enviar_handshake(socket_fd, "PLANIFICADOR");
        log_info(logger, "## Módulo: Placa");
    } else {
        log_error(logger, "Fallo al conectar con Placa");
    }
    return socket_fd;
}

void enviar_crear_job_a_placa(int32_t jid, char* path) {
    log_debug(logger, "Enviando CREAR_JOB a Placa: JID=%d, path=%s", jid, path);

    int32_t path_len = strlen(path) + 1;
    t_buffer* buffer = buffer_create(sizeof(int32_t) + sizeof(int32_t) + path_len);
    buffer_add_int32(buffer, jid);
    buffer_add_int32(buffer, path_len);
    buffer_add_string(buffer, path_len, path);

    t_paquete* paquete = crear_paquete(CREAR_JOB, buffer);

    sem_wait(&mutex_placa);
    enviar_paquete(paquete, socket_placa);
    t_paquete* respuesta = recibir_paquete(socket_placa);
    sem_post(&mutex_placa);

    if (respuesta->codigo_operacion != CREAR_JOB) {
        log_error(logger, "Respuesta inesperada de Placa al crear Job %d: %s", jid, op_code_to_string(respuesta->codigo_operacion));
    } else {
        log_info(logger, "## (%d) Job creado en Placa correctamente", jid);
    }
    destruir_paquete(respuesta);
}