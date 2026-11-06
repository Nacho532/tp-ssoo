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

        // 3. Inicializar el filesystem
    if (!inicializar_filesystem()) {
        log_error(logger, "No se pudo inicializar el filesystem");
        finalizar_storage();
        return EXIT_FAILURE;
    }

    pthread_t hilo_consola;
    pthread_create(&hilo_consola, NULL, atender_consola_storage, NULL);
    pthread_detach(hilo_consola);


    // 4. Levantar servidor multihilo[cite: 11]
    char* puerto_escucha = config_get_string_value(config, "PUERTO_ESCUCHA");
    int socket_servidor = iniciar_servidor(puerto_escucha);
    
    if (socket_servidor == -1) {
        log_error(logger, "Fallo al iniciar el servidor en el puerto %s", puerto_escucha);
        finalizar_storage();
        return EXIT_FAILURE;
    }
    
    log_info(logger, "Storage escuchando conexiones entrantes en el puerto %s", puerto_escucha);

    // 5. Bucle principal para aceptar clientes (Planificador) concurrentemente[cite: 11]
    while (1) {
        int socket_cliente = esperar_cliente(socket_servidor);
        if (socket_cliente != -1) {
            pthread_t hilo_cliente;
            int* fd_pasar = malloc(sizeof(int));
            *fd_pasar = socket_cliente;
            
            // Atender concurrente[cite: 11]
            pthread_create(&hilo_cliente, NULL, atender_planificador, fd_pasar);
            pthread_detach(hilo_cliente);
        }
    }

    finalizar_storage();
    return EXIT_SUCCESS;
}