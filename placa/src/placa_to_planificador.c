#include "placa_to_planificador.h"

static bool payload_tamano_exacto(const t_buffer* buffer, int32_t tamanio) {
    return buffer != NULL && buffer->offset == 0 && buffer->size == tamanio &&
        (tamanio == 0 || buffer->stream != NULL);
}

static void responder_error(int socket_cliente) {
    enviar_paquete(crear_paquete(ERROR, buffer_create(0)), socket_cliente);
}

static void responder_bool(uint8_t codigo, bool valor, int socket_cliente) {
    t_buffer* buffer = buffer_create(sizeof(bool));
    buffer_add_bool(buffer, valor);
    enviar_paquete(crear_paquete(codigo, buffer), socket_cliente);
}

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

        switch ((int)paquete->codigo_operacion) {
            case CREAR_JOB: {
                if (paquete->buffer == NULL ||
                    paquete->buffer->offset != 0 ||
                    paquete->buffer->size < 2 * (int32_t)sizeof(int32_t) ||
                    paquete->buffer->stream == NULL) {
                    log_error(logger, "Solicitud CREAR_JOB inválida");
                    responder_error(socket_cliente);
                    break;
                }
                log_info(logger, "ESTA POR CREAR");
                int32_t jid = buffer_read_int32(paquete->buffer);
                int32_t length = buffer_read_int32(paquete->buffer);
                int32_t bytes_restantes = paquete->buffer->size - paquete->buffer->offset;
                if (length <= 0 || length != bytes_restantes ||
                    ((char*)paquete->buffer->stream)[paquete->buffer->offset + length - 1] != '\0') {
                    log_error(logger, "Ruta inválida en solicitud CREAR_JOB");
                    responder_error(socket_cliente);
                    break;
                }
                char* path = buffer_read_string(paquete->buffer, &length);
   
                if (!crear_job_memoria(jid)) {
                    free(path);
                    responder_error(socket_cliente);
                    break;
                }
                if (!crear_memoria_instrucciones_job(jid, path)) {
                    terminar_job_memoria(jid);
                    free(path);
                    responder_error(socket_cliente);
                    break;
                }
                free(path);

                // Responde OK al Planificador
                t_buffer* buf_respuesta = buffer_create(0);
                t_paquete* paquete_respuesta = crear_paquete(OK, buf_respuesta);
                enviar_paquete(paquete_respuesta, socket_cliente);
                break;
            }
            case CONSULTA_MEMORIA_PROCESO: {
                if (!payload_tamano_exacto(paquete->buffer, 2 * (int32_t)sizeof(int32_t))) {
                    log_error(logger, "Solicitud de asignación inválida desde Planificador");
                    responder_error(socket_cliente);
                    break;
                }
                int32_t jid = buffer_read_int32(paquete->buffer);
                int32_t tamanio = buffer_read_int32(paquete->buffer);
                int32_t direccion = tamanio > 0
                    ? asignar_espacio_memoria(jid, (uint32_t)tamanio)
                    : -1;
                t_buffer* respuesta = buffer_create(sizeof(int32_t));
                buffer_add_int32(respuesta, direccion);
                enviar_paquete(crear_paquete(CONSULTA_MEMORIA_PROCESO, respuesta), socket_cliente);
                break;
            }
            case LEER_PAGINA_COMPLETA: {
                if (!payload_tamano_exacto(paquete->buffer, 2 * (int32_t)sizeof(int32_t))) {
                    log_error(logger, "Solicitud de carga de página inválida");
                    responder_bool(LEER_PAGINA_COMPLETA, false, socket_cliente);
                    break;
                }
                int32_t jid = buffer_read_int32(paquete->buffer);
                int32_t pagina = buffer_read_int32(paquete->buffer);
                bool ok = cargar_pagina_memoria(jid, pagina);
                t_buffer* respuesta = buffer_create(sizeof(bool));
                buffer_add_bool(respuesta, ok);
                enviar_paquete(crear_paquete(LEER_PAGINA_COMPLETA, respuesta), socket_cliente);
                break;
            }
            case ACTUALIZAR_PAGINA_COMPLETA: {
                if (!payload_tamano_exacto(paquete->buffer, 2 * (int32_t)sizeof(int32_t))) {
                    log_error(logger, "Solicitud de actualización de página inválida");
                    responder_bool(ACTUALIZAR_PAGINA_COMPLETA, false, socket_cliente);
                    break;
                }
                int32_t jid = buffer_read_int32(paquete->buffer);
                int32_t pagina = buffer_read_int32(paquete->buffer);
                bool ok = cargar_pagina_memoria(jid, pagina);
                t_buffer* respuesta = buffer_create(sizeof(bool));
                buffer_add_bool(respuesta, ok);
                enviar_paquete(crear_paquete(ACTUALIZAR_PAGINA_COMPLETA, respuesta), socket_cliente);
                break;
            }
            case TERMINAR_JOB: {
                if (!payload_tamano_exacto(paquete->buffer, (int32_t)sizeof(int32_t))) {
                    log_error(logger, "Solicitud TERMINAR_JOB inválida");
                    responder_bool(TERMINAR_JOB, false, socket_cliente);
                    break;
                }
                int32_t jid = buffer_read_int32(paquete->buffer);
                bool ok = terminar_job_memoria(jid);
                t_buffer* respuesta = buffer_create(sizeof(bool));
                buffer_add_bool(respuesta, ok);
                enviar_paquete(crear_paquete(TERMINAR_JOB, respuesta), socket_cliente);
                break;
            }
            case ACTUALIZAR_CONTEXTO: {
                if (!payload_tamano_exacto(paquete->buffer, (int32_t)sizeof(int32_t))) {
                    log_error(logger, "Solicitud ACTUALIZAR_CONTEXTO inválida");
                    responder_error(socket_cliente);
                    break;
                }
                bool ok = desbloquear_paginas_memoria(buffer_read_int32(paquete->buffer));
                enviar_paquete(crear_paquete(ok ? OK : ERROR, buffer_create(0)), socket_cliente);
                break;
            }
            case DESLOCKEAR_PAGINAS: {
                if (!payload_tamano_exacto(paquete->buffer, (int32_t)sizeof(int32_t))) {
                    log_error(logger, "Solicitud de deslockeo inválida");
                    responder_error(socket_cliente);
                    break;
                }
                int32_t jid = buffer_read_int32(paquete->buffer);
                bool ok = desbloquear_paginas_memoria(jid);
                enviar_paquete(crear_paquete(ok ? OK : ERROR, buffer_create(0)), socket_cliente);
                break;
            }
            case LIBERAR_MEMORIA_PROCESO: {
                if (!payload_tamano_exacto(paquete->buffer, 2 * (int32_t)sizeof(int32_t))) {
                    log_error(logger, "Solicitud de liberación inválida");
                    responder_error(socket_cliente);
                    break;
                }
                int32_t jid = buffer_read_int32(paquete->buffer);
                uint32_t direccion = (uint32_t)buffer_read_int32(paquete->buffer);
                bool ok = liberar_espacio_memoria(jid, direccion);
                enviar_paquete(crear_paquete(ok ? OK : ERROR, buffer_create(0)), socket_cliente);
                break;
            }
            // Servicios y checkpoints: mismo protocolo que con el Core
            // READ_MEMORIA [jid, dir_fisica, tamanio] -> READ_MEMORIA [bytes] | ERROR
            case READ_MEMORIA: {
                if (!payload_tamano_exacto(paquete->buffer, 3 * (int32_t)sizeof(int32_t))) {
                    log_error(logger, "Solicitud READ_MEMORIA inválida desde Planificador");
                    responder_error(socket_cliente);
                    break;
                }
                int32_t jid = buffer_read_int32(paquete->buffer);
                uint32_t direccion = (uint32_t)buffer_read_int32(paquete->buffer);
                int32_t tamanio = buffer_read_int32(paquete->buffer);
                void* datos = tamanio >= 0 ? malloc(tamanio > 0 ? (size_t)tamanio : 1) : NULL;
                bool ok = datos != NULL &&
                    leer_memoria_fisica(jid, direccion, (uint32_t)tamanio, datos);
                if (ok) {
                    t_buffer* respuesta = buffer_create(tamanio);
                    if (tamanio > 0) buffer_add(respuesta, datos, tamanio);
                    enviar_paquete(crear_paquete(READ_MEMORIA, respuesta), socket_cliente);
                } else {
                    enviar_paquete(crear_paquete(ERROR, buffer_create(0)), socket_cliente);
                }
                free(datos);
                break;
            }
            // WRITE_MEMORIA [jid, dir_fisica, tamanio, bytes] -> OK | ERROR
            case WRITE_MEMORIA: {
                if (paquete->buffer == NULL ||
                    paquete->buffer->offset != 0 ||
                    paquete->buffer->size < 3 * (int32_t)sizeof(int32_t) ||
                    paquete->buffer->stream == NULL) {
                    log_error(logger, "Solicitud WRITE_MEMORIA inválida desde Planificador");
                    responder_error(socket_cliente);
                    break;
                }
                int32_t jid = buffer_read_int32(paquete->buffer);
                uint32_t direccion = (uint32_t)buffer_read_int32(paquete->buffer);
                int32_t tamanio = buffer_read_int32(paquete->buffer);
                bool rango_valido = tamanio >= 0 &&
                    paquete->buffer->size - paquete->buffer->offset == tamanio;
                void* datos = rango_valido ? malloc(tamanio > 0 ? (size_t)tamanio : 1) : NULL;
                if (datos != NULL && tamanio > 0) buffer_read(paquete->buffer, datos, tamanio);
                bool ok = datos != NULL &&
                    escribir_memoria_fisica(jid, direccion, (uint32_t)tamanio, datos);
                enviar_paquete(crear_paquete(ok ? OK : ERROR, buffer_create(0)), socket_cliente);
                free(datos);
                break;
            }
            default:
                log_warning(logger, "Operación desconocida del Planificador con OP_CODE: %d", paquete->codigo_operacion);
                responder_error(socket_cliente);
                break;
        }

        destruir_paquete(paquete);
    }
    
    liberar_conexion(socket_cliente);
}