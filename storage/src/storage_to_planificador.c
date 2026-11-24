#include "storage_to_planificador.h"
#include "storage_global.h"
#include "storage_fs.h"
#include <utils/conexion.h>
#include <utils/paquete.h>
#include <utils/buffer.h>
#include <utils/estructuras.h>
#include <string.h>

#define MAX_LARGO_NOMBRE 256

/*
 * Protocolo (todos los números int32):
 *   GUARDAR_CHECKPOINT  [len, nombre, tamanio, bytes] -> OK                  | ERROR [t_resultado_storage]
 *   CARGAR_CHECKPOINT   [len, nombre]                 -> OK [tamanio, bytes] | ERROR [t_resultado_storage]
 *   ELIMINAR_CHECKPOINT [len, nombre]                 -> OK                  | ERROR [t_resultado_storage]
 */

static void responder_ok(int socket, t_buffer* datos) {
    enviar_paquete(crear_paquete(OK, datos != NULL ? datos : buffer_create(0)), socket);
}

static void responder_error(int socket, t_resultado_storage resultado) {
    t_buffer* buffer = buffer_create(sizeof(int32_t));
    buffer_add_int32(buffer, (int32_t) resultado);
    enviar_paquete(crear_paquete(ERROR, buffer), socket);
}

static int32_t bytes_restantes(t_buffer* buffer) {
    return buffer->size - buffer->offset;
}

// Lee [len, nombre] validando que el paquete realmente traiga esos bytes. NULL si está mal formado.
static char* leer_nombre(t_buffer* buffer) {
    if (bytes_restantes(buffer) < (int32_t) sizeof(int32_t)) return NULL;
    int32_t largo = buffer_read_int32(buffer);
    if (largo <= 0 || largo > MAX_LARGO_NOMBRE || bytes_restantes(buffer) < largo) return NULL;
    char* nombre = buffer_read_string(buffer, &largo);
    nombre[largo - 1] = '\0';
    return nombre;
}

static void atender_guardar(int socket, t_buffer* buffer) {
    char* nombre = leer_nombre(buffer);
    if (nombre == NULL || bytes_restantes(buffer) < (int32_t) sizeof(int32_t)) {
        free(nombre);
        responder_error(socket, STORAGE_ERROR_INTERNO);
        return;
    }
    int32_t tamanio = buffer_read_int32(buffer);
    if (tamanio < 0 || bytes_restantes(buffer) < tamanio) {
        free(nombre);
        responder_error(socket, STORAGE_ERROR_INTERNO);
        return;
    }

    // Los bytes se usan directo desde el paquete, sin copiarlos
    t_resultado_storage r = guardar_checkpoint(nombre, buffer->stream + buffer->offset, (uint32_t) tamanio);
    if (r == STORAGE_OK) responder_ok(socket, NULL);
    else responder_error(socket, r);
    free(nombre);
}

static void atender_cargar(int socket, t_buffer* buffer) {
    char* nombre = leer_nombre(buffer);
    if (nombre == NULL) {
        responder_error(socket, STORAGE_ERROR_INTERNO);
        return;
    }
    void* contenido = NULL;
    uint32_t tamanio = 0;
    t_resultado_storage r = cargar_checkpoint(nombre, &contenido, &tamanio);
    if (r == STORAGE_OK) {
        t_buffer* respuesta = buffer_create(sizeof(int32_t) + tamanio);
        buffer_add_int32(respuesta, (int32_t) tamanio);
        if (tamanio > 0) buffer_add(respuesta, contenido, tamanio);
        responder_ok(socket, respuesta);
    } else {
        responder_error(socket, r);
    }
    free(contenido);
    free(nombre);
}

static void atender_eliminar(int socket, t_buffer* buffer) {
    char* nombre = leer_nombre(buffer);
    if (nombre == NULL) {
        responder_error(socket, STORAGE_ERROR_INTERNO);
        return;
    }
    t_resultado_storage r = eliminar_checkpoint(nombre);
    if (r == STORAGE_OK) responder_ok(socket, NULL);
    else responder_error(socket, r);
    free(nombre);
}

void* atender_planificador(void* arg) {
    int socket_cliente = *(int*) arg;
    free(arg);

    char* identificador = recibir_handshake(socket_cliente);
    if (identificador == NULL) {
        log_error(logger, "Error al recibir el handshake. Cerrando conexión.");
        liberar_conexion(socket_cliente);
        return NULL;
    }
    log_info(logger, "## Módulo: %s", identificador);
    enviar_handshake(socket_cliente, "STORAGE");

    while (1) {
        t_paquete* paquete = recibir_paquete(socket_cliente);
        if (paquete == NULL) {
            log_warning(logger, "%s desconectado", identificador);
            break;
        }

        switch (paquete->codigo_operacion) {
            case GUARDAR_CHECKPOINT:  atender_guardar(socket_cliente, paquete->buffer);  break;
            case CARGAR_CHECKPOINT:   atender_cargar(socket_cliente, paquete->buffer);   break;
            case ELIMINAR_CHECKPOINT: atender_eliminar(socket_cliente, paquete->buffer); break;
            default:
                // Se responde igual, para que quien pidió no quede esperando para siempre
                log_warning(logger, "Operación desconocida de %s: %s", identificador,
                            op_code_to_string(paquete->codigo_operacion));
                responder_error(socket_cliente, STORAGE_ERROR_INTERNO);
                break;
        }
        destruir_paquete(paquete);
    }

    free(identificador);
    liberar_conexion(socket_cliente);
    return NULL;
}
