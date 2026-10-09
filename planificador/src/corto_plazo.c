#include "planificador.h"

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
    t_job* job = list_remove(cola_ready, 0);
    sem_post(&mutex_ready);

    pasar_a_exec(job);

    cpu->ocupada = true;
    cpu->jid_ejecutando = job->JID;
    job->cpu_id = strdup(cpu->identificador);

    enviar_dispatch(cpu, job);

    //hilo que atiende la respuesta del core 
    pthread_t atender_cpu;
    pthread_create(&atender_cpu, NULL, (void*)atender_respuesta_cpu, cpu);
    pthread_detach(atender_cpu);

    //si el algoritmo es RR, lanzo el hilo del quantum
    char* algoritmo = config_get_string_value(config, "ALGORITMO_PLANIFICACION");
    if (string_equals_ignore_case(algoritmo, "RR")) {
        int32_t quantum_ms = config_get_int_value(config, "RR_QUANTUM");
        t_args_quantum* args = malloc(sizeof(t_args_quantum));
        args->job = job;
        args->cpu = cpu;
        args->quantum_ms = quantum_ms;
        pthread_t th_quantum;
        pthread_create(&th_quantum, NULL, controlar_quantum, args);
        pthread_detach(th_quantum);
    }
}

void planificar_fifo_corto_plazo(void) {
    while (1) {
        sem_wait(&mutex_cpu_list);
        t_cpu* cpu = buscar_cpu_libre();
        sem_post(&mutex_cpu_list);

        sem_wait(&mutex_ready);
        bool hay_job = !list_is_empty(cola_ready);
        sem_post(&mutex_ready);

        if (cpu == NULL || !hay_job) {
            sem_wait(&sem_corto_plazo);
            continue;
        }

        despachar_job(cpu);
    }
}


void planificar_rr_corto_plazo(void) {
    while (1) {
        sem_wait(&mutex_cpu_list);
        t_cpu* cpu = buscar_cpu_libre();
        sem_post(&mutex_cpu_list);

        sem_wait(&mutex_ready);
        bool hay_job = !list_is_empty(cola_ready);
        sem_post(&mutex_ready);

        if (cpu == NULL || !hay_job) {
            sem_wait(&sem_corto_plazo);
            continue;
        }

        despachar_job(cpu);
    }
}

void* controlar_quantum(void* arg) {
    t_args_quantum* args = (t_args_quantum*)arg;
    t_job* job = args->job;
    t_cpu* cpu = args->cpu;
    int32_t quantum_ms = args->quantum_ms;
    free(args);

    usleep(quantum_ms * 1000);   // usleep usa nano segundos,, por eso lo multipilico por mil, el quantum viene een milisegs

    sem_wait(&mutex_exec);
    bool sigue = (buscar_job_en_exec(job->JID) != NULL);
    sem_post(&mutex_exec);

    if (!sigue) return NULL;

    log_info(logger, "## (%d) - Desalojado por fin de quantum", job->JID);
    enviar_interrupt(cpu, job);
    return NULL;
}

void planificar_hrrn_corto_plazo(void) {
    while (1) {
        sem_wait(&mutex_cpu_list);
        t_cpu* cpu = buscar_cpu_libre();
        sem_post(&mutex_cpu_list);

        sem_wait(&mutex_ready);
        bool hay_job = !list_is_empty(cola_ready);
        sem_post(&mutex_ready);

        if (cpu == NULL || !hay_job) {
            sem_wait(&sem_corto_plazo);
            continue;
        }

        // Ordenar READY por prioridad HRRN descendente
        sem_wait(&mutex_ready);
        list_sort(cola_ready, hrrn_mayor_prioridad);
        t_job* elegido = list_get(cola_ready, 0);
        sem_post(&mutex_ready);

        double prioridad = calcular_hrrn(elegido);
        log_info(logger,  "## (%d) - Prioridad HRRN calculada: %.2f - Estimación próxima ráfaga: %.2f", elegido->JID, prioridad, elegido->rafaga_estimada);
        despachar_job(cpu);
    }
}

double calcular_hrrn(t_job* job) {
    if (job->rafaga_estimada <= 0) return 0.0;

    struct timespec ahora;
    clock_gettime(CLOCK_MONOTONIC, &ahora);

    uint64_t espera = (ahora.tv_sec  - job->ts_entrada_ready.tv_sec)  * 1000 +
        (ahora.tv_nsec - job->ts_entrada_ready.tv_nsec) / 1000000;

    return ((double)espera + job->rafaga_estimada) / job->rafaga_estimada;
}

bool hrrn_mayor_prioridad(void* a, void* b) {
    return calcular_hrrn((t_job*)a) >= calcular_hrrn((t_job*)b);
}

void actualizar_rafaga_estimada(t_job* job, uint64_t rafaga_real) {
    double alfa = config_get_double_value(config, "HRRN_ALFA");
    job->rafaga_estimada = alfa * (double)rafaga_real + (1.0 - alfa) * job->rafaga_estimada;
}