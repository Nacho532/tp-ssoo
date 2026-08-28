#include "placa.h"

void* enrutador_clientes(void* arg) {
    int socket_cliente = *(int*)arg;
    free(arg);

    // Leer el primer paquete para saber quién se conectó
    char* identificador = recibir_handshake(socket_cliente);
    
    if (identificador != NULL) {
        // Enrutamos según el string que haya llegado en el Handshake
        if (string_equals_ignore_case(identificador, "PLANIFICADOR")) {
            atender_planificador(socket_cliente);
        } else {
            // Si no es el Planificador, asumimos que es un Core enviando su ID (ej. "1", "2")
            atender_core(socket_cliente, identificador);
        }
        free(identificador);
    } else {
        log_error(logger, "Error al recibir handshake del cliente. Cerrando conexion.");
        liberar_conexion(socket_cliente);
    }

    return NULL;
}

int main(int argc, char* argv[]) {
    // 1. Validar parámetros iniciales requeridos: [Archivo Config][cite: 11]
    if (argc < 2) {
        printf("Uso: ./bin/placa [Archivo Config]\n");
        return EXIT_FAILURE;
    }

    char* path_config = argv[1];

    // 2. Inicializar Logger y Configuración
    iniciar_logger_config(path_config);
    log_info(logger, "Iniciando modulo Placa...");

    // 3. Levantar servidor multihilo[cite: 11]
    char* puerto_escucha = config_get_string_value(config, "PUERTO_ESCUCHA");
    int socket_servidor = iniciar_servidor(puerto_escucha);
    
    if (socket_servidor == -1) {
        log_error(logger, "Fallo al iniciar el servidor en el puerto %s", puerto_escucha);
        finalizar_placa();
        return EXIT_FAILURE;
    }
    
    log_info(logger, "Placa escuchando conexiones entrantes en el puerto %s", puerto_escucha);

    // 4. Bucle principal para aceptar clientes concurrentemente[cite: 11]
    while (1) {
        int socket_cliente = esperar_cliente(socket_servidor);
        if (socket_cliente != -1) {
            pthread_t hilo_cliente;
            int* fd_pasar = malloc(sizeof(int));
            *fd_pasar = socket_cliente;
            
            // Pasamos el socket al hilo enrutador
            pthread_create(&hilo_cliente, NULL, enrutador_clientes, fd_pasar);
            pthread_detach(hilo_cliente);
        }
    }

    finalizar_placa();
    return EXIT_SUCCESS;
}