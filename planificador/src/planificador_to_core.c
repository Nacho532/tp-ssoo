#include "planificador_to_core.h"
#include "planificador_global.h"
#include <utils/paquete.h>
#include <utils/buffer.h>
#include <utils/conexion.h>
#include <pthread.h>
#include <unistd.h>

void* atender_core(void* arg) {
    int socket_core = *(int*)arg;
    free(arg);

    // 1. Recibir Handshake del Core (Checkpoint 1)[cite: 1]
    char* identificador = recibir_handshake(socket_core);
    if (identificador != NULL) {
        // Log mínimo obligatorio requerido por el enunciado[cite: 1]
        log_info(logger, "## Módulo: Core %s", identificador); 
        free(identificador);
    } else {
        log_error(logger, "Error al recibir handshake del Core");
        liberar_conexion(socket_core);
        return NULL;
    }

    // 2. Responder con Handshake OK
    enviar_handshake(socket_core, "PLANIFICADOR");

    // 3. Prueba de serialización y envío de paquetes (Checkpoint 1)[cite: 1]
    while (1) {
        t_paquete* paquete = recibir_paquete(socket_core);
        
        if (paquete == NULL || paquete->codigo_operacion == -1) {
            log_warning(logger, "Core desconectado del socket %d", socket_core);
            if(paquete) destruir_paquete(paquete);
            break;
        }

        // Simplemente leemos el paquete de prueba y lo logueamos
        // Para Checkpoint 1, con imprimir que se recibió correctamente es suficiente.[cite: 1]
        log_info(logger, "Paquete de prueba recibido del Core con OP_CODE: %d", paquete->codigo_operacion);
        
        // Hacer echo o mandar un OK para probar ida y vuelta
        t_buffer* buf_respuesta = buffer_create(sizeof(uint32_t));
        buffer_add_int32(buf_respuesta, 1);
        t_paquete* paquete_respuesta = crear_paquete(OK, buf_respuesta);
        enviar_paquete(paquete_respuesta, socket_core);

        destruir_paquete(paquete);
    }

    liberar_conexion(socket_core);
    return NULL;
}