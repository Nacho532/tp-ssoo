#include "planificador_to_placa.h"
#include "planificador_global.h"
#include <utils/conexion.h>
#include <utils/paquete.h>

int conectar_con_placa(void) {
    char* ip = config_get_string_value(config, "IP_PLACA");
    char* puerto = config_get_string_value(config, "PUERTO_PLACA");
    
    log_info(logger, "Intentando conectar a Placa en %s:%s", ip, puerto);
    int socket_fd = crear_socket_cliente(ip, puerto);
    
    if (socket_fd != -1) {
        enviar_handshake(socket_fd, "PLANIFICADOR");
        // Según el enunciado, se debe registrar la conexión
        log_info(logger, "## Módulo: Placa (Conectado exitosamente)"); // Adaptación del log obligatorio[cite: 1]
    } else {
        log_error(logger, "Fallo al conectar con Placa");
    }
    
    return socket_fd;
}