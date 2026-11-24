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

        log_debug(logger, "Paquete recibido del Core %s con OP_CODE: %s", id_core, op_code_to_string(paquete->codigo_operacion));
        
        switch ((int)paquete->codigo_operacion) {
            case CONSULTA_MEMORIA_PROCESO: {
                int32_t jid = buffer_read_int32(paquete->buffer);
                uint32_t tamanio = (uint32_t)buffer_read_int32(paquete->buffer);
                int32_t direccion = asignar_espacio_memoria(jid, tamanio);
                t_buffer* respuesta = buffer_create(sizeof(int32_t));
                buffer_add_int32(respuesta, direccion);
                enviar_paquete(crear_paquete(CONSULTA_MEMORIA_PROCESO, respuesta), socket_cliente);
                break;
            }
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
                free(instruccion);
                break;
            }
            // Pedido: PEDIR_TAM_PAGINA [id_core] -> Respuesta: PEDIR_TAM_PAGINA [tam_pagina]
            case PEDIR_TAM_PAGINA: {
                t_buffer* respuesta = buffer_create(sizeof(int32_t));
                buffer_add_int32(respuesta, config_get_int_value(config, "TAM_PAGINA"));
                enviar_paquete(crear_paquete(PEDIR_TAM_PAGINA, respuesta), socket_cliente);
                break;
            }
            case HANDSHAKE_CORE: {
                t_buffer* buf_respuesta = buffer_create(1);
                t_paquete* paquete_respuesta = crear_paquete(OK, buf_respuesta);
                enviar_paquete(paquete_respuesta, socket_cliente);
                break;
            }
            case CONSULTA_MARCO: {
                int32_t jid = buffer_read_int32(paquete->buffer);
                int32_t pagina = buffer_read_int32(paquete->buffer);
                int32_t marco = consultar_marco_memoria(jid, pagina);
                t_buffer* respuesta = buffer_create(sizeof(int32_t));
                buffer_add_int32(respuesta, marco);
                enviar_paquete(crear_paquete(CONSULTA_MARCO, respuesta), socket_cliente);
                break;
            }
            case READ_MEMORIA: {
                int32_t jid = buffer_read_int32(paquete->buffer);
                uint32_t direccion = (uint32_t)buffer_read_int32(paquete->buffer);
                int32_t tamanio = buffer_read_int32(paquete->buffer);
                void* datos = tamanio >= 0 ? malloc(tamanio > 0 ? (size_t)tamanio : 1) : NULL;
                bool ok = datos != NULL &&
                    leer_memoria_fisica(jid, direccion, (uint32_t)tamanio, datos);
                if (ok) {
                    t_buffer* respuesta = buffer_create(tamanio);
                    buffer_add(respuesta, datos, tamanio);
                    enviar_paquete(crear_paquete(READ_MEMORIA, respuesta), socket_cliente);
                } else {
                    enviar_paquete(crear_paquete(ERROR, buffer_create(0)), socket_cliente);
                }
                free(datos);
                break;
            }
            case WRITE_MEMORIA: {
                int32_t jid = buffer_read_int32(paquete->buffer);
                uint32_t direccion = (uint32_t)buffer_read_int32(paquete->buffer);
                int32_t tamanio = buffer_read_int32(paquete->buffer);
                bool rango_valido = tamanio >= 0 &&
                    (uint32_t)tamanio <= (uint32_t)(paquete->buffer->size - paquete->buffer->offset);
                void* datos = rango_valido ? malloc(tamanio > 0 ? (size_t)tamanio : 1) : NULL;
                if (datos != NULL && tamanio > 0) buffer_read(paquete->buffer, datos, tamanio);
                bool ok = datos != NULL &&
                    escribir_memoria_fisica(jid, direccion, (uint32_t)tamanio, datos);
                enviar_paquete(crear_paquete(ok ? OK : ERROR, buffer_create(0)), socket_cliente);
                free(datos);
                break;
            }
            case DESLOCKEAR_PAGINAS: {
                int32_t jid = buffer_read_int32(paquete->buffer);
                bool ok = desbloquear_paginas_memoria(jid);
                enviar_paquete(crear_paquete(ok ? OK : ERROR, buffer_create(0)), socket_cliente);
                break;
            }
            case ACTUALIZAR_CONTEXTO:
                desbloquear_paginas_memoria(buffer_read_int32(paquete->buffer));
                enviar_paquete(crear_paquete(OK, buffer_create(0)), socket_cliente);
                break;
            default:
                log_warning(logger, "Operación desconocida del Core %s con OP_CODE: %d", id_core, paquete->codigo_operacion);
                break;
        }

        destruir_paquete(paquete);
    }
    
    liberar_conexion(socket_cliente);
}