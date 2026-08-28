#include "core_global.h"

t_log* logger = NULL;
t_config* config = NULL;
char* id_core = NULL;
int socket_planificador = -1;
int socket_placa = -1;

void iniciar_logger_config(char* path_config, char* identificador) {
    id_core = string_duplicate(identificador);

    config = config_create(path_config);
    if (config == NULL) {
        printf("Error: No se pudo leer el archivo de configuracion en %s\n", path_config);
        exit(EXIT_FAILURE);
    }

    char* log_level_str = config_get_string_value(config, "LOG_LEVEL");
    t_log_level lvl = log_level_from_string(log_level_str);

    char log_name[64];
    snprintf(log_name, sizeof(log_name), "core_%s.log", identificador);
    logger = log_create(log_name, "CORE", true, lvl);
}

void finalizar_core(void) {
    if (id_core != NULL) free(id_core);
    if (logger != NULL) log_destroy(logger);
    if (config != NULL) config_destroy(config);
}