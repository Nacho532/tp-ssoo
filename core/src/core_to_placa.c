#include "core_to_placa.h"
#include "core_global.h"
#include <utils/conexion.h>
#include <utils/paquete.h>
#include <utils/buffer.h>

int conectar_con_placa(void) {
    char* ip = config_get_string_value(config, "IP_PLACA");
    char* puerto = config_get_string_value(config, "PUERTO_PLACA");

    log_info(logger, "Intentando conectar con Placa en %s:%s", ip, puerto);
    int socket_fd = crear_socket_cliente(ip, puerto);

    if (socket_fd != -1) {
        // Enviar Handshake con el ID del Core
        enviar_handshake(socket_fd, id_core);

        // Recibir confirmación de Handshake
        char* respuesta_handshake = recibir_handshake(socket_fd);
        if (respuesta_handshake != NULL) {
            // Log mínimo y obligatorio de la cátedra
            log_info(logger, "## Conectado a Placa exitosamente");
            free(respuesta_handshake);
        } else {
            log_error(logger, "Error al recibir respuesta de handshake de la Placa");
            liberar_conexion(socket_fd);
            return -1;
        }
    } else {
        log_error(logger, "Fallo al conectar con la Placa");
    }

    return socket_fd;
}

bool probar_comunicacion_placa(int socket_fd) {
    log_info(logger, "Enviando paquete de prueba a Placa...");

    t_buffer* buffer = buffer_create(sizeof(int32_t));
    buffer_add_int32(buffer, atoi(id_core));

    t_paquete* paquete = crear_paquete(HANDSHAKE_CORE, buffer);
    enviar_paquete(paquete, socket_fd);

    t_paquete* respuesta = recibir_paquete(socket_fd);
    if (respuesta == NULL || respuesta->codigo_operacion == (uint8_t)-1) {
        log_error(logger, "Error al recibir paquete de prueba de la Placa");
        if (respuesta != NULL) destruir_paquete(respuesta);
        return false;
    }

    log_info(logger, "Respuesta de prueba recibida de la Placa con OP_CODE: %s", op_code_to_string(respuesta->codigo_operacion));
    destruir_paquete(respuesta);
    return true;
}

char* fetch(int socket, int jid, uint32_t pc) {
    
    log_info(logger, "## JID: %d - FETCH - Program Counter: %u", jid, pc);

    t_buffer* buffer = buffer_create(sizeof(uint32_t) * 2);
    buffer_add_int32(buffer, jid);
    buffer_add_int32(buffer, pc);

    t_paquete* paquete = crear_paquete(FETCH, buffer);
    enviar_paquete(paquete, socket);

    t_paquete* respuesta = recibir_paquete(socket);

    if ( respuesta == NULL || respuesta->codigo_operacion == (uint8_t)-1) {
        log_error( logger, "Error al recibir instruccion desde Placa");
        if (respuesta != NULL) {
            destruir_paquete(respuesta);
        }
        return NULL;
    }

    if (respuesta->codigo_operacion != FETCH) {
        log_error( logger, "Se esperaba FETCH pero se recibio OP_CODE: %d", respuesta->codigo_operacion);
        destruir_paquete(respuesta);
        return NULL;
    }

    int32_t longitud = buffer_read_int32(respuesta->buffer);

    char* instruccion = buffer_read_string( respuesta->buffer, &longitud );

    destruir_paquete(respuesta);

    return instruccion;
}
