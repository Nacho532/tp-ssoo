#include "storage_to_planificador.h"
#include "storage_global.h"
#include <utils/conexion.h>
#include <utils/paquete.h>
#include <utils/buffer.h>
#include <pthread.h>
#include <unistd.h>

void* atender_planificador(void* arg) {
    int socket_cliente = *(int*)arg;
    free(arg);

    // 1. Recibir Handshake del Planificador
    char* identificador = recibir_handshake(socket_cliente);
    
    if (identificador != NULL) {
        // Log mínimo y obligatorio: "Conexión recibida: ## Módulo: <NOMBRE_MODULO_CONECTADO>"[cite: 11]
        log_info(logger, "## Módulo: %s", identificador); 
        
        // 2. Responder con Handshake confirmando que somos el Storage
        enviar_handshake(socket_cliente, "STORAGE");

        // 3. Loop de prueba de serialización (Checkpoint 1)[cite: 11]
        while (1) {
            t_paquete* paquete = recibir_paquete(socket_cliente);
            
            if (paquete == NULL || paquete->codigo_operacion == (uint8_t)-1) {
                log_warning(logger, "%s desconectado del socket %d", identificador, socket_cliente);
                if(paquete) destruir_paquete(paquete);
                break;
            }

            log_info(logger, "Paquete de prueba recibido de %s con OP_CODE: %s", identificador, op_code_to_string(paquete->codigo_operacion));
            
            // Echo de confirmación al Planificador para probar ida y vuelta
            t_buffer* buf_respuesta = buffer_create(sizeof(uint32_t));
            buffer_add_int32(buf_respuesta, 1);
            t_paquete* paquete_respuesta = crear_paquete(OK, buf_respuesta);
            enviar_paquete(paquete_respuesta, socket_cliente);

            destruir_paquete(paquete);
        }
        free(identificador);
    } else {
        log_error(logger, "Error al recibir handshake del cliente. Cerrando conexion.");
    }

    liberar_conexion(socket_cliente);
    return NULL;
}