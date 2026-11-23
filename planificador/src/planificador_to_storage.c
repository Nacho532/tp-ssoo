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