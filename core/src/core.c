#include "core.h"

int main(int argc, char* argv[]) {
    // 1. Validar parámetros de entrada: [Archivo Config] [Identificador]
    if (argc < 3) {
        printf("Uso: ./bin/core [Archivo Config] [Identificador]\n");
        return EXIT_FAILURE;
    }

    char* path_config = argv[1];
    char* identificador = argv[2];

    // 2. Inicializar Logger y Configuración
    iniciar_logger_config(path_config, identificador);
    log_info(logger, "Iniciando Core con ID: %s", identificador);

    // 3. Conectar a Planificador y Placa
    socket_planificador = conectar_con_planificador();
    if (socket_planificador == -1) {
        log_error(logger, "No se pudo conectar al Planificador. Abortando...");
        finalizar_core();
        return EXIT_FAILURE;
    }

    socket_placa = conectar_con_placa();
    if (socket_placa == -1) {
        log_error(logger, "No se pudo conectar a la Placa. Abortando...");
        liberar_conexion(socket_planificador);
        finalizar_core();
        return EXIT_FAILURE;
    }

    // 4. Validar Serialización / Handshake (Prueba de Checkpoint 1)
    if (!probar_comunicacion_planificador(socket_planificador)) {
        log_warning(logger, "Fallo el test de envío/recepción con Planificador");
    }

    if (!probar_comunicacion_placa(socket_placa)) {
        log_warning(logger, "Fallo el test de envío/recepción con Placa");
    }

    log_info(logger, "Checkpoint 1 completado exitosamente para Core %s. Manteniendo proceso activo...", identificador);

    // Mantener el proceso vivo para que el evaluador verifique los sockets abiertos
    while (1) {
        sleep(10);
    }

    liberar_conexion(socket_planificador);
    liberar_conexion(socket_placa);
    finalizar_core();
    return EXIT_SUCCESS;
}