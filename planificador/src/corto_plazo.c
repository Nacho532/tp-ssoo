#include "planificador.h"
#include <time.h>

void* corto_plazo(void* arg) {
    char* algoritmo = config_get_string_value(config, "ALGORITMO_PLANIFICACION");
    log_info(logger, "Planificador de corto plazo iniciado. Algoritmo: %s", algoritmo);

    if (string_equals_ignore_case(algoritmo, "FIFO")) {
        planificar_fifo_corto_plazo();
    } else if (string_equals_ignore_case(algoritmo, "RR")) {
        planificar_rr_corto_plazo();
    } else if (string_equals_ignore_case(algoritmo, "HRRN")) {
        planificar_hrrn_corto_plazo();
    } else {
        log_error(logger, "Algoritmo desconocido: %s", algoritmo);
    }
    return NULL;
}

void despachar_job(t_cpu* cpu) {
    
    sem_wait(&mutex_ready);
    t_pcb* job = list_remove(cola_ready, 0);
    sem_post(&mutex_ready);

    // Antes de pasarlo a EXEC: así ningún hilo de quantum lo ve con el número viejo
    job->nro_rafaga++;
    pasar_a_exec(job);

    cpu->ocupada = true;
    cpu->jid_ejecutando = job->JID;
    job->cpu_id = strdup(cpu->identificador);

    // Copias locales: después del DISPATCH el Job puede volver y cambiar (o liberarse) en otro hilo
    int32_t jid = job->JID;
    uint32_t nro_rafaga = job->nro_rafaga;
    enviar_dispatch(cpu, job);

    //si el algoritmo es RR, lanzo el hilo del quantum
    char* algoritmo = config_get_string_value(config, "ALGORITMO_PLANIFICACION");
    if (string_equals_ignore_case(algoritmo, "RR")) {
        int32_t quantum_ms = config_get_int_value(config, "RR_QUANTUM");
        t_args_quantum* args = malloc(sizeof(t_args_quantum));
        if (args == NULL) {
            log_error(logger, "No se pudo reservar el argumento del temporizador RR");
            enviar_interrupt(cpu, jid, nro_rafaga);
            return;
        }
        args->jid = jid;
        args->nro_rafaga = nro_rafaga;
        args->cpu = cpu;
        args->quantum_ms = quantum_ms;
        if (!crear_hilo_controlado(controlar_quantum, args)) {
            log_error(logger, "No se pudo iniciar el temporizador RR");
            free(args);
            enviar_interrupt(cpu, jid, nro_rafaga);
        }
    }
}

void planificar_fifo_corto_plazo(void) {
    while (inicio_modulo) {
        // mutex_cpu_list se mantiene hasta terminar el despacho: así un Core no puede
        // desconectarse entre que se lo elige y se le asigna el Job
        sem_wait(&mutex_cpu_list);
        t_cpu* cpu = buscar_cpu_libre();

        sem_wait(&mutex_ready);
        bool hay_job = !list_is_empty(cola_ready);
        sem_post(&mutex_ready);

        if (cpu == NULL || !hay_job) {
            sem_post(&mutex_cpu_list);
            sem_wait(&sem_corto_plazo);
            continue;
        }

        despachar_job(cpu);
        sem_post(&mutex_cpu_list);
    }
}


void planificar_rr_corto_plazo(void) {
    while (inicio_modulo) {
        // mutex_cpu_list se mantiene hasta terminar el despacho: así un Core no puede
        // desconectarse entre que se lo elige y se le asigna el Job
        sem_wait(&mutex_cpu_list);
        t_cpu* cpu = buscar_cpu_libre();

        sem_wait(&mutex_ready);
        bool hay_job = !list_is_empty(cola_ready);
        sem_post(&mutex_ready);

        if (cpu == NULL || !hay_job) {
            sem_post(&mutex_cpu_list);
            sem_wait(&sem_corto_plazo);
            continue;
        }

        despachar_job(cpu);
        sem_post(&mutex_cpu_list);
    }
}

void* controlar_quantum(void* arg) {
    t_args_quantum* args = (t_args_quantum*)arg;
    int32_t jid = args->jid;
    uint32_t nro_rafaga = args->nro_rafaga;
    t_cpu* cpu = args->cpu;
    int32_t quantum_ms = args->quantum_ms > 0 ? args->quantum_ms : 0;
    free(args);


    // Momento exacto en que vence el quantum, con reloj monotónico
    struct timespec ahora, deadline;
    clock_gettime(CLOCK_MONOTONIC, &deadline);
    deadline.tv_sec  += quantum_ms / 1000;
    deadline.tv_nsec += (long)(quantum_ms % 1000) * 1000000L;
    if (deadline.tv_nsec >= 1000000000L) {
        deadline.tv_sec++;
        deadline.tv_nsec -= 1000000000L;
    }

    // Duerme de a 10 ms como máximo, pero mide el tiempo real en cada vuelta
    while (inicio_modulo) {
        clock_gettime(CLOCK_MONOTONIC, &ahora);
        long restante_ms = (deadline.tv_sec - ahora.tv_sec) * 1000L
                         + (deadline.tv_nsec - ahora.tv_nsec) / 1000000L;
        if (restante_ms <= 0) break;
        usleep((useconds_t)((restante_ms > 10 ? 10 : restante_ms) * 1000));
    }
    if (!inicio_modulo) return NULL;

    // Solo se interrumpe si el Job sigue en EXEC en la MISMA ráfaga: si se bloqueó y
    // volvió a EXEC antes de que venza este timer, la ráfaga nueva tiene su propio quantum.
    sem_wait(&mutex_exec);
    t_pcb* job = buscar_job_en_exec(jid);
    bool sigue = (job != NULL && job->nro_rafaga == nro_rafaga);
    sem_post(&mutex_exec);

    if (!sigue) return NULL;

    // El log "Desalojado por fin de quantum" se emite al recibir el contexto con motivo INTERRUPCION
    enviar_interrupt(cpu, jid, nro_rafaga);
    return NULL;
}

void planificar_hrrn_corto_plazo(void) {
    while (inicio_modulo) {
        // mutex_cpu_list se mantiene hasta terminar el despacho: así un Core no puede
        // desconectarse entre que se lo elige y se le asigna el Job
        sem_wait(&mutex_cpu_list);
        t_cpu* cpu = buscar_cpu_libre();

        sem_wait(&mutex_ready);
        bool hay_job = !list_is_empty(cola_ready);
        sem_post(&mutex_ready);

        if (cpu == NULL || !hay_job) {
            sem_post(&mutex_cpu_list);
            sem_wait(&sem_corto_plazo);
            continue;
        }

        // Ordenar READY por prioridad HRRN descendente
        sem_wait(&mutex_ready);
        list_sort(cola_ready, hrrn_mayor_prioridad);
        t_pcb* elegido = list_get(cola_ready, 0);
        sem_post(&mutex_ready);

        double prioridad = calcular_hrrn(elegido);
        log_info(logger,  "## (%d) - Prioridad HRRN calculada: %.2f - Estimación próxima ráfaga: %.2f", elegido->JID, prioridad, elegido->rafaga_estimada);
        despachar_job(cpu);
        sem_post(&mutex_cpu_list);
    }
}

double calcular_hrrn(t_pcb* job) {
    // Con estimación 0 se usa un valor mínimo: queda con prioridad muy alta sin dividir por cero
    double estimacion = job->rafaga_estimada > 0.001 ? job->rafaga_estimada : 0.001;

    struct timespec ahora;
    clock_gettime(CLOCK_MONOTONIC, &ahora);

    uint64_t espera = (ahora.tv_sec  - job->ts_entrada_ready.tv_sec)  * 1000 +
        (ahora.tv_nsec - job->ts_entrada_ready.tv_nsec) / 1000000;

    return ((double)espera + estimacion) / estimacion;
}

bool hrrn_mayor_prioridad(void* a, void* b) {
    return calcular_hrrn((t_pcb*)a) >= calcular_hrrn((t_pcb*)b);
}

void actualizar_rafaga_estimada(t_pcb* job, uint64_t rafaga_real) {
    double alfa = config_get_double_value(config, "HRRN_ALFA");
    job->rafaga_estimada = alfa * (double)rafaga_real + (1.0 - alfa) * job->rafaga_estimada;
}