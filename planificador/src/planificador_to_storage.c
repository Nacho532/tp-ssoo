#include "planificador_to_storage.h"
#include "planificador_global.h"
#include <utils/conexion.h>
#include <utils/paquete.h>

int conectar_con_storage(void) {
    char* ip = config_get_string_value(config, "IP_STORAGE");
    char* puerto = config_get_string_value(config, "PUERTO_STORAGE");
    
    log_info(logger, "Intentando conectar a Storage en %s:%s", ip, puerto);
    int socket_fd = crear_socket_cliente(ip, puerto);
    
    if (socket_fd != -1) {
        enviar_handshake(socket_fd, "PLANIFICADOR");
        log_info(logger, "## Módulo: Storage (Conectado exitosamente)"); // Adaptación del log obligatorio[cite: 1]
    } else {
        log_error(logger, "Fallo al conectar con Storage");
    }
    
    return socket_fd;
}