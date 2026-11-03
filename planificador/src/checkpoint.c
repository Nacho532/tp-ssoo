#include "checkpoint.h"
#include "planificador.h"
#include "planificador_to_placa.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>

t_list* cola_checkpoints = NULL;
sem_t semaforo_checkpoints;
sem_t mutex_cola_checkpoints;


static void destruir_solicitud_checkpoint(
    t_solicitud_checkpoint* solicitud
) {
    if (solicitud == NULL)
        return;

    free(solicitud->nombre_checkpoint);
    free(solicitud->tramos);
    free(solicitud);
}


/*
 Formato buffer => nombre del checkpoint -> tamaño total -> cantidad de tramos -> dirección física y tamaño tramo
 */
void checkpoint_encolar(int32_t jid, t_buffer* buffer) {

    t_solicitud_checkpoint* solicitud =
        malloc(sizeof(t_solicitud_checkpoint));

    if (solicitud == NULL)
        return;

    solicitud->jid = jid;
    int32_t longitud_nombre = 0;
    solicitud->nombre_checkpoint =
buffer_read_string(buffer, &longitud_nombre);

    if (solicitud->nombre_checkpoint == NULL) {
        destruir_solicitud_checkpoint(solicitud);
        return;
    }

    solicitud->tam_total =(uint32_t) buffer_read_int32(buffer);

    solicitud->cantidad_tramos =buffer_read_int32(buffer);

    if (solicitud->cantidad_tramos <= 0) {
        destruir_solicitud_checkpoint(solicitud);
        return;
    }

    solicitud->tramos = malloc(sizeof(t_tramo_checkpoint) * solicitud->cantidad_tramos);

    if (solicitud->tramos == NULL) {
        destruir_solicitud_checkpoint(solicitud);
        return;
    }

    for (int32_t i = 0; i < solicitud->cantidad_tramos; i++) {

        solicitud->tramos[i].direccion_fisica =
            (uint32_t) buffer_read_int32(buffer);

        solicitud->tramos[i].tamanio =
            (uint32_t) buffer_read_int32(buffer);
    }

    sem_wait(&mutex_cola_checkpoints);

    list_add(cola_checkpoints, solicitud);

    sem_post(&mutex_cola_checkpoints);

    sem_post(&semaforo_checkpoints);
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


/*
 * Esta función todavía depende de que implementes
 * la comunicación saliente con Storage.
 *
 * Debe enviar:
 * - JID
 * - Nombre del checkpoint
 * - Tamaño total
 * - Contenido leído de Placa
 *
 * Devuelve true si Storage confirmó el guardado.
 */
static bool storage_guardar_checkpoint(
    int32_t jid,
    char* nombre_checkpoint,
    uint32_t tamanio,
    void* contenido
) {
    /*
     * PENDIENTE:
     * Implementar envío al Storage.
     *
     * Ejemplo futuro:
     * return enviar_checkpoint_a_storage(
     *     jid,
     *     nombre_checkpoint,
     *     tamanio,
     *     contenido
     * );
     */

    log_error(logger, "## (%d) Storage todavía no está implementado", jid);

    return false;
}


void* checkpoint_procesar_pedidos(void* arg) {

    (void)arg;

    while (1) {

        sem_wait(&semaforo_checkpoints);

        sem_wait(&mutex_cola_checkpoints);

        t_solicitud_checkpoint* solicitud =
            list_remove(cola_checkpoints, 0);

        sem_post(&mutex_cola_checkpoints);

        if (solicitud == NULL)
            continue;

        int32_t jid = solicitud->jid;

        log_info(
            logger,
            "## (%d) inicia SAVE_CHECKPOINT: %s",
            jid,
            solicitud->nombre_checkpoint
        );

        /*
         * Reservar espacio para almacenar todos los bytes
         * que se van a leer desde Placa.
         */
        char* contenido = malloc(solicitud->tam_total);

        if (contenido == NULL) {

            log_error(
                logger,
                "## (%d) No se pudo reservar memoria para el checkpoint",
                jid
            );

            destruir_solicitud_checkpoint(solicitud);
            continue;
        }


        uint64_t suma_tamanios = 0;

        for (int32_t i = 0; i < solicitud->cantidad_tramos; i++) {
            suma_tamanios += solicitud->tramos[i].tamanio;
        }

        if (suma_tamanios != solicitud->tam_total) {

            log_error(logger,"## (%d) El tamaño de los tramos no coincide con el tamaño total",jid);

            free(contenido);
            destruir_solicitud_checkpoint(solicitud);
            continue;
        }

        uint32_t offset = 0;
        bool lectura_ok = true;

        for (int32_t i = 0; i < solicitud->cantidad_tramos; i++) {

            t_tramo_checkpoint* tramo = &solicitud->tramos[i];

            if (!placa_leer_memoria(
                    jid,
                    tramo->direccion_fisica,
                    tramo->tamanio,
                    contenido + offset
                )) {

                lectura_ok = false;
                break;
            }

            log_info(logger,"## (%d) - Lectura - Dirección Física: %u - Tamaño: %u",jid,tramo->direccion_fisica,tramo->tamanio);
            offset += tramo->tamanio;
        }

        if (!lectura_ok) {
            log_error(logger,"## (%d) Falló una lectura de memoria del Checkpoint",jid);
            free(contenido);
            destruir_solicitud_checkpoint(solicitud);
            continue;
        }

        bool guardado_ok = storage_guardar_checkpoint(
            jid,
            solicitud->nombre_checkpoint,
            solicitud->tam_total,
            contenido
        );

        free(contenido);

        if (!guardado_ok) {

            log_error(logger,"## (%d) No se pudo guardar el checkpoint '%s'",jid, solicitud->nombre_checkpoint);
            destruir_solicitud_checkpoint(solicitud);
            continue;
        }

        if (!placa_deslockear_paginas(jid)) {
            log_error(logger,"## (%d) Falló el deslockeo de páginas",jid);
            destruir_solicitud_checkpoint(solicitud);
            continue;
        }

        log_info(logger,"## (%d) - Deslockeo de páginas",jid);

        t_pcb* job = buscar_job_en_blocked(jid);

        if (job != NULL) {
            log_info(logger,"## (%d) finalizó SAVE_CHECKPOINT y pasa a READY",jid);
            pasar_a_ready(job);
        } else {
            log_error(logger,"## (%d) terminó SAVE_CHECKPOINT pero no está en BLOCKED",jid);
        }

        destruir_solicitud_checkpoint(solicitud);
    }
    return NULL;
}

void checkpoint_iniciar(void) {
    cola_checkpoints = list_create();
    sem_init(&semaforo_checkpoints, 0, 0);
    sem_init(&mutex_cola_checkpoints, 0, 1);
    pthread_t hilo;
    pthread_create(&hilo,NULL,checkpoint_procesar_pedidos,NULL);
    pthread_detach(hilo);
}