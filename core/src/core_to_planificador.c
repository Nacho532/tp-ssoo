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
        
        enviar_handshake_core(socket_fd, id_core,HANDSHAKE_CORE_DISPATCH);
        char* respuesta_handshake = recibir_handshake(socket_fd);
        if (respuesta_handshake != NULL) {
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
int conectar_con_planificador_interrupciones(void) {
    char* ip = config_get_string_value(config, "IP_PLANIFICADOR");
    char* puerto_interrupciones = config_get_string_value(config, "PUERTO_INTERRUPCIONES");

    log_info(logger, "Intentando conectar canal de interrupciones en %s:%s", ip, puerto_interrupciones);
    int socket_fd = crear_socket_cliente(ip, puerto_interrupciones);

    if (socket_fd != -1) {    
        enviar_handshake_core(socket_fd, id_core,HANDSHAKE_CORE_INTERRUPCION);
        log_info(logger, "Canal de interrupciones conectado con éxito");
    }
    return socket_fd;
}

/* bool probar_comunicacion_planificador(int socket_fd) {
    log_info(logger, "Enviando paquete de prueba a Planificador...");

    t_buffer* buffer = buffer_create(sizeof(int32_t));
    buffer_add_int32(buffer, atoi(id_core));

    //t_paquete* paquete = crear_paquete(HANDSHAKE_CORE_DISPATCH, buffer);
    t_paquete* paquete = crear_paquete(HANDSHAKE_CORE, buffer);
    enviar_paquete(paquete, socket_fd);

    t_paquete* respuesta = recibir_paquete(socket_fd);
    if (respuesta == NULL || respuesta->codigo_operacion == (uint8_t)-1) {
        log_error(logger, "Error al recibir paquete de prueba del Planificador");
        if (respuesta != NULL) destruir_paquete(respuesta);
        return false;
    }

    log_info(logger, "Respuesta de prueba recibida del Planificador con OP_CODE: %s", op_code_to_string(respuesta->codigo_operacion));
    destruir_paquete(respuesta);
    return true;
}
*/
void enviar_devolucion_contexto(int socket, int jid, t_registros* registros, t_motivo_devolucion motivo) {
    
    t_buffer* buffer_regs = empaquetar_registros(registros);
    
    
    t_buffer* buffer = buffer_create(sizeof(int32_t) * 2 + buffer_regs->size);
    buffer_add_int32(buffer, jid);
    buffer_add_int32(buffer, motivo);
    
    
    memcpy(buffer->stream + buffer->offset, buffer_regs->stream, buffer_regs->size);
    buffer->offset += buffer_regs->size;

    
    t_paquete* paquete = crear_paquete(ACTUALIZAR_CONTEXTO, buffer);
    enviar_paquete(paquete, socket);
    destruir_paquete(paquete);
    
    free(buffer_regs->stream);
    free(buffer_regs);
}


void enviar_handshake_core(int32_t fd_conexion, char* p_identificador, int codigo_operacion) {
    t_handshake* handshake = malloc(sizeof(t_handshake));
    handshake->identificador = p_identificador;
    handshake->id_length = string_length(p_identificador) + 1;

    t_buffer *inicio = buffer_create(sizeof(int32_t) + handshake->id_length);
    buffer_add_int32(inicio, handshake->id_length);
    buffer_add_string(inicio, handshake->id_length, handshake->identificador);

    // Acá usamos el parámetro en lugar del "HANDSHAKE" hardcodeado
    t_paquete *handshake_retorno = crear_paquete(codigo_operacion, inicio);

    enviar_paquete(handshake_retorno, fd_conexion);
    free(handshake);
    return;
}