#include "planificador_global.h"

t_log* logger = NULL;
t_config* config = NULL;

int socket_placa = -1;
int socket_storage = -1;

int fd_escucha_dispatch = -1;
int fd_escucha_interrupt = -1;

int32_t contador_JID = 0;

t_list* cola_new = NULL;
t_list* cola_ready = NULL;
t_list* cola_exec = NULL;
t_list* cola_blocked = NULL;
t_list* cpu_list = NULL;

pthread_mutex_t mutex_new = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_ready = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_exec = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_blocked = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_cpu_list = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_placa = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_storage = PTHREAD_MUTEX_INITIALIZER;

sem_t sem_corto_plazo;
sem_t sem_largo_plazo;

bool inicio_modulo = false;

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
    //cerrar sockets de escucha
    if (fd_escucha_dispatch  != -1) liberar_conexion(fd_escucha_dispatch);
    if (fd_escucha_interrupt != -1) liberar_conexion(fd_escucha_interrupt);

    //cerrar conexiones de CPUs
    pthread_mutex_lock(&mutex_cpu_list);
    void _cerrar_cpu(void* c) {
        t_cpu* cpu = (t_cpu*)c;
        if (cpu->socket_dispatch  != -1) close(cpu->socket_dispatch);
        if (cpu->socket_interrupt != -1) close(cpu->socket_interrupt);
        free(cpu->identificador);
        free(cpu);
    }
    list_destroy_and_destroy_elements(cpu_list, _cerrar_cpu);
    pthread_mutex_unlock(&mutex_cpu_list);

    //cerrar conexiones con Placa y Storage
    if (socket_placa   != -1) liberar_conexion(socket_placa);
    if (socket_storage != -1) liberar_conexion(socket_storage);

    //destruir listas
    if (cola_new)     list_destroy(cola_new);
    if (cola_ready)   list_destroy(cola_ready);
    if (cola_exec)    list_destroy(cola_exec);
    if (cola_blocked) list_destroy(cola_blocked);

    //destruir mutex y semáforos
    pthread_mutex_destroy(&mutex_new);
    pthread_mutex_destroy(&mutex_ready);
    pthread_mutex_destroy(&mutex_exec);
    pthread_mutex_destroy(&mutex_blocked);
    pthread_mutex_destroy(&mutex_cpu_list);
    pthread_mutex_destroy(&mutex_placa);
    pthread_mutex_destroy(&mutex_storage);

    sem_destroy(&sem_corto_plazo);
    sem_destroy(&sem_largo_plazo);

    if (logger) log_destroy(logger);
    if (config) config_destroy(config);
}