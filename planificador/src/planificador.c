#include "planificador.h"

int main(int argc, char* argv[]) {
    if (argc < 3) {
        printf("Uso: ./bin/planificador [Archivo Config] [Path Job Inicial]\n");
        return EXIT_FAILURE;
    }

    char* path_config = argv[1];
    char* path_job_inicial = argv[2];

    // 2. Conectar a Placa y Storage
    socket_placa   = conectar_con_placa();
    socket_storage = conectar_con_storage();

    if (socket_placa == -1 || socket_storage == -1) {
        log_error(logger, "Fallo conexión con Placa o Storage. Abortando.");
        return EXIT_FAILURE;
    }

    iniciar_modulo(path_config);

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

    //esperar tecla para salir y finalizar
    getchar();

    inicio_modulo = false;
    finalizar_planificador();
    return EXIT_SUCCESS;
}

void iniciar_modulo(char* path_config) {
    config = crear_config("kernel");
    logger = crear_log(config, "kernel");
    log_debug(logger, "Config y Logger creados correctamente.");

    iniciar_logger_config(path_config);
    log_info(logger, "Iniciando Planificado"); //poner el path del job incial.

    cola_new = list_create();
    cola_ready = list_create();
    cola_exec = list_create();
    cola_blocked = list_create();
    cpu_list = list_create();


    sem_init(&mutex_new, 0, 0);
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

    t_job* job = crear_proceso(path_job_inicial);
    enviar_crear_job_a_placa(job->JID, path_job_inicial);
    pasar_a_new(job);
}

char* estado_to_string(t_estado estado) {
    switch (estado) {
        case NEW:     return "NEW";
        case READY:   return "READY";
        case EXEC:    return "EXEC";
        case BLOCKED: return "BLOCKED";
        case EXIT:    return "EXIT";
        default:      return "";
    }
}

t_job* crear_proceso(char* path) {
    t_job* job = malloc(sizeof(t_job));
    job->JID = contador_JID++;
    job->path = strdup(path);
    job->contexto = calloc(1, sizeof(t_contexto));
    job->pc = 0;
    job->estado_actual = NEW;
    job->rafaga_estimada = config_get_int_value(config, "ESTIMACION_INICIAL");
    job->rafaga_actual = NULL;
    job->fue_desalojado_por_quantum = false;
    job->cpu_id = NULL;
    clock_gettime(CLOCK_MONOTONIC, &job->ts_entrada_ready);

    job->estadisticas = calloc(1, sizeof(t_estadisticas));
    clock_gettime(CLOCK_MONOTONIC, &job->estadisticas->ts_inicio);
    job->estadisticas->tiempo_en_new = temporal_create(); //arranca corriendo
    job->estadisticas->tiempo_en_ready = temporal_create();
    temporal_stop(job->estadisticas->tiempo_en_ready); // todavía no está en READY

    log_info(logger, "## (%d) Se crea el Job - Estado: NEW", job->JID);
    return job;
}


void pasar_a_new(t_job* job) {
    job->estado_actual = NEW;
    if (job->estadisticas->tiempo_en_new == NULL) {
        job->estadisticas->tiempo_en_new = temporal_create();
    } else {
        temporal_resume(job->estadisticas->tiempo_en_new);
    }

    sem_wait(&mutex_new);
    list_add(cola_new, job);
    sem_post(&mutex_new);

    log_info(logger, "## (%d) Pasa al estado NEW", job->JID);
    sem_post(&sem_largo_plazo);
}

void pasar_a_ready(t_job* job) {
    t_estado anterior = job->estado_actual;
    job->estado_actual = READY;

    //freno el contador de NEW si venía de ahí
    if (anterior == NEW && job->estadisticas->tiempo_en_new) {
        temporal_stop(job->estadisticas->tiempo_en_new);
    }

    //acumular tiempo en ready
    if (job->estadisticas->tiempo_en_ready == NULL) {
        job->estadisticas->tiempo_en_ready = temporal_create();
    } else {
        temporal_resume(job->estadisticas->tiempo_en_ready);
    }

    // HRRN: registrar entrada a READY --> chequear est.
    clock_gettime(CLOCK_MONOTONIC, &job->ts_entrada_ready);

    sem_wait(&mutex_ready);
    list_add(cola_ready, job);   // ← RR: al final
    sem_post(&mutex_ready);

    log_info(logger, "## (%d) Pasa del estado %s al estado READY", job->JID, estado_to_string(anterior));

    sem_post(&sem_corto_plazo);
}

void pasar_a_exec(t_job* job) {
    t_estado anterior = job->estado_actual;
    job->estado_actual = EXEC;

    if (job->estadisticas->tiempo_en_ready) {
        temporal_stop(job->estadisticas->tiempo_en_ready);
    }

    // HRRN: arrancar/retomar ráfaga actual --> chequear esto.
    if (job->rafaga_actual == NULL) {
        job->rafaga_actual = temporal_create();
    } else {
        temporal_resume(job->rafaga_actual);
    }

    sem_wait(&mutex_exec);
    list_add(cola_exec, job);
    sem_post(&mutex_exec);

    job->estadisticas->cantidad_transiciones_ready_exec++;

    log_info(logger, "## (%d) Pasa del estado %s al estado EXEC", job->JID, estado_to_string(anterior));
}

//me quede aca
void pasar_a_blocked(t_job* job) {
    t_estado anterior = job->estado_actual;
    job->estado_actual = BLOCKED;

    if (job->rafaga_actual) temporal_stop(job->rafaga_actual);

    sem_wait(&mutex_blocked);
    list_add(cola_blocked, job);
    sem_post(&mutex_blocked);

    log_info(logger, "## (%d) Pasa del estado %s al estado BLOCKED", job->JID, estado_to_string(anterior));
}

void pasar_a_exit(t_job* job) {
    t_estado anterior = job->estado_actual;
    job->estado_actual = EXIT;

    if (job->rafaga_actual) temporal_stop(job->rafaga_actual);
    if (job->estadisticas->tiempo_en_ready) temporal_stop(job->estadisticas->tiempo_en_ready);
    if (job->estadisticas->tiempo_en_new)   temporal_stop(job->estadisticas->tiempo_en_new);

    clock_gettime(CLOCK_MONOTONIC, &job->estadisticas->ts_fin);

    uint64_t total_ms = (job->estadisticas->ts_fin.tv_sec  - job->estadisticas->ts_inicio.tv_sec)  * 1000 +
        (job->estadisticas->ts_fin.tv_nsec - job->estadisticas->ts_inicio.tv_nsec) / 1000000;

    uint64_t ready_ms = temporal_gettime(job->estadisticas->tiempo_en_ready);
    uint64_t new_ms   = temporal_gettime(job->estadisticas->tiempo_en_new);

    log_info(logger,
        "## (%d) finalizó su ejecución con motivo de EXIT. "
        "Estadísticas: Tiempo total: %lu ms | Tiempo en READY: %lu ms | "
        "Tiempo en NEW: %lu ms | Memoria dinámica máxima: %u | "
        "Syscalls: %u | Page Faults: %u | Transiciones READY→EXEC: %u",
        job->JID, total_ms, ready_ms, new_ms,
        job->estadisticas->memoria_dinamica_maxima,
        job->estadisticas->cantidad_syscalls_solicitadas,
        job->estadisticas->cantidad_page_faults_generados,
        job->estadisticas->cantidad_transiciones_ready_exec);

    log_info(logger, "## (%d) Pasa del estado %s al estado EXIT",
             job->JID, estado_to_string(anterior));

    // Liberar temporales
    temporal_destroy(job->estadisticas->tiempo_en_ready);
    temporal_destroy(job->estadisticas->tiempo_en_new);
    if (job->rafaga_actual) temporal_destroy(job->rafaga_actual);

    //avisar al largo plazo para ingresar un nuevo job.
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

t_job* buscar_job_en_exec(int32_t jid) {
    for (int i = 0; i < list_size(cola_exec); i++) {
        t_job* job = list_get(cola_exec, i);
        if (job->JID == jid) {
            return job;
        }
    }
    return NULL;
}

t_job* remover_job_de_exec(int32_t jid) {
    for (int i = 0; i < list_size(cola_exec); i++) {
        t_job* job = list_get(cola_exec, i);
        if (job->JID == jid) {
            list_remove(cola_exec, i);
            return job;
        }
    }
    return NULL;
}


void enviar_dispatch(t_cpu* cpu, t_job* job) {
    t_buffer* buf = buffer_create(sizeof(int32_t) + sizeof(t_contexto));
    buffer_add_int32(buf, job->JID);
    buffer_add(buf, job->contexto, sizeof(t_contexto));
    t_paquete* paquete = crear_paquete(DISPATCH, buf);
    enviar_paquete(paquete, cpu->socket_dispatch);
}

void enviar_interrupt(t_cpu* cpu, t_job* job) {
    if (cpu->socket_interrupt == -1) {
        log_warning(logger, "CPU %s sin socket interrupt.", cpu->identificador);
        return;
    }
    t_buffer* buf = buffer_create(sizeof(int32_t));
    buffer_add_int32(buf, job->JID);
    t_paquete* paquete = crear_paquete(INTERRUPT, buf);
    enviar_paquete(paquete, cpu->socket_interrupt);
}