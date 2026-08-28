#include "planificador_global.h"

t_log* logger;
t_config* config;
int socket_placa = -1;
int socket_storage = -1;

void iniciar_logger_config(char* path_config) {
    config = config_create(path_config);
    if (config == NULL) {
        printf("Error: No se pudo leer el archivo de configuracion en %s\n", path_config);
        exit(EXIT_FAILURE);
    }

    char* log_level_str = config_get_string_value(config, "LOG_LEVEL");
    t_log_level lvl = log_level_from_string(log_level_str);
    
    logger = log_create("planificador.log", "PLANIFICADOR", true, lvl);
}

void finalizar_planificador(void) {
    if (logger != NULL) log_destroy(logger);
    if (config != NULL) config_destroy(config);
}