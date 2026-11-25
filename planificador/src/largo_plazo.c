#include "planificador.h"

void* largo_plazo(void* arg) {
    log_info(logger, "Planificador de largo plazo iniciado.");
    planificar_largo_plazo();
    return NULL;
}

void planificar_largo_plazo(void) {
    while (inicio_modulo) {
        sem_wait(&sem_largo_plazo);
        if (!inicio_modulo) break;
        while (inicio_modulo) {
            sem_wait(&mutex_new);
            bool hay_new = !list_is_empty(cola_new);
            sem_post(&mutex_new);

            if (!hay_new) break;
            if (!puede_ingresar_nuevo_job()) break;

            sem_wait(&mutex_new);
            t_pcb* job = list_remove(cola_new, 0);   // FIFO
            sem_post(&mutex_new);

            __atomic_add_fetch(&jobs_en_memoria, 1, __ATOMIC_SEQ_CST);
            pasar_a_ready(job);
        }
    }
}

bool puede_ingresar_nuevo_job(void) {
    int32_t grado_max = config_get_int_value(config, "GRADO_MULTIPROGRAMACION");
    // Contador propio: sumar las colas daría de menos mientras un Job está pasando de una a otra
    int32_t total = __atomic_load_n(&jobs_en_memoria, __ATOMIC_SEQ_CST);

    log_debug(logger, "Grado multiprogramación: %d/%d", total, grado_max);

    return total < grado_max;
}
