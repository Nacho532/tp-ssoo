#include "placa_to_planificador.h"


void atender_planificador(int socket_cliente) {
    log_info(logger, "## Módulo: Planificador"); 
    
    enviar_handshake(socket_cliente, "PLACA");

    while (1) {
        t_paquete* paquete = recibir_paquete(socket_cliente);
        
        if (paquete == NULL || paquete->codigo_operacion == (uint8_t)-1) {
            log_warning(logger, "Planificador desconectado del socket %d", socket_cliente);
            if(paquete) destruir_paquete(paquete);
            break;
        }

        log_info(logger, "Operación recibida del Planificador con OP_CODE: %s", op_code_to_string(paquete->codigo_operacion));

        switch (paquete->codigo_operacion) {
            case CREAR_JOB: {
                log_info(logger, "ESTA POR CREAR");
                int32_t jid = buffer_read_int32(paquete->buffer);
                int32_t length = buffer_read_int32(paquete->buffer);
                char* path = buffer_read_string(paquete->buffer, &length);
   
            
                log_info(logger, "ANTES MEM (Path recibido: %s)", path);
                crear_memoria_instrucciones_job(jid, path);
                free(path);
                log_info(logger, "DESPUES MEM");

                // Responde OK al Planificador
                t_buffer* buf_respuesta = buffer_create(sizeof(int32_t));
                buffer_add_int32(buf_respuesta, 1);
                t_paquete* paquete_respuesta = crear_paquete(OK, buf_respuesta);
                enviar_paquete(paquete_respuesta, socket_cliente);
                break;
            }
            default:
                log_warning(logger, "Operación desconocida del Planificador con OP_CODE: %d", paquete->codigo_operacion);
                break;
        }

        destruir_paquete(paquete);
    }
    
    liberar_conexion(socket_cliente);
}