#include "planificador.h"

void* largo_plazo(void* arg) {
    log_info(logger, "Planificador de largo plazo iniciado.");
    planificar_largo_plazo();
    return NULL;
}

void planificar_largo_plazo(void) {
    while (1) {
        sem_wait(&sem_largo_plazo);
            log_info(logger, "PRIMER WHILE DE LP");

        while (1) {
            log_info(logger, "2DO WHILE DE LP");
            sem_wait(&mutex_new);
            bool hay_new = !list_is_empty(cola_new);
            sem_post(&mutex_new);

            if (!hay_new) break;
            if (!puede_ingresar_nuevo_job()) break;

            sem_wait(&mutex_new);
            t_pcb* job = list_remove(cola_new, 0);   // FIFO
            sem_post(&mutex_new);

            pasar_a_ready(job);
        }
    }
}

bool puede_ingresar_nuevo_job(void) {
    int32_t grado_max = config_get_int_value(config, "GRADO_MULTIPROGRAMACION");

    sem_wait(&mutex_ready);
    int32_t en_ready = list_size(cola_ready);
    sem_post(&mutex_ready);

    sem_wait(&mutex_exec);
    int32_t en_exec = list_size(cola_exec);
    sem_post(&mutex_exec);

    sem_wait(&mutex_blocked);
    int32_t en_blocked = list_size(cola_blocked);
    sem_post(&mutex_blocked);

    int32_t total = en_ready + en_exec + en_blocked;

    log_debug(logger, "Grado multiprogramación: %d/%d (R:%d E:%d B:%d)", total, grado_max, en_ready, en_exec, en_blocked);

    return total < grado_max;
}