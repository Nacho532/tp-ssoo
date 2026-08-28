#include "placa_to_planificador.h"
#include "placa_global.h"
#include <utils/conexion.h>
#include <utils/paquete.h>
#include <utils/buffer.h>

void atender_planificador(int socket_cliente) {
    // Log mínimo y obligatorio requerido por el enunciado[cite: 11]
    log_info(logger, "## Módulo: Planificador"); 
    
    // Responder con Handshake confirmando que somos la Placa
    enviar_handshake(socket_cliente, "PLACA");

    // Loop de prueba de serialización (Checkpoint 1)[cite: 11]
    while (1) {
        t_paquete* paquete = recibir_paquete(socket_cliente);
        
        if (paquete == NULL || paquete->codigo_operacion == (uint8_t)-1) {
            log_warning(logger, "Planificador desconectado del socket %d", socket_cliente);
            if(paquete) destruir_paquete(paquete);
            break;
        }

        log_info(logger, "Paquete de prueba recibido del Planificador con OP_CODE: %d", paquete->codigo_operacion);
        
        // Echo de confirmación
        t_buffer* buf_respuesta = buffer_create(sizeof(uint32_t));
        buffer_add_int32(buf_respuesta, 1);
        t_paquete* paquete_respuesta = crear_paquete(OK, buf_respuesta);
        enviar_paquete(paquete_respuesta, socket_cliente);

        destruir_paquete(paquete);
    }
    
    liberar_conexion(socket_cliente);
}