#include "placa.h"

static void* atender_consola(void* unused) {
    (void)unused;
    char comando[32];
    while (fgets(comando, sizeof(comando), stdin) != NULL) {
        char* comando_limpio = string_duplicate(comando);
        string_trim(&comando_limpio);
        if (string_equals_ignore_case(comando_limpio, "INFO")) imprimir_info_memoria();
        else if (string_equals_ignore_case(comando_limpio, "TLS")) imprimir_tls_memoria();
        else if (!string_is_empty(comando_limpio)) log_warning(logger, "Comando local desconocido: %s", comando_limpio);
        free(comando_limpio);
    }
    return NULL;
}

void* enrutador_clientes(void* arg) {
    int socket_cliente = *(int*)arg;
    free(arg);

    char* identificador = recibir_handshake(socket_cliente);
    
    if (identificador != NULL) {
        if (string_equals_ignore_case(identificador, "PLANIFICADOR")) {
            atender_planificador(socket_cliente);
        } else {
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
    if (argc < 2) {
        printf("Uso: ./bin/placa [Archivo Config]\n");
        return EXIT_FAILURE;
    }

    char* path_config = argv[1];

    iniciar_logger_config(path_config);
    if (!inicializar_estructuras_placa()) {
        log_error(logger, "No se pudieron inicializar las estructuras de Placa");
        finalizar_placa();
        return EXIT_FAILURE;
    }
    log_info(logger, "Iniciando modulo Placa...");

    pthread_t hilo_consola;
    pthread_create(&hilo_consola, NULL, atender_consola, NULL);
    pthread_detach(hilo_consola);

    char* puerto_escucha = config_get_string_value(config, "PUERTO_ESCUCHA");
    int socket_servidor = iniciar_servidor(puerto_escucha);
    
    if (socket_servidor == -1) {
        log_error(logger, "Fallo al iniciar el servidor en el puerto %s", puerto_escucha);
        finalizar_placa();
        return EXIT_FAILURE;
    }
    
    log_info(logger, "Placa escuchando conexiones entrantes en el puerto %s", puerto_escucha);

    while (1) {
        int socket_cliente = esperar_cliente(socket_servidor);
        if (socket_cliente != -1) {
            pthread_t hilo_cliente;
            int* fd_pasar = malloc(sizeof(int));
            *fd_pasar = socket_cliente;
            
            pthread_create(&hilo_cliente, NULL, enrutador_clientes, fd_pasar);
            pthread_detach(hilo_cliente);
        }
    }

    finalizar_placa();
    return EXIT_SUCCESS;
}