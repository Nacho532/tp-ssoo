#include "storage.h"

int main(int argc, char* argv[]) {
    // 1. Validar parámetros iniciales requeridos: [Archivo Config][cite: 11]
    if (argc < 2) {
        printf("Uso: ./bin/storage [Archivo Config]\n");
        return EXIT_FAILURE;
    }

    char* path_config = argv[1];

    // 2. Inicializar Logger y Configuración
    iniciar_logger_config(path_config);
    log_info(logger, "Iniciando modulo Storage...");
    if (!instalar_manejador_cierre()) {
        log_error(logger, "No se pudieron instalar los manejadores de SIGINT/SIGTERM");
        finalizar_storage();
        return EXIT_FAILURE;
    }

        // 3. Inicializar el filesystem
    if (!inicializar_filesystem()) {
        log_error(logger, "No se pudo inicializar el filesystem");
        finalizar_storage();
        return EXIT_FAILURE;
    }

    // 4. Levantar servidor multihilo[cite: 11]
    char* puerto_escucha = config_get_string_value(config, "PUERTO_ESCUCHA");
    int socket_servidor = iniciar_servidor(puerto_escucha);
    
    if (socket_servidor == -1) {
        log_error(logger, "Fallo al iniciar el servidor en el puerto %s", puerto_escucha);
        finalizar_storage();
        return EXIT_FAILURE;
    }

    if (!crear_hilo_controlado(atender_consola_storage, NULL)) {
        log_error(logger, "No se pudo iniciar el hilo de consola");
        liberar_conexion(socket_servidor);
        finalizar_storage();
        return EXIT_FAILURE;
    }
    
    log_info(logger, "Storage escuchando conexiones entrantes en el puerto %s", puerto_escucha);

    // 5. Bucle principal para aceptar clientes (Planificador) concurrentemente[cite: 11]
    while (!cierre_solicitado()) {
        int socket_cliente = esperar_cliente(socket_servidor);
        if (socket_cliente >= 0) {
            if (!registrar_socket_controlado(socket_cliente)) {
                log_error(logger, "No se pudo registrar una conexión entrante");
                liberar_conexion(socket_cliente);
                continue;
            }
            int* fd_pasar = malloc(sizeof(int));
            if (fd_pasar == NULL) {
                log_error(logger, "No se pudo reservar el argumento del hilo cliente");
                liberar_conexion(socket_cliente);
                continue;
            }
            *fd_pasar = socket_cliente;
            if (!crear_hilo_controlado(atender_planificador, fd_pasar)) {
                log_error(logger, "No se pudo crear el hilo para atender al cliente");
                free(fd_pasar);
                liberar_conexion(socket_cliente);
            }
        }
    }

    log_info(logger, "Iniciando apagado ordenado de Storage");
    if (socket_servidor >= 0) liberar_conexion(socket_servidor);
    interrumpir_sockets_controlados();
    esperar_hilos_controlados();
    finalizar_storage();
    finalizar_control_hilos();
    return EXIT_SUCCESS;
}