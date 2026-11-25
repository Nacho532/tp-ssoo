#include "placa_global.h"

t_log* logger = NULL;
t_config* config = NULL;
t_dictionary* memoria_instrucciones = NULL;
t_dictionary* jobs_placa = NULL;
t_marco_placa* marcos_placa = NULL;
uint32_t cantidad_marcos_placa = 0;
pthread_mutex_t mutex_memoria_placa = PTHREAD_MUTEX_INITIALIZER;

static void destruir_lista_instrucciones(void* elemento) {
    list_destroy_and_destroy_elements(elemento, free);
}

void iniciar_logger_config(char* path_config) {
    config = config_create(path_config);
    if (config == NULL) {
        printf("Error: No se pudo leer el archivo de configuracion en %s\n", path_config);
        exit(EXIT_FAILURE);
    }

    char* log_level_str = config_get_string_value(config, "LOG_LEVEL");
    t_log_level lvl = log_level_from_string(log_level_str);

    logger = log_create("placa.log", "PLACA", true, lvl);
}

bool inicializar_estructuras_placa(void) {
    memoria_instrucciones = dictionary_create();
    jobs_placa = dictionary_create();
    return memoria_instrucciones != NULL &&
           jobs_placa != NULL &&
           inicializar_memoria_placa();
}

void finalizar_placa(void) {
    if (jobs_placa != NULL) dictionary_destroy_and_destroy_elements(jobs_placa, destruir_job_placa);
    finalizar_memoria_placa();
    if (logger != NULL) log_destroy(logger);
    if (config != NULL) config_destroy(config);
    if (memoria_instrucciones != NULL)
        dictionary_destroy_and_destroy_elements(memoria_instrucciones, destruir_lista_instrucciones);
}