#include "core_to_planificador.h"
#include "core_global.h"
#include <utils/conexion.h>
#include <utils/paquete.h>
#include <utils/buffer.h>

int conectar_con_planificador(void) {
    char* ip = config_get_string_value(config, "IP_PLANIFICADOR");
    char* puerto = config_get_string_value(config, "PUERTO_PLANIFICADOR");

    log_info(logger, "Intentando conectar con Planificador en %s:%s", ip, puerto);
    int socket_fd = crear_socket_cliente(ip, puerto);

    if (socket_fd != -1) {
        // Enviar Handshake con el ID del Core
        enviar_handshake(socket_fd, id_core);

        // Recibir confirmación de Handshake
        char* respuesta_handshake = recibir_handshake(socket_fd);
        if (respuesta_handshake != NULL) {
            // Log mínimo y obligatorio de la cátedra
            log_info(logger, "## Conectado a Planificador exitosamente");
            free(respuesta_handshake);
        } else {
            log_error(logger, "Error al recibir respuesta de handshake del Planificador");
            liberar_conexion(socket_fd);
            return -1;
        }
    } else {
        log_error(logger, "Fallo al conectar con el Planificador");
    }

    return socket_fd;
}

bool probar_comunicacion_planificador(int socket_fd) {
    log_info(logger, "Enviando paquete de prueba a Planificador...");

    t_buffer* buffer = buffer_create(sizeof(int32_t));
    buffer_add_int32(buffer, atoi(id_core));

    // Usamos el código de operación HANDSHAKE_CPU o similar definido en utils
    t_paquete* paquete = crear_paquete(HANDSHAKE_CPU, buffer);
    enviar_paquete(paquete, socket_fd);

    t_paquete* respuesta = recibir_paquete(socket_fd);
    if (respuesta == NULL || respuesta->codigo_operacion == (uint8_t)-1) {
        log_error(logger, "Error al recibir paquete de prueba del Planificador");
        if (respuesta != NULL) destruir_paquete(respuesta);
        return false;
    }

    log_info(logger, "Respuesta de prueba recibida del Planificador con OP_CODE: %d", respuesta->codigo_operacion);
    destruir_paquete(respuesta);
    return true;
}