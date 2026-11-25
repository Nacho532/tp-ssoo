#include "checkpoint.h"
#include "planificador.h"
#include "planificador_to_placa.h"
#include "planificador_to_storage.h"

#include <pthread.h>
#include <stdlib.h>

static t_list* cola_checkpoints = NULL;
static sem_t semaforo_checkpoints;
static sem_t mutex_cola_checkpoints;

static void destruir_solicitud_checkpoint(t_solicitud_checkpoint* solicitud) {
    free(solicitud->nombre_checkpoint);
    free(solicitud->tramos);
    free(solicitud);
}

static void destruir_solicitud_checkpoint_void(void* elemento) {
    destruir_solicitud_checkpoint(elemento);
}

/*
 SAVE y LOAD => [len, nombre, tamaño total, cantidad de tramos, (dirección física, tamaño) x cantidad]
 DELETE      => [len, nombre]
 */
void checkpoint_encolar(int32_t jid, t_syscall operacion, t_buffer* buffer) {
    t_solicitud_checkpoint* solicitud = calloc(1, sizeof(t_solicitud_checkpoint));
    solicitud->jid = jid;
    solicitud->operacion = operacion;

    int32_t largo_nombre = buffer_read_int32(buffer);
    solicitud->nombre_checkpoint = buffer_read_string(buffer, &largo_nombre);

    if (operacion != SC_DELETE_CHECKPOINT) {
        solicitud->tam_total = (uint32_t) buffer_read_int32(buffer);
        solicitud->cantidad_tramos = buffer_read_int32(buffer);
        solicitud->tramos = malloc(sizeof(t_tramo_checkpoint) * solicitud->cantidad_tramos);

        for (int32_t i = 0; i < solicitud->cantidad_tramos; i++) {
            solicitud->tramos[i].direccion_fisica = (uint32_t) buffer_read_int32(buffer);
            solicitud->tramos[i].tamanio = (uint32_t) buffer_read_int32(buffer);
        }
    }

    sem_wait(&mutex_cola_checkpoints);
    list_add(cola_checkpoints, solicitud);
    sem_post(&mutex_cola_checkpoints);
    sem_post(&semaforo_checkpoints);
}

// Lee la memoria del Job y la persiste en el Storage
static void guardar(t_solicitud_checkpoint* solicitud) {
    int32_t jid = solicitud->jid;
    char* contenido = malloc(solicitud->tam_total > 0 ? solicitud->tam_total : 1);
    const char* error = NULL;
    uint32_t offset = 0;

    for (int32_t i = 0; i < solicitud->cantidad_tramos; i++) {
        t_tramo_checkpoint* tramo = &solicitud->tramos[i];

        if (tramo->tamanio > solicitud->tam_total - offset ||
            !placa_leer_memoria(jid, tramo->direccion_fisica, tramo->tamanio, contenido + offset)) {
            error = "ERROR_MEMORIA";
            break;
        }

        log_info(logger, "## (%d) - Lectura - Dirección Física: %u - Tamaño: %u",
                 jid, tramo->direccion_fisica, tramo->tamanio);
        offset += tramo->tamanio;
    }

    if (error == NULL && offset != solicitud->tam_total)
        error = "ERROR_MEMORIA";

    if (error == NULL) {
        t_resultado_storage resultado = storage_guardar_checkpoint(
            solicitud->nombre_checkpoint, contenido, solicitud->tam_total);

        if (resultado != STORAGE_OK)
            error = resultado_storage_to_string(resultado);
    }

    free(contenido);
    finalizar_pedido_bloqueante(jid, "SAVE_CHECKPOINT", error == NULL, error, true);
}

// Pide el contenido al Storage y lo escribe en la memoria del Job
static void cargar(t_solicitud_checkpoint* solicitud) {
    int32_t jid = solicitud->jid;
    void* contenido = NULL;
    uint32_t tamanio_guardado = 0;
    const char* error = NULL;

    t_resultado_storage resultado = storage_cargar_checkpoint(
        solicitud->nombre_checkpoint, &contenido, &tamanio_guardado);

    if (resultado != STORAGE_OK) {
        error = resultado_storage_to_string(resultado);
    } else {
        // Nunca se escribe más de lo que pidió el Job ni más de lo que tiene el Checkpoint
        uint32_t restante = tamanio_guardado < solicitud->tam_total
            ? tamanio_guardado : solicitud->tam_total;
        uint32_t offset = 0;

        for (int32_t i = 0; i < solicitud->cantidad_tramos && restante > 0; i++) {
            t_tramo_checkpoint* tramo = &solicitud->tramos[i];
            uint32_t a_escribir = tramo->tamanio < restante ? tramo->tamanio : restante;

            if (!placa_escribir_memoria(jid, tramo->direccion_fisica, a_escribir,
                                        (char*) contenido + offset)) {
                error = "ERROR_MEMORIA";
                break;
            }

            log_info(logger, "## (%d) - Escritura - Dirección Física: %u - Tamaño: %u",
                     jid, tramo->direccion_fisica, a_escribir);
            offset += a_escribir;
            restante -= a_escribir;
        }
    }

    free(contenido);
    finalizar_pedido_bloqueante(jid, "LOAD_CHECKPOINT", error == NULL, error, true);
}

static void eliminar(t_solicitud_checkpoint* solicitud) {
    int32_t jid = solicitud->jid;
    t_resultado_storage resultado = storage_eliminar_checkpoint(solicitud->nombre_checkpoint);

    // Que el Checkpoint no exista se informa, pero no finaliza el Job
    if (resultado == STORAGE_NO_EXISTE)
        log_warning(logger, "## (%d) El Checkpoint %s no existe", jid, solicitud->nombre_checkpoint);

    bool exito = resultado == STORAGE_OK || resultado == STORAGE_NO_EXISTE;

    // DELETE no usa memoria del Job: no hay páginas que deslockear
    finalizar_pedido_bloqueante(jid, "DELETE_CHECKPOINT", exito,
                                resultado_storage_to_string(resultado), false);
}

static void* checkpoint_procesar_pedidos(void* arg) {
    (void)arg;
    while (inicio_modulo) {
        sem_wait(&semaforo_checkpoints);
        if (!inicio_modulo) break;
        sem_wait(&mutex_cola_checkpoints);
        t_solicitud_checkpoint* solicitud = list_remove(cola_checkpoints, 0);
        sem_post(&mutex_cola_checkpoints);
        if (solicitud == NULL) continue;

        const char* operacion =
            solicitud->operacion == SC_SAVE_CHECKPOINT ? "SAVE_CHECKPOINT" :
            solicitud->operacion == SC_LOAD_CHECKPOINT ? "LOAD_CHECKPOINT" : "DELETE_CHECKPOINT";
        log_info(logger, "## (%d) inicia %s", solicitud->jid, operacion);

        if (solicitud->operacion == SC_SAVE_CHECKPOINT) guardar(solicitud);
        else if (solicitud->operacion == SC_LOAD_CHECKPOINT) cargar(solicitud);
        else eliminar(solicitud);

        destruir_solicitud_checkpoint(solicitud);
    }
    return NULL;
}

void checkpoint_iniciar(void) {
    cola_checkpoints = list_create();
    sem_init(&semaforo_checkpoints, 0, 0);
    sem_init(&mutex_cola_checkpoints, 0, 1);
    if (!crear_hilo_controlado(checkpoint_procesar_pedidos, NULL)) {
        log_error(logger, "No se pudo iniciar el hilo de Checkpoints");
        inicio_modulo = false;
    }
}

void checkpoint_detener(void) {
    sem_post(&semaforo_checkpoints);
}

void checkpoint_finalizar(void) {
    if (cola_checkpoints != NULL)
        list_destroy_and_destroy_elements(cola_checkpoints, destruir_solicitud_checkpoint_void);
    sem_destroy(&mutex_cola_checkpoints);
    sem_destroy(&semaforo_checkpoints);
    cola_checkpoints = NULL;
}
