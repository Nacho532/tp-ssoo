#include "core_to_placa.h"
#include "core_global.h"
#include <utils/conexion.h>
#include <utils/paquete.h>
#include <utils/buffer.h>
#include <string.h>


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
    log_debug(logger, "Enviando paquete de prueba a Placa...");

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

    log_debug(logger, "Respuesta de prueba recibida de la Placa con OP_CODE: %s", op_code_to_string(respuesta->codigo_operacion));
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
        if (!cierre_solicitado())
            log_error( logger, "Error al recibir instruccion desde Placa");
        if (respuesta != NULL) {
            destruir_paquete(respuesta);
        }
        return NULL;
    }


    if (respuesta->codigo_operacion != FETCH) {
        if (!cierre_solicitado())
            log_error( logger, "Se esperaba FETCH pero se recibio OP_CODE: %d", respuesta->codigo_operacion);
        destruir_paquete(respuesta);
        return NULL;
    }

    int32_t longitud = buffer_read_int32(respuesta->buffer);

    char* instruccion = buffer_read_string( respuesta->buffer, &longitud );

    destruir_paquete(respuesta);

    return instruccion;
}

static t_paquete* recibir_respuesta_placa(int socket, t_operacion esperada) {
    t_paquete* respuesta = recibir_paquete(socket);
    if (respuesta == NULL) {
        if (!cierre_solicitado())
            log_error(logger, "Se perdió la conexión con la Placa (esperaba %s)", op_code_to_string(esperada));
        return NULL;
    }
    if (respuesta->codigo_operacion != esperada) {
        if (!cierre_solicitado())
            log_error(logger, "La Placa respondió %s (esperaba %s)",
                      op_code_to_string(respuesta->codigo_operacion), op_code_to_string(esperada));
        destruir_paquete(respuesta);
        return NULL;
    }
    return respuesta;
}

// Pedido:    PEDIR_TAM_PAGINA [id_core]
// Respuesta: PEDIR_TAM_PAGINA [tam_pagina]
uint32_t placa_pedir_tam_pagina(int socket) {
    t_buffer* buffer = buffer_create(sizeof(int32_t));
    buffer_add_int32(buffer, atoi(id_core));
    t_paquete* paquete = crear_paquete(PEDIR_TAM_PAGINA, buffer);
    enviar_paquete(paquete, socket);
    
 
    t_paquete* respuesta = recibir_respuesta_placa(socket, PEDIR_TAM_PAGINA);
    if (respuesta == NULL) return 0;
    uint32_t tamanio = (uint32_t) buffer_read_int32(respuesta->buffer);
    destruir_paquete(respuesta);
    return tamanio;
}
 
// Pedido:    CONSULTA_MARCO [jid, pagina]
// Respuesta: CONSULTA_MARCO [marco]   (marco = -1 => Page Fault)
t_resultado_marco placa_obtener_marco(int socket, int jid, uint32_t pagina, uint32_t* marco) {
    t_buffer* buffer = buffer_create(sizeof(int32_t) * 2);
    buffer_add_int32(buffer, jid);
    buffer_add_int32(buffer, (int32_t) pagina);
    t_paquete* paquete = crear_paquete(CONSULTA_MARCO, buffer);
    enviar_paquete(paquete, socket);

    t_paquete* respuesta = recibir_respuesta_placa(socket, CONSULTA_MARCO);
    if (respuesta == NULL) return MARCO_ERROR;
    int32_t valor = buffer_read_int32(respuesta->buffer);
    destruir_paquete(respuesta);

    if (valor < 0) return MARCO_PAGE_FAULT;
    *marco = (uint32_t) valor;
    return MARCO_OK;
}

// Pedido:    READ_MEMORIA [jid, dir_fisica, tamanio]
// Respuesta: READ_MEMORIA [<tamanio bytes crudos>]
bool placa_leer(int socket, int jid, uint32_t dir_fisica, uint32_t tamanio, void* destino) {
    t_buffer* buffer = buffer_create(sizeof(int32_t) * 3);
    buffer_add_int32(buffer, jid);
    buffer_add_int32(buffer, (int32_t) dir_fisica);
    buffer_add_int32(buffer, (int32_t) tamanio);
    t_paquete* paquete = crear_paquete(READ_MEMORIA, buffer);
    enviar_paquete(paquete, socket);
    
 
    t_paquete* respuesta = recibir_respuesta_placa(socket, READ_MEMORIA);
    if (respuesta == NULL) return false;
    if (respuesta->buffer->size < (int32_t) tamanio) {
        log_error(logger, "La Placa devolvió %d bytes (se pidieron %u)", respuesta->buffer->size, tamanio);
        destruir_paquete(respuesta);
        return false;
    }
    memcpy(destino, respuesta->buffer->stream, tamanio);
    destruir_paquete(respuesta);
    return true;
}
 
// Pedido:    WRITE_MEMORIA [jid, dir_fisica, tamanio, <tamanio bytes crudos>]
// Respuesta: OK
bool placa_escribir(int socket, int jid, uint32_t dir_fisica, uint32_t tamanio, void* origen) {
    t_buffer* buffer = buffer_create(sizeof(int32_t) * 3 + tamanio);
    buffer_add_int32(buffer, jid);
    buffer_add_int32(buffer, (int32_t) dir_fisica);
    buffer_add_int32(buffer, (int32_t) tamanio);
    memcpy(buffer->stream + buffer->offset, origen, tamanio);
    buffer->offset += tamanio;
    t_paquete* paquete = crear_paquete(WRITE_MEMORIA, buffer);
    enviar_paquete(paquete, socket);

    t_paquete* respuesta = recibir_respuesta_placa(socket, OK);
    if (respuesta == NULL) return false;
    destruir_paquete(respuesta);
    return true;
}
 
// Pedido:    DESLOCKEAR_PAGINAS [jid]
// Respuesta: OK
bool placa_deslockear(int socket, int jid) {
    t_buffer* buffer = buffer_create(sizeof(int32_t));
    buffer_add_int32(buffer, jid);
    t_paquete* paquete = crear_paquete(DESLOCKEAR_PAGINAS, buffer);
    enviar_paquete(paquete, socket);

    t_paquete* respuesta = recibir_respuesta_placa(socket, OK);
    if (respuesta == NULL) return false;
    destruir_paquete(respuesta);
    return true;
}

