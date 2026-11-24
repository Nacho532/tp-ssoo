#include "storage_global.h"
#include "storage_fs.h"

t_log* logger = NULL;
t_config* config = NULL;

void iniciar_logger_config(char* path_config) {
    config = config_create(path_config);
    if (config == NULL) {
        printf("Error: No se pudo leer el archivo de configuracion en %s\n", path_config);
        exit(EXIT_FAILURE);
    }

    char* log_level_str = config_get_string_value(config, "LOG_LEVEL");
    t_log_level lvl = log_level_from_string(log_level_str);

    logger = log_create("storage.log", "STORAGE", true, lvl);
}

void finalizar_storage(void) {
    finalizar_filesystem();
    if (logger != NULL) log_destroy(logger);
    if (config != NULL) config_destroy(config);
}