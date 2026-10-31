#include "loader_service.h"
#include "planificador_to_placa.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <utils/buffer.h>

static t_list* cola_load_batch;
static sem_t mutex_cola_load_batch;
static sem_t sem_pedidos_load_batch;
static void* atender_cola_load_batch(void* arg);
static bool ejecutar_load_batch(t_pedido_load_batch* pedido);
static t_pcb* buscar_job_bloqueado(int32_t jid);
static void destruir_pedido_load_batch(t_pedido_load_batch* pedido);

void loader_iniciar(void) {
    cola_load_batch = list_create();
    sem_init(&mutex_cola_load_batch, 0, 1);
    sem_init(&sem_pedidos_load_batch, 0, 0);
    pthread_t hilo_loader;
    pthread_create(&hilo_loader, NULL, atender_cola_load_batch, NULL);
    pthread_detach(hilo_loader);
}

void loader_encolar(int32_t jid, t_buffer* buffer) {
    t_pedido_load_batch* pedido = malloc(sizeof(t_pedido_load_batch));
    pedido->jid = jid;
    int32_t largo_nombre = buffer_read_int32(buffer);
    pedido->solicitud.nombre_archivo = buffer_read_string(buffer, &largo_nombre);
    pedido->solicitud.tamanio_total = (uint32_t) buffer_read_int32(buffer);
    pedido->solicitud.cantidad_tramos = (uint32_t) buffer_read_int32(buffer);
    pedido->solicitud.tramos = malloc(pedido->solicitud.cantidad_tramos * sizeof(t_tramo_fisico));

    for (uint32_t i = 0; i < pedido->solicitud.cantidad_tramos; i++) {
        pedido->solicitud.tramos[i].direccion_fisica = (uint32_t) buffer_read_int32(buffer);
        pedido->solicitud.tramos[i].tamanio = (uint32_t) buffer_read_int32(buffer);
    }

    sem_wait(&mutex_cola_load_batch);
    list_add(cola_load_batch, pedido);
    sem_post(&mutex_cola_load_batch);
    sem_post(&sem_pedidos_load_batch);
}

static t_pcb* buscar_job_bloqueado(int32_t jid) {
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

static void* atender_cola_load_batch(void* arg) {
    while (inicio_modulo) {
        sem_wait(&sem_pedidos_load_batch);
        sem_wait(&mutex_cola_load_batch);
        t_pedido_load_batch* pedido = list_remove(cola_load_batch, 0);
        sem_post(&mutex_cola_load_batch);
        bool carga_ok = ejecutar_load_batch(pedido);

        // Las páginas quedan lockeadas hasta que termina el servicio.
        bool deslockeo_ok = placa_deslockear_paginas(pedido->jid);
        t_pcb* job = buscar_job_bloqueado(pedido->jid);

        if (job != NULL) {
            if (carga_ok && deslockeo_ok) {
                pasar_a_ready(job);
            } else {
                log_error(logger,"Falló LOAD_BATCH para el JID %d",pedido->jid);
                pasar_a_exit(job);
            }
        } else {
            log_error(logger,"No se encontró en BLOCKED el JID %d al terminar LOAD_BATCH",pedido->jid);
        }

        destruir_pedido_load_batch(pedido);
    }
    return NULL;
}

static bool ejecutar_load_batch(t_pedido_load_batch* pedido) {
    char* path_datos = config_get_string_value(config, "PATH_DATOS");
    int retardo_ms = config_get_int_value(config, "RETARDO_LOADER");

    size_t largo_directorio = strlen(path_datos);
    bool tiene_separador =
        largo_directorio > 0 &&
        (path_datos[largo_directorio - 1] == '/' ||
         path_datos[largo_directorio - 1] == '\\');

    size_t largo_ruta = largo_directorio
                      + (tiene_separador ? 0 : 1)
                      + strlen(pedido->solicitud.nombre_archivo)
                      + 1;

    char* ruta = malloc(largo_ruta);

    snprintf(
        ruta,
        largo_ruta,
        "%s%s%s",
        path_datos,
        tiene_separador ? "" : "/",
        pedido->solicitud.nombre_archivo
    );

    FILE* archivo = fopen(ruta, "rb");

    if (archivo == NULL) {
        log_error(logger, "No se pudo abrir el archivo: %s", ruta);
        free(ruta);
        return false;
    }

    void* datos = malloc(pedido->solicitud.tamanio_total);

    size_t bytes_leidos = fread(
        datos,
        1,
        pedido->solicitud.tamanio_total,
        archivo
    );

    fclose(archivo);
    free(ruta);

    if (bytes_leidos != pedido->solicitud.tamanio_total) {
        log_error(
            logger,
            "No se pudieron leer %u bytes de %s",
            pedido->solicitud.tamanio_total,
            pedido->solicitud.nombre_archivo
        );

        free(datos);
        return false;
    }

    // El retardo de configuración se aplica una vez por pedido.
    usleep((useconds_t) retardo_ms * 1000);

    uint32_t offset_archivo = 0;
    bool ok = true;

    for (uint32_t i = 0;
         i < pedido->solicitud.cantidad_tramos && ok;
         i++) {
        t_tramo_fisico* tramo = &pedido->solicitud.tramos[i];

        ok = placa_escribir_memoria(
            pedido->jid,
            tramo->direccion_fisica,
            tramo->tamanio,
            (char*) datos + offset_archivo
        );

        offset_archivo += tramo->tamanio;
    }

    free(datos);
    return ok;
}

static void destruir_pedido_load_batch(t_pedido_load_batch* pedido) {
    free(pedido->solicitud.nombre_archivo);
    free(pedido->solicitud.tramos);
    free(pedido);
}