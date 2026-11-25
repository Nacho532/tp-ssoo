#include "planificador.h"
#include <unistd.h>
#include "loader_service.h"
#include "labeler_service.h"
#include "logger_service.h"
#include "checkpoint.h"
#include <poll.h>

static void apagar_planificador(void) {
    inicio_modulo = false;
    sem_post(&sem_corto_plazo);
    sem_post(&sem_largo_plazo);
    loader_detener();
    labeler_detener();
    logger_service_detener();
    checkpoint_detener();

    if (fd_escucha_dispatch != -1) {
        liberar_conexion(fd_escucha_dispatch);
        fd_escucha_dispatch = -1;
    }
    if (fd_escucha_interrupt != -1) {
        liberar_conexion(fd_escucha_interrupt);
        fd_escucha_interrupt = -1;
    }

    interrumpir_sockets_controlados();
    esperar_hilos_controlados();

    t_list* colas[] = { cola_new, cola_ready, cola_exec, cola_blocked };
    for (size_t c = 0; c < sizeof(colas) / sizeof(colas[0]); c++) {
        for (int i = 0; colas[c] != NULL && i < list_size(colas[c]); i++) {
            t_pcb* job = list_get(colas[c], i);
            if (!placa_terminar_job(job->JID))
                log_error(logger, "No se pudo liberar en Placa el JID %d durante el cierre",
                          job->JID);
        }
    }
    finalizar_planificador();
    finalizar_control_hilos();
}

int main(int argc, char* argv[]) {
    if (argc < 3) {
        printf("Uso: ./bin/planificador [Archivo Config] [Path Job Inicial]\n");
        return EXIT_FAILURE;
    }

    char* path_config = argv[1];
    char* path_job_inicial = argv[2];

    if (!instalar_manejador_cierre()) {
        fprintf(stderr, "No se pudieron instalar los manejadores de SIGINT/SIGTERM\n");
        return EXIT_FAILURE;
    }
    iniciar_modulo(path_config);
    if (!inicio_modulo) {
        log_error(logger, "No se pudieron iniciar todos los servicios del Planificador");
        apagar_planificador();
        return EXIT_FAILURE;
    }

    // 2. Conectar a Placa y Storage
    socket_placa   = conectar_con_placa();
    socket_storage = conectar_con_storage();

    if (socket_placa == -1 || socket_storage == -1) {
        log_error(logger, "Fallo conexión con Placa o Storage. Abortando.");
        apagar_planificador();
        return EXIT_FAILURE;
    }
    // 3. Servidores
    fd_escucha_dispatch  = iniciar_servidor(config_get_string_value(config, "PUERTO_ESCUCHA"));
    fd_escucha_interrupt = iniciar_servidor(config_get_string_value(config, "PUERTO_ESCUCHA_INTERRUPT"));

    log_info(logger, "Servidor DISPATCH en puerto %s", config_get_string_value(config, "PUERTO_ESCUCHA"));
    log_info(logger, "Servidor INTERRUPT en puerto %s", config_get_string_value(config, "PUERTO_ESCUCHA_INTERRUPT"));

    //cores
    if (!crear_hilo_controlado(administrar_cpus_dispatch, NULL) ||
        !crear_hilo_controlado(administrar_cpus_interrupt, NULL)) {
        log_error(logger, "No se pudieron iniciar los servidores DISPATCH/INTERRUPT");
        apagar_planificador();
        return EXIT_FAILURE;
    }

    //planificadores
    if (!crear_hilo_controlado(largo_plazo, NULL)) {
        log_error(logger, "No se pudo iniciar el hilo de largo plazo");
        inicio_modulo = false;
    }
    
    if (!crear_hilo_controlado(corto_plazo, NULL)) {
        log_error(logger, "No se pudo iniciar el hilo de corto plazo");
        inicio_modulo = false;
    }
    if (!inicio_modulo) {
        log_error(logger, "No se pudieron iniciar los planificadores de largo y corto plazo");
        apagar_planificador();
        return EXIT_FAILURE;
    }

    //job inicial
    crear_y_encolar_job_inicial(path_job_inicial);

    while (!cierre_solicitado()) poll(NULL, 0, 250);
    log_info(logger, "Iniciando apagado ordenado del Planificador");
    apagar_planificador();
    return EXIT_SUCCESS;
}

void iniciar_modulo(char* path_config) {
    /* config = crear_config("kernel");
    logger = crear_log(config, "kernel");
    log_debug(logger, "Config y Logger creados correctamente.");
 */
    iniciar_logger_config(path_config);
    log_info(logger, "Iniciando Planificador");

    cola_new = list_create();
    cola_ready = list_create();
    cola_exec = list_create();
    cola_blocked = list_create();
    cpu_list = list_create();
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

    // Los hilos de servicios se crean al final: usan las colas, los semáforos e inicio_modulo
    loader_iniciar();
    labeler_iniciar();
    logger_service_iniciar();
    checkpoint_iniciar();
}

void crear_y_encolar_job_inicial(char* path_job_inicial) {
    log_debug(logger, "Creando Job inicial con path: %s", path_job_inicial);

    t_pcb* job = crear_proceso(path_job_inicial);
    if (placa_crear_job(job->JID, path_job_inicial)) {
        pasar_a_new(job);
    } else {
        log_error(logger, "Placa no pudo crear el Job inicial (JID %d)", job->JID);
        destruir_job(job);
    }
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

static int32_t contador_jid = 0;

static int32_t generar_jid(void) {
    // INIT_JOB puede llegar desde varios Cores a la vez
    return __atomic_fetch_add(&contador_jid, 1, __ATOMIC_SEQ_CST);
}

static uint64_t ms_desde(struct timespec inicio) {
    struct timespec ahora;
    clock_gettime(CLOCK_MONOTONIC, &ahora);
    int64_t ms = (int64_t)(ahora.tv_sec - inicio.tv_sec) * 1000 +
                 (ahora.tv_nsec - inicio.tv_nsec) / 1000000;
    return ms > 0 ? (uint64_t)ms : 0;
}

t_pcb* crear_proceso(char* path) {
    t_pcb* job = calloc(1, sizeof(t_pcb));
    job->JID = generar_jid();
    job->path = strdup(path);
    job->contexto = calloc(1, sizeof(t_contexto));
    job->estado_actual = NEW;
    job->estadisticas = calloc(1, sizeof(t_estadisticas));
    job->reservas = list_create();
    job->rafaga_estimada = config_get_double_value(config, "ESTIMACION_INICIAL");
    clock_gettime(CLOCK_MONOTONIC, &job->ts_creacion);
    return job;
}

void destruir_job(t_pcb* job) {
    if (job->rafaga_actual != NULL) temporal_destroy(job->rafaga_actual);
    list_destroy_and_destroy_elements(job->reservas, free);
    free(job->cpu_id);
    free(job->path);
    free(job->contexto);
    free(job->estadisticas);
    free(job);
}

void registrar_alloc(t_pcb* job, uint32_t direccion_logica, uint32_t tamanio) {
    t_reserva_job* reserva = malloc(sizeof(t_reserva_job));
    reserva->direccion_logica = direccion_logica;
    reserva->tamanio = tamanio;
    list_add(job->reservas, reserva);

    job->estadisticas->memoria_dinamica_actual += tamanio;
    if (job->estadisticas->memoria_dinamica_actual > job->estadisticas->memoria_dinamica_maxima)
        job->estadisticas->memoria_dinamica_maxima = job->estadisticas->memoria_dinamica_actual;
}

void registrar_free(t_pcb* job, uint32_t direccion_logica) {
    for (int i = 0; i < list_size(job->reservas); i++) {
        t_reserva_job* reserva = list_get(job->reservas, i);
        if (reserva->direccion_logica != direccion_logica) continue;

        job->estadisticas->memoria_dinamica_actual -= reserva->tamanio;
        list_remove(job->reservas, i);
        free(reserva);
        return;
    }
}


void pasar_a_new(t_pcb* job) {
    job->estado_actual = NEW;
    // Se loguea antes de encolar: una vez en la cola, otro hilo ya puede tomar el Job
    log_info(logger, "## (%d) Se crea el Job - Estado: NEW", job->JID);

    sem_wait(&mutex_new);
    list_add(cola_new, job);
    sem_post(&mutex_new);

    sem_post(&sem_largo_plazo);
}



void pasar_a_ready(t_pcb* job) {
    STATE anterior = job->estado_actual;

    if (anterior == BLOCKED) {
        sem_wait(&mutex_blocked);
        list_remove_element(cola_blocked, job);
        sem_post(&mutex_blocked);
    } else if (anterior == NEW) {
        job->estadisticas->tiempo_en_new = ms_desde(job->ts_creacion);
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

    job->estadisticas->tiempo_en_ready += ms_desde(job->ts_entrada_ready);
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

    log_info(logger,"## (%d) Pasa del estado %s al estado BLOCKED",job->JID, estado_to_string(anterior));

    sem_wait(&mutex_blocked);
    list_add(cola_blocked, job);
    sem_post(&mutex_blocked);
}

// El Job deja de existir: no usar el puntero después de llamar a esta función
void pasar_a_exit(t_pcb* job, const char* motivo) {
    STATE anterior = job->estado_actual;

    if (anterior == BLOCKED) {
        sem_wait(&mutex_blocked);
        list_remove_element(cola_blocked, job);
        sem_post(&mutex_blocked);
    }

    job->estado_actual = EXIT;
    job->estadisticas->tiempo_total = ms_desde(job->ts_creacion);

    log_info(logger, "## (%d) Pasa del estado %s al estado EXIT", job->JID, estado_to_string(anterior));

    if (!placa_terminar_job(job->JID))
        log_error(logger, "## (%d) La Placa no pudo liberar la memoria del Job", job->JID);

    t_estadisticas* e = job->estadisticas;
    log_info(logger, "## (%d) finalizó su ejecución con motivo de %s. Estadísticas: "
             "Tiempo total: %llu ms - Tiempo en READY: %llu ms - Tiempo en NEW: %llu ms - "
             "Memoria dinámica máxima: %u bytes - Syscalls: %u - Page Faults: %u - "
             "Transiciones READY a EXEC: %u",
             job->JID, motivo,
             (unsigned long long)e->tiempo_total,
             (unsigned long long)e->tiempo_en_ready,
             (unsigned long long)e->tiempo_en_new,
             e->memoria_dinamica_maxima, e->cantidad_syscalls,
             e->cantidad_page_faults, e->cantidad_transiciones);

    destruir_job(job);

    // Se liberó un lugar de multiprogramación: despertar al largo plazo para que ingrese Jobs de NEW.
    __atomic_sub_fetch(&jobs_en_memoria, 1, __ATOMIC_SEQ_CST);
    sem_post(&sem_largo_plazo);
}

static t_pcb* buscar_job_en_blocked(int32_t jid) {
    t_pcb* encontrado = NULL;
    sem_wait(&mutex_blocked);
    for (int i = 0; i < list_size(cola_blocked); i++) {
        t_pcb* job = list_get(cola_blocked, i);
        if (job->JID == jid) {
            encontrado = job;
            break;
        }
    }
    sem_post(&mutex_blocked);
    return encontrado;
}

void finalizar_pedido_bloqueante(int32_t jid, const char* operacion, bool exito,
                                 const char* motivo_error, bool deslockear) {
    // Las páginas quedan lockeadas hasta que termina la operación, haya salido bien o mal
    if (deslockear) {
        if (placa_deslockear_paginas(jid)) {
            log_info(logger, "## (%d) - Deslockeo de páginas", jid);
        } else {
            log_error(logger, "## (%d) Falló el deslockeo de páginas", jid);
            if (exito) {
                exito = false;
                motivo_error = "ERROR_MEMORIA";
            }
        }
    }

    t_pcb* job = buscar_job_en_blocked(jid);
    if (job == NULL) {
        log_error(logger, "## (%d) terminó %s pero no está en BLOCKED", jid, operacion);
        return;
    }

    if (exito) {
        log_info(logger, "## (%d) finalizó %s y pasa a READY", jid, operacion);
        pasar_a_ready(job);
    } else {
        log_error(logger, "## (%d) Falló %s", jid, operacion);
        pasar_a_exit(job, motivo_error);
    }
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
    // Copias locales: apenas sale el DISPATCH, otro hilo puede recibir el contexto y liberar el Job
    int32_t jid = job->JID;
    uint32_t nro_rafaga = job->nro_rafaga;
    t_buffer* buf = buffer_create(sizeof(int32_t) * 2 + sizeof(t_contexto));
    buffer_add_int32(buf, job->JID);
    buffer_add(buf, job->contexto, sizeof(t_contexto));
    buffer_add_int32(buf, (int32_t) job->nro_rafaga);
    t_paquete* paquete = crear_paquete(DISPATCH, buf);
    enviar_paquete(paquete, cpu->socket_dispatch);
    log_debug(logger, "DISPATCH JID %d (ráfaga %u) a Core %s", jid, nro_rafaga, cpu->identificador);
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