#include "logger_service.h"
#include "planificador.h"
#include "planificador_to_placa.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>

t_list* cola_logger_service = NULL;
sem_t semaforo_logger_service;
sem_t mutex_cola_logger_service;

static void destruir_solicitud_logger(t_solicitud_logger* solicitud) {
    if (solicitud == NULL)
        return;
    free(solicitud->tramos);
    free(solicitud);
}

void logger_encolar(int32_t jid, t_buffer* buffer) {
    t_solicitud_logger* solicitud = malloc(sizeof(t_solicitud_logger));
    solicitud->jid = jid;
    solicitud->tamanio_total = (uint32_t)buffer_read_int32(buffer);
    solicitud->cantidad_tramos = buffer_read_int32(buffer);
    solicitud->tramos = malloc(sizeof(t_tramo_logger) * solicitud->cantidad_tramos);
    for (int32_t i = 0; i < solicitud->cantidad_tramos; i++) {
        solicitud->tramos[i].direccion_fisica = (uint32_t)buffer_read_int32(buffer);
        solicitud->tramos[i].tamanio = (uint32_t)buffer_read_int32(buffer);
    }
    sem_wait(&mutex_cola_logger_service);
    list_add(cola_logger_service, solicitud);
    sem_post(&mutex_cola_logger_service);
    sem_post(&semaforo_logger_service);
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

static bool guardar_reporte(int32_t jid, const char* contenido_hex) {
    char* path_reportes = config_get_string_value(config, "PATH_REPORTES");
    FILE* archivo = fopen(path_reportes, "a");
    if (archivo == NULL) {
        log_error(logger,"No se pudo abrir el archivo de reportes: %s",path_reportes);
        return false;
    }
    fprintf(archivo, "## (%d) - %s\n", jid, contenido_hex);
    fclose(archivo);
    return true;
}

void* logger_procesar_pedidos(void* arg) {
    (void)arg;
    while (1) {
        sem_wait(&semaforo_logger_service);
        sem_wait(&mutex_cola_logger_service);
        t_solicitud_logger* solicitud = list_remove(cola_logger_service, 0);
        sem_post(&mutex_cola_logger_service);
        if (solicitud == NULL)
            continue;
        int32_t jid = solicitud->jid;
        char* contenido = malloc(solicitud->tamanio_total);
        uint32_t offset = 0;
        bool lectura_ok = true;
        log_info(logger, "## (%d) inicia Logger", jid);
        for (int32_t i = 0; i < solicitud->cantidad_tramos; i++) {
            t_tramo_logger* tramo = &solicitud->tramos[i];
            char* bytes = malloc(tramo->tamanio);
            if (!placa_leer_memoria(jid, tramo->direccion_fisica,tramo->tamanio,bytes)) {
                lectura_ok = false;
                free(bytes);
                break;
            }
            memcpy(contenido + offset, bytes, tramo->tamanio);
            log_info(logger,"## (%d) - Lectura - Dirección Física: %u - Tamaño: %u",jid,tramo->direccion_fisica,tramo->tamanio);
            offset += tramo->tamanio;
            free(bytes);
        }
        bool reporte_ok = false;
        if (lectura_ok) {
            /* Cada byte se representa con dos dígitos hexadecimales.
            Ejemplo: los bytes 0x41, 0x42, 0x43 producen "414243". */
            char* contenido_hex =
                malloc(solicitud->tamanio_total * 2 + 1);
            for (uint32_t i = 0; i < solicitud->tamanio_total; i++) {
                sprintf(contenido_hex + (i * 2), "%02X", (unsigned char)contenido[i]);
            }
            contenido_hex[solicitud->tamanio_total * 2] = '\0';
            reporte_ok = guardar_reporte(jid, contenido_hex);
            free(contenido_hex);
        }
        free(contenido);
        bool deslockeo_ok = placa_deslockear_paginas(jid);
        if (deslockeo_ok)
            log_info(logger, "## (%d) - Deslockeo de páginas", jid);
        else
            log_error(logger, "## (%d) Falló el deslockeo de páginas", jid);
        if (lectura_ok && reporte_ok && deslockeo_ok) {
            t_pcb* job = buscar_job_en_blocked(jid);
            if (job != NULL) {
                log_info(logger, "## (%d) finalizó Logger y pasa a READY", jid);
                pasar_a_ready(job);
            } else {
                log_error(logger, "## (%d) terminó Logger pero no está en BLOCKED", jid);
            }
        } else {
            log_error(logger, "## (%d) No se pudo completar el pedido de Logger", jid);
        }
        destruir_solicitud_logger(solicitud);
    }
    return NULL;
}

void logger_service_iniciar(void) {
    cola_logger_service = list_create();
    sem_init(&semaforo_logger_service, 0, 0);
    sem_init(&mutex_cola_logger_service, 0, 1);
    pthread_t hilo;
    pthread_create(&hilo, NULL, logger_procesar_pedidos, NULL);
    pthread_detach(hilo);
}