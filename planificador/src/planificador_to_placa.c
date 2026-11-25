#include "planificador_to_placa.h"
#include "planificador_global.h"
#include <utils/conexion.h>
#include <utils/paquete.h>
#include <utils/buffer.h>
#include <string.h>
#include <stdlib.h>

int conectar_con_placa(void) {
    char* ip = config_get_string_value(config, "IP_PLACA");
    char* puerto = config_get_string_value(config, "PUERTO_PLACA");

    log_info(logger, "Intentando conectar a Placa en %s:%s", ip, puerto);

    int socket_fd = crear_socket_cliente(ip, puerto);

    if (socket_fd != -1) {
        enviar_handshake(socket_fd, "PLANIFICADOR");

        char* identificador = recibir_handshake(socket_fd);

        if (identificador == NULL) {
            log_error(logger, "No se pudo recibir el handshake de Placa.");
            liberar_conexion(socket_fd);
            return -1;
        }

        if (strcmp(identificador, "PLACA") != 0) {
            log_error(logger, "Identificador incorrecto: %s", identificador);
            free(identificador);
            liberar_conexion(socket_fd);
            return -1;
        }

        free(identificador);

        log_info(logger, "## Módulo: Placa");
    } else {
        log_error(logger, "Fallo al conectar con Placa");
    }

    return socket_fd;
}

// Envía el pedido y espera la respuesta sin que otro hilo se meta en el medio del socket
static t_paquete* pedir_a_placa(t_paquete* pedido) {
    sem_wait(&mutex_placa);
    enviar_paquete(pedido, socket_placa);
    t_paquete* respuesta = recibir_paquete(socket_placa);
    sem_post(&mutex_placa);
    return respuesta;
}

// La Placa responde con el mismo opcode y un bool
static bool respuesta_bool(t_paquete* respuesta, t_operacion esperado) {
    bool ok = false;
    if (respuesta != NULL) {
        if (respuesta->codigo_operacion == esperado &&
            respuesta->buffer->size >= (int32_t)sizeof(bool))
            ok = buffer_read_bool(respuesta->buffer);
        destruir_paquete(respuesta);
    }
    return ok;
}

bool placa_crear_job(int32_t jid, char* path) {
    log_debug(logger, "Enviando CREAR_JOB a Placa: JID=%d, path=%s", jid, path);

    int32_t length = string_length(path) + 1;
    t_buffer* buffer = buffer_create(sizeof(int32_t) * 2 + length);
    buffer_add_int32(buffer, jid);
    buffer_add_int32(buffer, length);
    buffer_add(buffer, path, length);

    t_paquete* respuesta = pedir_a_placa(crear_paquete(CREAR_JOB, buffer));
    bool ok = respuesta != NULL && respuesta->codigo_operacion == OK;
    if (respuesta != NULL) destruir_paquete(respuesta);
    return ok;
}

bool placa_terminar_job(int32_t jid) {
    t_buffer* buffer = buffer_create(sizeof(int32_t));
    buffer_add_int32(buffer, jid);
    return respuesta_bool(pedir_a_placa(crear_paquete(TERMINAR_JOB, buffer)), TERMINAR_JOB);
}

bool placa_cargar_pagina(int32_t jid, uint32_t pagina) {
    t_buffer* buffer = buffer_create(sizeof(int32_t) * 2);
    buffer_add_int32(buffer, jid);
    buffer_add_int32(buffer, (int32_t) pagina);
    return respuesta_bool(pedir_a_placa(crear_paquete(LEER_PAGINA_COMPLETA, buffer)), LEER_PAGINA_COMPLETA);
}

bool placa_escribir_memoria(int32_t jid, uint32_t direccion_fisica,uint32_t tamanio,const void* bytes) {
    t_buffer* buffer = buffer_create(sizeof(int32_t) * 3 + tamanio);
    buffer_add_int32(buffer, jid);
    buffer_add_int32(buffer, (int32_t) direccion_fisica);
    buffer_add_int32(buffer, (int32_t) tamanio);
    buffer_add(buffer, (void*) bytes, (int32_t) tamanio);
    t_paquete* pedido = crear_paquete(WRITE_MEMORIA, buffer);
    sem_wait(&mutex_placa);
    enviar_paquete(pedido, socket_placa);
    t_paquete* respuesta = recibir_paquete(socket_placa);
    sem_post(&mutex_placa);
    bool ok = respuesta != NULL && respuesta->codigo_operacion == OK;
    if (respuesta != NULL) destruir_paquete(respuesta);
    return ok;
}

bool placa_deslockear_paginas(int32_t jid) {
    t_buffer* buffer = buffer_create(sizeof(int32_t));
    buffer_add_int32(buffer, jid);
    t_paquete* pedido = crear_paquete(DESLOCKEAR_PAGINAS, buffer);
    sem_wait(&mutex_placa);
    enviar_paquete(pedido, socket_placa);
    t_paquete* respuesta = recibir_paquete(socket_placa);
    sem_post(&mutex_placa);
    bool ok = respuesta != NULL && respuesta->codigo_operacion == OK;
    if (respuesta != NULL) destruir_paquete(respuesta);
    return ok;
}

bool placa_liberar_memoria(int32_t jid, uint32_t direccion_logica) {
    t_buffer* buffer = buffer_create(sizeof(int32_t) * 2);
    buffer_add_int32(buffer, jid);
    buffer_add_int32(buffer, (int32_t) direccion_logica);

    t_paquete* pedido = crear_paquete(LIBERAR_MEMORIA_PROCESO, buffer);

    sem_wait(&mutex_placa);
    enviar_paquete(pedido, socket_placa);
    t_paquete* respuesta = recibir_paquete(socket_placa);
    sem_post(&mutex_placa);

    bool ok = respuesta != NULL && respuesta->codigo_operacion == OK;

    if (respuesta != NULL) {
        destruir_paquete(respuesta);
    }

    // enviar_paquete ya libera "pedido"
    return ok;
}

bool placa_leer_memoria(int32_t jid, uint32_t direccion_fisica,uint32_t tamanio, void* destino) {
    t_buffer* buffer = buffer_create(sizeof(int32_t) * 3);
    buffer_add_int32(buffer, jid);
    buffer_add_int32(buffer, (int32_t)direccion_fisica);
    buffer_add_int32(buffer, (int32_t)tamanio);
    t_paquete* pedido = crear_paquete(READ_MEMORIA, buffer);
    sem_wait(&mutex_placa);
    enviar_paquete(pedido, socket_placa);
    t_paquete* respuesta = recibir_paquete(socket_placa);
    sem_post(&mutex_placa);
    if (respuesta == NULL)
        return false;
    bool ok = respuesta->codigo_operacion == READ_MEMORIA &&
              respuesta->buffer->size >= (int32_t) tamanio;
    if (ok) {
        memcpy(destino, respuesta->buffer->stream + respuesta->buffer->offset,tamanio);
    }
    destruir_paquete(respuesta);
    return ok;
}