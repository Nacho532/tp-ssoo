#include "placa.h"
#include <ctype.h>
#include <limits.h>
#include <poll.h>
#include <strings.h>

static void* atender_consola(void* unused) {
    (void)unused;
    char comando[32];
    struct pollfd entrada = { .fd = STDIN_FILENO, .events = POLLIN };
    while (!cierre_solicitado()) {
        int listo = poll(&entrada, 1, 250);
        if (listo == 0 || (listo < 0 && errno == EINTR)) continue;
        if (listo < 0 || (entrada.revents & (POLLERR | POLLNVAL))) break;
        if (!(entrada.revents & (POLLIN | POLLHUP)) ||
            fgets(comando, sizeof(comando), stdin) == NULL) break;
        char* comando_limpio = string_duplicate(comando);
        string_trim(&comando_limpio);
        if (string_equals_ignore_case(comando_limpio, "INFO")) imprimir_info_memoria();
        else if (string_equals_ignore_case(comando_limpio, "TLS")) imprimir_tls_memoria();
        else if (!string_is_empty(comando_limpio)) log_warning(logger, "Comando local desconocido: %s", comando_limpio);
        free(comando_limpio);
    }
    return NULL;
}

static bool identificador_core_valido(const char* identificador) {
    if (identificador == NULL || identificador[0] == '\0') return false;
    const char* numero = identificador;
    if (strncasecmp(identificador, "CORE", 4) == 0) numero += 4;
    if (*numero == '\0') return false;
    char* fin;
    errno = 0;
    long id = strtol(numero, &fin, 10);
    if (errno != 0 || *fin != '\0' || id <= 0 || id > INT_MAX) return false;
    for (const unsigned char* actual = (const unsigned char*)numero;
         *actual != '\0'; actual++)
        if (!isdigit(*actual)) return false;
    return true;
}

void* enrutador_clientes(void* arg) {
    int socket_cliente = *(int*)arg;
    free(arg);

    char* identificador = recibir_handshake(socket_cliente);
    
    if (identificador != NULL) {
        if (string_equals_ignore_case(identificador, "PLANIFICADOR")) {
            atender_planificador(socket_cliente);
        } else if (identificador_core_valido(identificador)) {
            atender_core(socket_cliente, identificador);
        } else {
            log_error(logger, "Tipo de cliente o identificador inválido en handshake: %s",
                      identificador);
        }
        free(identificador);
    } else {
        log_error(logger, "Error al recibir handshake del cliente. Cerrando conexión.");
    }

    liberar_conexion(socket_cliente);
    return NULL;
}

int main(int argc, char* argv[]) {
    if (argc < 2) {
        printf("Uso: ./bin/placa [Archivo Config]\n");
        return EXIT_FAILURE;
    }

    char* path_config = argv[1];

    iniciar_logger_config(path_config);
    if (!instalar_manejador_cierre()) {
        log_error(logger, "No se pudieron instalar los manejadores de SIGINT/SIGTERM");
        finalizar_placa();
        return EXIT_FAILURE;
    }
    if (!inicializar_estructuras_placa()) {
        log_error(logger, "No se pudieron inicializar las estructuras de Placa");
        finalizar_placa();
        return EXIT_FAILURE;
    }
    log_info(logger, "Iniciando modulo Placa...");

    char* puerto_escucha = config_get_string_value(config, "PUERTO_ESCUCHA");
    int socket_servidor = iniciar_servidor(puerto_escucha);
    
    if (socket_servidor == -1) {
        log_error(logger, "Fallo al iniciar el servidor en el puerto %s", puerto_escucha);
        finalizar_placa();
        return EXIT_FAILURE;
    }

    if (!crear_hilo_controlado(atender_consola, NULL)) {
        log_error(logger, "No se pudo iniciar el hilo de consola");
        liberar_conexion(socket_servidor);
        finalizar_placa();
        return EXIT_FAILURE;
    }
    
    log_info(logger, "Placa escuchando conexiones entrantes en el puerto %s", puerto_escucha);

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
            if (!crear_hilo_controlado(enrutador_clientes, fd_pasar)) {
                log_error(logger, "No se pudo crear el hilo para atender al cliente");
                free(fd_pasar);
                liberar_conexion(socket_cliente);
            }
        }
    }

    log_info(logger, "Iniciando apagado ordenado de Placa");
    if (socket_servidor >= 0) liberar_conexion(socket_servidor);
    interrumpir_sockets_controlados();
    esperar_hilos_controlados();
    finalizar_placa();
    finalizar_control_hilos();
    return EXIT_SUCCESS;
}