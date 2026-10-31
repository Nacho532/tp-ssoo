#include "labeler_service.h"
#include "planificador.h"
#include "planificador_to_placa.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

t_list* cola_labeler = NULL;
sem_t semaforo_labeler;
sem_t mutex_cola_labeler;

static void destruir_solicitud_labeler(t_solicitud_labeler* solicitud) {
    if (solicitud == NULL)
        return;
    free(solicitud->tramos);
    free(solicitud);
}

void labeler_encolar(int32_t jid, t_buffer* buffer) {
    t_solicitud_labeler* solicitud = malloc(sizeof(t_solicitud_labeler));
    solicitud->jid = jid;
    solicitud->tamanio_total = (uint32_t)buffer_read_int32(buffer);
    solicitud->cantidad_tramos = buffer_read_int32(buffer);
    solicitud->tramos = malloc(sizeof(t_tramo_labeler) * solicitud->cantidad_tramos);
    for (int32_t i = 0; i < solicitud->cantidad_tramos; i++) {
        solicitud->tramos[i].direccion_fisica = (uint32_t)buffer_read_int32(buffer);
        solicitud->tramos[i].tamanio = (uint32_t)buffer_read_int32(buffer);
    }
    sem_wait(&mutex_cola_labeler);
    list_add(cola_labeler, solicitud);
    sem_post(&mutex_cola_labeler);
    sem_post(&semaforo_labeler);
}

static bool leer_caracteres(uint32_t cantidad, char* destino) {
    uint32_t leidos = 0;
    while (leidos < cantidad) {
        int c = getchar();
        if (c == EOF)
            return false;
        if (c == '\n' || c == '\r') //enter separa lineas no cuenta como dato del pedido.
            continue;
        destino[leidos++] = (char)c;
    }
    return true;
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

void* labeler_procesar_pedidos(void* arg) {
    (void)arg;
    while (1) {
        sem_wait(&semaforo_labeler);
        sem_wait(&mutex_cola_labeler);
        t_solicitud_labeler* solicitud = list_remove(cola_labeler, 0);
        sem_post(&mutex_cola_labeler);
        if (solicitud == NULL)
            continue;
        int32_t jid = solicitud->jid;
        char* contenido = malloc(solicitud->tamanio_total);
        log_info(logger, "## (%d) inicia Labeler", jid);
        log_info(logger, "## (%d) - Ingrese %u caracteres:",jid, solicitud->tamanio_total);
        if (!leer_caracteres(solicitud->tamanio_total, contenido)) {
            log_error(logger,"## (%d) No se recibieron los caracteres del Labeler",jid);
            free(contenido);
            destruir_solicitud_labeler(solicitud);
            continue;
        }

        uint32_t offset = 0;
        bool escritura_ok = true;

        for (int32_t i = 0; i < solicitud->cantidad_tramos; i++) {
            t_tramo_labeler* tramo = &solicitud->tramos[i];
            if (!placa_escribir_memoria(jid,tramo->direccion_fisica,tramo->tamanio,contenido + offset)) {
                escritura_ok = false;
                break;
            }
            log_info(logger,"## (%d) - Escritura - Dirección Física: %u - Tamaño: %u",jid,tramo->direccion_fisica,tramo->tamanio);
            offset += tramo->tamanio;
        }
        free(contenido);
        if (!escritura_ok) {
            log_error(logger, "## (%d) Falló una escritura del Labeler",jid);
            destruir_solicitud_labeler(solicitud);
            continue;
        }

        if (!placa_deslockear_paginas(jid)) {
            log_error(logger,"## (%d) Falló el deslockeo de páginas",jid);
            destruir_solicitud_labeler(solicitud);
            continue;
        }

        log_info(logger, "## (%d) - Deslockeo de páginas", jid);

        t_pcb* job = buscar_job_en_blocked(jid);
        if (job != NULL) {
            log_info(logger,"## (%d) finalizó Labeler y pasa a READY",jid);
            pasar_a_ready(job);
        } else {
            log_error(logger,"## (%d) terminó Labeler pero no está en BLOCKED",jid);
        }
        destruir_solicitud_labeler(solicitud);
    }
    return NULL;
}

void labeler_iniciar(void) {
    cola_labeler = list_create();
    sem_init(&semaforo_labeler, 0, 0);
    sem_init(&mutex_cola_labeler, 0, 1);
    pthread_t hilo;
    pthread_create(&hilo, NULL, labeler_procesar_pedidos, NULL);
    pthread_detach(hilo);
}