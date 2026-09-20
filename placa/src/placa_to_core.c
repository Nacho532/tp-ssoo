#include "placa_to_core.h"


void atender_core(int socket_cliente, char* id_core) {
    log_info(logger, "## Módulo: Core %s", id_core); 
    
    enviar_handshake(socket_cliente, "PLACA");

    while (1) {
        t_paquete* paquete = recibir_paquete(socket_cliente);
        
        if (paquete == NULL || paquete->codigo_operacion == (uint8_t)-1) {
            log_warning(logger, "Core %s desconectado del socket %d", id_core, socket_cliente);
            if(paquete) destruir_paquete(paquete);
            break;
        }

        log_info(logger, "Paquete de prueba recibido del Core %s con OP_CODE: %s", id_core, op_code_to_string(paquete->codigo_operacion));
        
        switch (paquete->codigo_operacion) {
            case FETCH: {
                int32_t jid = buffer_read_int32(paquete->buffer);
                int32_t pc = buffer_read_int32(paquete->buffer);

                char* instruccion = obtener_instruccion(jid, pc);
                
                // Empaqueta la instrucción obtenida (Tamaño + String)
                int32_t len_instruccion = strlen(instruccion) + 1;
                t_buffer* buf_respuesta = buffer_create(sizeof(int32_t) + len_instruccion);
                
                buffer_add_int32(buf_respuesta, len_instruccion);
                buffer_add_string(buf_respuesta, len_instruccion, instruccion);

                t_paquete* paquete_respuesta = crear_paquete(FETCH, buf_respuesta);
                enviar_paquete(paquete_respuesta, socket_cliente);
                break;
            }
            case HANDSHAKE_CORE: {
                t_buffer* buf_respuesta = buffer_create(1);
                t_paquete* paquete_respuesta = crear_paquete(OK, buf_respuesta);
                enviar_paquete(paquete_respuesta, socket_cliente);
                break;
            }
            default:
                log_warning(logger, "Operación desconocida del Core %s con OP_CODE: %d", id_core, paquete->codigo_operacion);
                break;
        }

        destruir_paquete(paquete);
    }
    
    liberar_conexion(socket_cliente);
}