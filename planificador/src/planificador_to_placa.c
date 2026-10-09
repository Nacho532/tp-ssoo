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

    uint32_t lenght = string_length(path) + 1;
    t_buffer* buffer = buffer_create(sizeof(int32_t) + sizeof(int32_t) + lenght);

    buffer_add_int32(buffer, jid);
    buffer_add_int32(buffer, lenght);
    buffer_add(buffer, path, lenght);

    //buffer_add_string(buffer, lenght, path);

    t_paquete* paquete = crear_paquete(CREAR_JOB, buffer);
    sem_wait(&mutex_placa);
    enviar_paquete(paquete, socket_placa);
    sem_post(&mutex_placa);
    
}