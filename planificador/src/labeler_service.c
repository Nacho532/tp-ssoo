#include "labeler_service.h"
#include "planificador.h"
#include "planificador_to_placa.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <poll.h>
#include <utils/conexion.h>
#include <termios.h>

t_list* cola_labeler = NULL;
sem_t semaforo_labeler;
sem_t mutex_cola_labeler;

static void destruir_solicitud_labeler(t_solicitud_labeler* solicitud) {
    if (solicitud == NULL)
        return;
    free(solicitud->tramos);
    free(solicitud);
}

static void destruir_solicitud_labeler_void(void* elemento) {
    destruir_solicitud_labeler(elemento);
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
    bool fin_de_linea = false;
    while (leidos < cantidad) {
        if (!inicio_modulo || cierre_solicitado()) return false;
        struct pollfd entrada = { .fd = STDIN_FILENO, .events = POLLIN };
        int listo = poll(&entrada, 1, 250);
        if (listo == 0 || (listo < 0 && errno == EINTR)) continue;
        if (listo < 0 || !(entrada.revents & (POLLIN | POLLHUP))) return false;
        unsigned char c;
        ssize_t bytes_leidos = read(STDIN_FILENO, &c, 1);
        if (bytes_leidos < 0 && errno == EINTR) continue;
        if (bytes_leidos != 1)
            return false;
        if (c == '\n' || c == '\r') //enter separa lineas no cuenta como dato del pedido.
            continue;
        destino[leidos++] = (char)c;
    }

    // Lo que sobre de esta línea no es para el próximo pedido: se descarta
    while (!fin_de_linea) {
        struct pollfd entrada = { .fd = STDIN_FILENO, .events = POLLIN };
        if (poll(&entrada, 1, 0) <= 0) break;   // no queda nada pendiente
        unsigned char c;
        if (read(STDIN_FILENO, &c, 1) != 1) break;
        fin_de_linea = (c == '\n');
    }
    return true;
}

void* labeler_procesar_pedidos(void* arg) {
    (void)arg;
    while (inicio_modulo) {
        sem_wait(&semaforo_labeler);
        if (!inicio_modulo) break;
        sem_wait(&mutex_cola_labeler);
        t_solicitud_labeler* solicitud = list_remove(cola_labeler, 0);
        sem_post(&mutex_cola_labeler);
        if (solicitud == NULL)
            continue;
        int32_t jid = solicitud->jid;
        char* contenido = malloc(solicitud->tamanio_total);
        log_info(logger, "## (%d) inicia Labeler", jid);
        tcflush(STDIN_FILENO, TCIFLUSH);
        log_info(logger, "## (%d) - Ingrese %u caracteres:",jid, solicitud->tamanio_total);
        bool ok = leer_caracteres(solicitud->tamanio_total, contenido);
        if (!ok)
            log_error(logger,"## (%d) No se recibieron los caracteres del Labeler",jid);

        uint32_t offset = 0;

        for (int32_t i = 0; ok && i < solicitud->cantidad_tramos; i++) {
            t_tramo_labeler* tramo = &solicitud->tramos[i];
            if (!placa_escribir_memoria(jid,tramo->direccion_fisica,tramo->tamanio,contenido + offset)) {
                log_error(logger, "## (%d) Falló una escritura del Labeler",jid);
                ok = false;
                break;
            }
            log_info(logger,"## (%d) - Escritura - Dirección Física: %u - Tamaño: %u",jid,tramo->direccion_fisica,tramo->tamanio);
            offset += tramo->tamanio;
        }
        free(contenido);

        finalizar_pedido_bloqueante(jid, "Labeler", ok, "ERROR_LABELER", true);
        destruir_solicitud_labeler(solicitud);
    }
    return NULL;
}

void labeler_iniciar(void) {
    cola_labeler = list_create();
    sem_init(&semaforo_labeler, 0, 0);
    sem_init(&mutex_cola_labeler, 0, 1);
    if (!crear_hilo_controlado(labeler_procesar_pedidos, NULL)) {
        log_error(logger, "No se pudo iniciar el hilo Labeler");
        inicio_modulo = false;
    }
}

void labeler_detener(void) {
    sem_post(&semaforo_labeler);
}

void labeler_finalizar(void) {
    if (cola_labeler != NULL)
        list_destroy_and_destroy_elements(cola_labeler, destruir_solicitud_labeler_void);
    sem_destroy(&mutex_cola_labeler);
    sem_destroy(&semaforo_labeler);
    cola_labeler = NULL;
}