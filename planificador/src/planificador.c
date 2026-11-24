#include "planificador.h"
#include <unistd.h>
#include "loader_service.h"
#include "labeler_service.h"
#include "logger_service.h"

int main(int argc, char* argv[]) {
    if (argc < 3) {
        printf("Uso: ./bin/planificador [Archivo Config] [Path Job Inicial]\n");
        return EXIT_FAILURE;
    }

    char* path_config = argv[1];
    char* path_job_inicial = argv[2];

    iniciar_modulo(path_config);

    // 2. Conectar a Placa y Storage
    socket_placa   = conectar_con_placa();
    socket_storage = conectar_con_storage();

    if (socket_placa == -1 || socket_storage == -1) {
        log_error(logger, "Fallo conexión con Placa o Storage. Abortando.");
        return EXIT_FAILURE;
    }


    // 3. Servidores
    fd_escucha_dispatch  = iniciar_servidor(config_get_string_value(config, "PUERTO_ESCUCHA"));
    fd_escucha_interrupt = iniciar_servidor(config_get_string_value(config, "PUERTO_ESCUCHA_INTERRUPT"));

    log_info(logger, "Servidor DISPATCH en puerto %s", config_get_string_value(config, "PUERTO_ESCUCHA"));
    log_info(logger, "Servidor INTERRUPT en puerto %s", config_get_string_value(config, "PUERTO_ESCUCHA_INTERRUPT"));

    //cores
    pthread_t administrador_cpus_dispatch;
    pthread_create(&administrador_cpus_dispatch,  NULL, (void*)administrar_cpus_dispatch,  NULL);
    pthread_detach(administrador_cpus_dispatch);

    pthread_t administrador_cpus_interrupt;
    pthread_create(&administrador_cpus_interrupt, NULL, (void*)administrar_cpus_interrupt, NULL);
    pthread_detach(administrador_cpus_interrupt);

    //planificadores
    pthread_t planificador_largo_plazo;
    pthread_create(&planificador_largo_plazo, NULL, largo_plazo, NULL);
    pthread_detach(planificador_largo_plazo);
    
    pthread_t planificador_corto_plazo;
    pthread_create(&planificador_corto_plazo, NULL, corto_plazo, NULL);
    pthread_detach(planificador_corto_plazo);

    //job inicial
    crear_y_encolar_job_inicial(path_job_inicial);

    while (1) pause();

    inicio_modulo = false;
    finalizar_planificador();
    return EXIT_SUCCESS;
}

void iniciar_modulo(char* path_config) {
    /* config = crear_config("kernel");
    logger = crear_log(config, "kernel");
    log_debug(logger, "Config y Logger creados correctamente.");
 */
    iniciar_logger_config(path_config);
    log_info(logger, "Iniciando Planificado"); //poner el path del job incial.

    cola_new = list_create();
    cola_ready = list_create();
    cola_exec = list_create();
    cola_blocked = list_create();
    cpu_list = list_create();
    loader_iniciar();
    labeler_iniciar();
    logger_service_iniciar();
    sem_init(&mutex_new, 0, 1);
    sem_init(&mutex_ready, 0, 1);
    sem_init(&mutex_blocked, 0, 1);
    sem_init(&mutex_exec, 0, 1);
    sem_init(&mutex_cpu_list, 0, 1);
    sem_init(&mutex_placa, 0, 1);
    sem_init(&mutex_storage, 0, 1);

    sem_init(&sem_corto_plazo, 0, 0);
    sem_init(&sem_largo_plazo, 0, 0);

    inicio_modulo = true;
}

void crear_y_encolar_job_inicial(char* path_job_inicial) {
    log_info(logger, "Creando Job inicial con path: %s", path_job_inicial);

    t_pcb* job = crear_proceso(path_job_inicial);
    log_info(logger, "CREADO");
    enviar_crear_job_a_placa(job->JID, path_job_inicial);
    log_info(logger, "enviar_crear_job_a_placa");
    pasar_a_new(job);
    log_info(logger, "pasar_a_new");
}

char* estado_to_string(STATE estado) {
    switch (estado) {
        case NEW:     return "NEW";
        case READY:   return "READY";
        case EXEC:    return "EXEC";
        case BLOCKED: return "BLOCKED";
        case EXIT:    return "EXIT";
        default:      return "UNKNOWN";
    }
}

static int contador_jid = 0;

int generar_jid(void) {
    int nuevo_jid = contador_jid;
    contador_jid++;
    return nuevo_jid;
}

t_pcb* crear_proceso(char* path) {
    t_pcb* job = malloc(sizeof(t_pcb));
    job->JID = generar_jid();
    job->path = strdup(path);
    job->contexto = malloc(sizeof(t_contexto));
    memset(job->contexto, 0, sizeof(t_contexto));
    job->pc = 0;
    job->estado_actual = NEW;
    job->estadisticas = malloc(sizeof(t_estadisticas));
    memset(job->estadisticas, 0, sizeof(t_estadisticas));

    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);

    job->rafaga_estimada = config_get_double_value(config, "ESTIMACION_INICIAL");
    job->rafaga_actual = NULL;
    job->fue_desalojado_por_quantum = false;
    job->cpu_id = NULL;
    job->nro_rafaga = 0;

    log_info(logger, "## (%d) Se crea el Job - Estado: NEW", job->JID);
    return job;
}


void pasar_a_new(t_pcb* job) {
    STATE anterior = job->estado_actual;
    job->estado_actual = NEW;

    sem_wait(&mutex_new);
    list_add(cola_new, job);
    sem_post(&mutex_new); 

    log_info(logger, "## (%d) Pasa del estado %s al estado NEW", job->JID, estado_to_string(anterior));
    sem_post(&sem_largo_plazo);
 }

   

void pasar_a_ready(t_pcb* job) {
    STATE anterior = job->estado_actual;

    if (anterior == BLOCKED) {
        sem_wait(&mutex_blocked);
        list_remove_element(cola_blocked, job);
        sem_post(&mutex_blocked);
    }

    job->estado_actual = READY;
    clock_gettime(CLOCK_MONOTONIC, &job->ts_entrada_ready);

    log_info(logger,"## (%d) Pasa del estado %s al estado READY",job->JID,estado_to_string(anterior));

    sem_wait(&mutex_ready);
    list_add(cola_ready, job);
    sem_post(&mutex_ready);

    sem_post(&sem_corto_plazo);
}


void pasar_a_exec(t_pcb* job) {
    STATE anterior = job->estado_actual;
    job->estado_actual = EXEC;

    log_info(logger, "## (%d) Pasa del estado %s al estado EXEC", job->JID, estado_to_string(anterior));

    job->estadisticas->cantidad_transiciones++;

    if (job->rafaga_actual != NULL) {
        temporal_destroy(job->rafaga_actual);
    }
    job->rafaga_actual = temporal_create();

    sem_wait(&mutex_exec);
    list_add(cola_exec, job);
    sem_post(&mutex_exec);
}

void pasar_a_blocked(t_pcb* job) {
    STATE anterior = job->estado_actual;
    job->estado_actual = BLOCKED;

    sem_wait(&mutex_blocked);
    list_add(cola_blocked, job);
    sem_post(&mutex_blocked);

    log_info(logger,"## (%d) Pasa del estado %s al estado BLOCKED",job->JID, estado_to_string(anterior));
}

void pasar_a_exit(t_pcb* job) {
    STATE anterior = job->estado_actual;

    // Si salía de BLOCKED hay que sacarlo de la cola, o seguiría ocupando un lugar de multiprogramación.
    if (anterior == BLOCKED) {
        sem_wait(&mutex_blocked);
        list_remove_element(cola_blocked, job);
        sem_post(&mutex_blocked);
    }

    job->estado_actual = EXIT;  

    log_info(logger, "## (%d) Pasa del estado %s al estado EXIT", job->JID, estado_to_string(anterior));

    log_info(logger, "Estadísticas Finales Job %d:", job->JID);
    log_info(logger, "  Transiciones a EXEC: %d", job->estadisticas->cantidad_transiciones);
    log_info(logger, "  Syscalls: %d", job->estadisticas->cantidad_syscalls);
    log_info(logger, "  Page Faults: %d", job->estadisticas->cantidad_page_faults);

    if (job->rafaga_actual != NULL) {
        temporal_destroy(job->rafaga_actual);
        job->rafaga_actual = NULL;
    }

    // Se liberó un lugar de multiprogramación: despertar al largo plazo para que ingrese Jobs de NEW.
    sem_post(&sem_largo_plazo);
}


t_cpu* buscar_cpu_libre(void) {
    for (int i = 0; i < list_size(cpu_list); i++) {
        t_cpu* cpu = list_get(cpu_list, i);
        if (!cpu->ocupada) {
            return cpu;
        }
    }
    return NULL;
}

t_cpu* buscar_cpu_por_id(char* id) {
    for (int i = 0; i < list_size(cpu_list); i++) {
        t_cpu* cpu = list_get(cpu_list, i);
        if (string_equals_ignore_case(cpu->identificador, id)) {
            return cpu;
        }
    }
    return NULL;
}

t_cpu* buscar_cpu_por_socket_dispatch(int32_t socket) {
    for (int i = 0; i < list_size(cpu_list); i++) {
        t_cpu* cpu = list_get(cpu_list, i);
        if (cpu->socket_dispatch == socket) {
            return cpu;
        }
    }
    return NULL;
}


t_pcb* buscar_job_en_exec(int32_t jid) {
    for (int i = 0; i < list_size(cola_exec); i++) {
        t_pcb* job = list_get(cola_exec, i);
        if (job->JID == jid) {
            return job;
        }
    }
    return NULL;
}

t_pcb* remover_job_de_exec(int32_t jid) {
    for (int i = 0; i < list_size(cola_exec); i++) {
        t_pcb* job = list_get(cola_exec, i);
        if (job->JID == jid) {
            list_remove(cola_exec, i);
            return job;
        }
    }
    return NULL;
}



// DISPATCH [jid, contexto (14 x uint32), nro_rafaga]
void enviar_dispatch(t_cpu* cpu, t_pcb* job) {
    t_buffer* buf = buffer_create(sizeof(int32_t) * 2 + sizeof(t_contexto));
    buffer_add_int32(buf, job->JID);
    buffer_add(buf, job->contexto, sizeof(t_contexto));
    buffer_add_int32(buf, (int32_t) job->nro_rafaga);
    t_paquete* paquete = crear_paquete(DISPATCH, buf);
    enviar_paquete(paquete, cpu->socket_dispatch);
    log_debug(logger, "DISPATCH JID %d (ráfaga %u) a Core %s", job->JID, job->nro_rafaga, cpu->identificador);
}

// INTERRUPT [jid, nro_rafaga]
void enviar_interrupt(t_cpu* cpu, int32_t jid, uint32_t nro_rafaga) {
    if (cpu->socket_interrupt == -1) {
        log_warning(logger, "CPU %s sin socket interrupt.", cpu->identificador);
        return;
    }
    t_buffer* buf = buffer_create(sizeof(int32_t) * 2);
    buffer_add_int32(buf, jid);
    buffer_add_int32(buf, (int32_t) nro_rafaga);
    t_paquete* paquete = crear_paquete(INTERRUPT, buf);
    enviar_paquete(paquete, cpu->socket_interrupt);
}