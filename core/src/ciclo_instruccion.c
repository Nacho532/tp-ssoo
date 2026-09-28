#include "ciclo_instruccion.h"
/*
char* fetch(uint32_t jid, uint32_t pc) {
    t_buffer* buffer = buffer_create(sizeof(uint32_t) * 2);

    buffer_add_int32(buffer, jid);
    buffer_add_int32(buffer, pc);

    t_paquete* paquete = crear_paquete(FETCH, buffer);
    enviar_paquete(paquete, socket_placa);

    t_paquete* respuesta = recibir_paquete(socket_placa);

    if (
        respuesta == NULL ||
        respuesta->codigo_operacion == (uint8_t)-1
    ) {
        log_error(
            logger,
            "Error al recibir instruccion desde Placa"
        );

        if (respuesta != NULL) {
            destruir_paquete(respuesta);
        }

        return NULL;
    }

    if (respuesta->codigo_operacion != FETCH) {
        log_error(
            logger,
            "Se esperaba FETCH pero se recibio OP_CODE: %d",
            respuesta->codigo_operacion
        );

        destruir_paquete(respuesta);
        return NULL;
    }

    int32_t longitud =
        buffer_read_int32(respuesta->buffer);

    char* instruccion =
        buffer_read_string(
            respuesta->buffer,
            &longitud
        );

    log_info(
        logger,
        "## JID: %u - FETCH - Program Counter: %u",
        jid,
        pc
    );

    destruir_paquete(respuesta);

    return instruccion;
}
*/
void ejecutar_exit(
    uint32_t jid,
    t_contexto* contexto
) {
    t_buffer* contexto_buffer =
        empaquetar_contexto(contexto);

    t_buffer* buffer =
        buffer_create(
            sizeof(uint32_t) +
            contexto_buffer->size
        );

    buffer_add_int32(buffer, jid);

    buffer_add(
        buffer,
        contexto_buffer->stream,
        contexto_buffer->size
    );

    buffer_destroy(contexto_buffer);

    t_paquete* paquete =
        crear_paquete(
            COOP_EXIT,
            buffer
        );

    enviar_paquete(
        paquete,
        socket_planificador
    );

    log_info(
        logger,
        "## JID: %u - Ejecutando: EXIT",
        jid
    );
}
