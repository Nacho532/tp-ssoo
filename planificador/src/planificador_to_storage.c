#include "planificador_to_storage.h"
#include "planificador_global.h"
#include <utils/conexion.h>
#include <utils/paquete.h>
#include <utils/buffer.h>

int conectar_con_storage(void) {
    char* ip = config_get_string_value(config, "IP_STORAGE");
    char* puerto = config_get_string_value(config, "PUERTO_STORAGE");

    log_info(logger, "Intentando conectar a Storage en %s:%s", ip, puerto);

    int socket_fd = crear_socket_cliente(ip, puerto);

    if (socket_fd != -1) {
        enviar_handshake(socket_fd, "PLANIFICADOR");

        char* identificador = recibir_handshake(socket_fd);

        if (identificador == NULL) {
            log_error(logger, "No se pudo recibir el handshake de Storage.");
            liberar_conexion(socket_fd);
            return -1;
        }

        if (strcmp(identificador, "STORAGE") != 0) {
            log_error(logger, "Identificador incorrecto: %s", identificador);
            free(identificador);
            liberar_conexion(socket_fd);
            return -1;
        }

        free(identificador);

        log_info(logger, "## Módulo: Storage");
    } else {
        log_error(logger, "Fallo al conectar con Storage");
    }

    return socket_fd;
}

// Envía el pedido y espera la respuesta sin que otro hilo se meta en el medio del socket
static t_paquete* pedir_a_storage(t_paquete* pedido) {
    sem_wait(&mutex_storage);
    enviar_paquete(pedido, socket_storage);
    t_paquete* respuesta = recibir_paquete(socket_storage);
    sem_post(&mutex_storage);
    return respuesta;
}

// OK -> STORAGE_OK ; ERROR [t_resultado_storage] -> ese resultado
static t_resultado_storage leer_resultado(t_paquete* respuesta) {
    if (respuesta == NULL) return STORAGE_ERROR_INTERNO;
    if (respuesta->codigo_operacion == OK) return STORAGE_OK;
    if (respuesta->codigo_operacion == ERROR &&
        respuesta->buffer->size >= (int32_t) sizeof(int32_t)) {
        t_resultado_storage resultado = (t_resultado_storage) buffer_read_int32(respuesta->buffer);
        if (resultado != STORAGE_OK) return resultado;
    }
    return STORAGE_ERROR_INTERNO;
}

// [len, nombre] ; len incluye el '\0'. Reserva además "extra" bytes para lo que siga
static t_buffer* buffer_con_nombre(char* nombre, uint32_t extra) {
    int32_t largo = strlen(nombre) + 1;
    t_buffer* buffer = buffer_create(sizeof(int32_t) + largo + extra);
    buffer_add_int32(buffer, largo);
    buffer_add_string(buffer, largo, nombre);
    return buffer;
}

t_resultado_storage storage_guardar_checkpoint(char* nombre, void* contenido, uint32_t tamanio) {
    t_buffer* buffer = buffer_con_nombre(nombre, sizeof(int32_t) + tamanio);
    buffer_add_int32(buffer, (int32_t) tamanio);
    if (tamanio > 0) buffer_add(buffer, contenido, tamanio);

    t_paquete* respuesta = pedir_a_storage(crear_paquete(GUARDAR_CHECKPOINT, buffer));
    t_resultado_storage resultado = leer_resultado(respuesta);
    if (respuesta != NULL) destruir_paquete(respuesta);
    return resultado;
}

t_resultado_storage storage_cargar_checkpoint(char* nombre, void** contenido, uint32_t* tamanio) {
    *contenido = NULL;
    *tamanio = 0;

    t_paquete* respuesta = pedir_a_storage(
        crear_paquete(CARGAR_CHECKPOINT, buffer_con_nombre(nombre, 0)));
    t_resultado_storage resultado = leer_resultado(respuesta);

    // OK [tamanio, bytes]
    if (resultado == STORAGE_OK) {
        int32_t recibido = respuesta->buffer->size >= (int32_t) sizeof(int32_t)
            ? buffer_read_int32(respuesta->buffer) : -1;

        if (recibido < 0 || recibido > respuesta->buffer->size - respuesta->buffer->offset) {
            resultado = STORAGE_ERROR_INTERNO;
        } else {
            *contenido = malloc(recibido > 0 ? recibido : 1);
            if (recibido > 0) buffer_read(respuesta->buffer, *contenido, recibido);
            *tamanio = (uint32_t) recibido;
        }
    }

    if (respuesta != NULL) destruir_paquete(respuesta);
    return resultado;
}

t_resultado_storage storage_eliminar_checkpoint(char* nombre) {
    t_paquete* respuesta = pedir_a_storage(
        crear_paquete(ELIMINAR_CHECKPOINT, buffer_con_nombre(nombre, 0)));
    t_resultado_storage resultado = leer_resultado(respuesta);
    if (respuesta != NULL) destruir_paquete(respuesta);
    return resultado;
}
