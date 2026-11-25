#include "planificador_global.h"
#include "loader_service.h"
#include "labeler_service.h"
#include "logger_service.h"
#include "checkpoint.h"

t_log* logger = NULL;
t_config* config = NULL;

int socket_placa = -1;
int socket_storage = -1;

int fd_escucha_dispatch = -1;
int fd_escucha_interrupt = -1;

int32_t jobs_en_memoria = 0;

t_list* cola_new = NULL;
t_list* cola_ready = NULL;
t_list* cola_exec = NULL;
t_list* cola_blocked = NULL;
t_list* cpu_list = NULL;

sem_t sem_corto_plazo;
sem_t sem_largo_plazo;
sem_t mutex_new;
sem_t mutex_ready;
sem_t mutex_exec;
sem_t mutex_blocked;
sem_t mutex_cpu_list;
sem_t mutex_placa;
sem_t mutex_storage;

atomic_bool inicio_modulo = false;

static void destruir_job_void(void* elemento) {
    destruir_job(elemento);
}

static void cerrar_cpu(void* elemento) {
    t_cpu* cpu = elemento;
    if (cpu->socket_dispatch != -1) liberar_conexion(cpu->socket_dispatch);
    if (cpu->socket_interrupt != -1) liberar_conexion(cpu->socket_interrupt);
    free(cpu->identificador);
    free(cpu);
}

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
    loader_finalizar();
    labeler_finalizar();
    logger_service_finalizar();
    checkpoint_finalizar();

    //cerrar sockets de escucha
    if (fd_escucha_dispatch  != -1) liberar_conexion(fd_escucha_dispatch);
    if (fd_escucha_interrupt != -1) liberar_conexion(fd_escucha_interrupt);

    //cerrar conexiones de CPUs
    sem_wait(&mutex_cpu_list);
    if (cpu_list != NULL) list_destroy_and_destroy_elements(cpu_list, cerrar_cpu);
    cpu_list = NULL;
    sem_post(&mutex_cpu_list);

    //cerrar conexiones con Placa y Storage
    if (socket_placa   != -1) liberar_conexion(socket_placa);
    if (socket_storage != -1) liberar_conexion(socket_storage);

    //destruir listas
    if (cola_new)     list_destroy_and_destroy_elements(cola_new, destruir_job_void);
    if (cola_ready)   list_destroy_and_destroy_elements(cola_ready, destruir_job_void);
    if (cola_exec)    list_destroy_and_destroy_elements(cola_exec, destruir_job_void);
    if (cola_blocked) list_destroy_and_destroy_elements(cola_blocked, destruir_job_void);

    //destruir mutex y semáforos
    sem_destroy(&mutex_new);
    sem_destroy(&mutex_ready);
    sem_destroy(&mutex_exec);
    sem_destroy(&mutex_blocked);
    sem_destroy(&mutex_cpu_list);
    sem_destroy(&mutex_placa);
    sem_destroy(&mutex_storage);

    sem_destroy(&sem_corto_plazo);
    sem_destroy(&sem_largo_plazo);

    if (logger) log_destroy(logger);
    if (config) config_destroy(config);
}