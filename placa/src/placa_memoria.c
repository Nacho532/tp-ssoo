#include "placa_global.h"
#include "placa_paginacion.h"
#include <commons/string.h>
#include <string.h>

static void* memoria_datos;
static uint32_t tamanio_memoria;
static uint32_t tamanio_pagina;
static uint32_t proximo_offload;
static uint64_t reloj_acceso;

static t_job_placa* buscar_job(int32_t jid) {
    return buscar_job_tabla_paginas(jid);
}

static t_pagina_placa* buscar_pagina(t_job_placa* job, uint32_t pagina) {
    return buscar_pagina_tabla_paginas(job, pagina);
}

static int32_t buscar_marco_libre(void) {
    for (uint32_t i = 0; i < cantidad_marcos_placa; i++)
        if (!marcos_placa[i].ocupado) return (int32_t)i;
    return -1;
}

static void liberar_pagina(void* elemento) {
    free(elemento);
}

static void liberar_reserva(void* elemento) {
    free(elemento);
}

void destruir_job_placa(void* elemento) {
    t_job_placa* job = elemento;
    list_destroy_and_destroy_elements(job->paginas, liberar_pagina);
    list_destroy_and_destroy_elements(job->reservas, liberar_reserva);
    free(job);
}

bool crear_job_memoria(int32_t jid) {
    if (buscar_job(jid) != NULL) return false;
    t_job_placa* job = calloc(1, sizeof(t_job_placa));
    job->jid = jid;
    job->paginas = list_create();
    job->reservas = list_create();
    char* clave = string_itoa(jid);
    dictionary_put(jobs_placa, clave, job);
    free(clave);
    return true;
}

bool terminar_job_memoria(int32_t jid) {
    t_job_placa* job = buscar_job(jid);
    if (job == NULL) return false;
    pthread_mutex_lock(&mutex_memoria_placa);
    for (int i = 0; i < list_size(job->paginas); i++) {
        t_pagina_placa* pagina = list_get(job->paginas, i);
        if (pagina->presente) marcos_placa[pagina->marco].ocupado = false;
    }
    pthread_mutex_unlock(&mutex_memoria_placa);
    char* clave = string_itoa(jid);
    dictionary_remove_and_destroy(jobs_placa, clave, destruir_job_placa);
    free(clave);
    return true;
}

int32_t asignar_espacio_memoria(int32_t jid, uint32_t tamanio) {
    t_job_placa* job = buscar_job(jid);
    uint32_t paginas = paginas_necesarias(tamanio, tamanio_pagina);
    uint32_t paginas_offload = config_get_int_value(config, "TAM_OFFLOAD") / tamanio_pagina;
    if (job == NULL || paginas == 0 || proximo_offload + paginas > paginas_offload)
        return -1;
    t_reserva_placa* reserva = malloc(sizeof(t_reserva_placa));
    reserva->inicio = job->proxima_direccion;
    reserva->paginas = paginas;
    uint32_t inicio_offload = proximo_offload;
    proximo_offload += paginas;
    list_add(job->reservas, reserva);
    for (uint32_t i = 0; i < paginas; i++) {
        t_pagina_placa* pagina = calloc(1, sizeof(t_pagina_placa));
        pagina->pagina = job->paginas_totales++;
        pagina->marco = -1;
        pagina->pagina_offload = inicio_offload + i;
        pagina->asignada = true;
        list_add(job->paginas, pagina);
    }
    job->proxima_direccion += paginas * tamanio_pagina;
    log_info(logger, "## JID: %d - Asignación - Dirección Lógica: %u - Tamaño: %u", jid, reserva->inicio, tamanio);
    return (int32_t)reserva->inicio;
}

bool liberar_espacio_memoria(int32_t jid, uint32_t direccion) {
    t_job_placa* job = buscar_job(jid);
    if (job == NULL) return false;
    for (int i = 0; i < list_size(job->reservas); i++) {
        t_reserva_placa* reserva = list_get(job->reservas, i);
        if (reserva->inicio != direccion) continue;
        for (uint32_t p = 0; p < reserva->paginas; p++) {
            t_pagina_placa* pagina = list_get(job->paginas, (direccion / tamanio_pagina) + p);
            if (pagina->presente) marcos_placa[pagina->marco].ocupado = false;
            pagina->presente = false;
            pagina->asignada = false;
            pagina->marco = -1;
        }
        uint32_t tamanio_reserva = reserva->paginas * tamanio_pagina;
        t_reserva_placa* reserva_liberada = list_remove(job->reservas, i);
        liberar_reserva(reserva_liberada);
        log_info(logger, "## JID: %d - Liberación - Dirección Lógica: %u - Tamaño: %u", jid, direccion, tamanio_reserva);
        return true;
    }
    return false;
}

int32_t consultar_marco_memoria(int32_t jid, uint32_t pagina) {
    t_job_placa* job = buscar_job(jid);
    t_pagina_placa* entrada = job ? buscar_pagina(job, pagina) : NULL;
    if (entrada == NULL || !entrada->asignada || !entrada->presente) return -1;
    entrada->lockeada = true;
    entrada->ultimo_acceso = ++reloj_acceso;
    return entrada->marco;
}

bool cargar_pagina_memoria(int32_t jid, uint32_t pagina) {
    t_job_placa* job = buscar_job(jid);
    t_pagina_placa* entrada = job ? buscar_pagina(job, pagina) : NULL;
    if (entrada == NULL || !entrada->asignada) return false;
    if (entrada->presente) return true;
    int32_t marco = buscar_marco_libre();
    t_pagina_placa* victima = NULL;
    if (marco < 0) {
        victima = elegir_victima_reemplazo();
        if (victima == NULL) return false;
        t_job_placa* job_victima = buscar_job(marcos_placa[victima->marco].jid);
        marco = victima->marco;
        if (victima->modificada) {
            uint8_t* pagina_memoria = memoria_datos + marco * tamanio_pagina;
            if (!escribir_pagina_offload(victima->pagina_offload, pagina_memoria)) return false;
            log_info(logger, "## JID: %d - Bajada al Offload - Página: %u", job_victima->jid, victima->pagina);
        }
        victima->presente = false;
        victima->marco = -1;
        log_info(logger, "## Reemplazo - Marco: %d - JID Víctima: %d - Página Víctima: %u", marco, job_victima->jid, victima->pagina);
    }
    uint8_t* pagina_memoria = memoria_datos + marco * tamanio_pagina;
    if (!leer_pagina_offload(entrada->pagina_offload, pagina_memoria)) memset(pagina_memoria, 0, tamanio_pagina);
    entrada->presente = true;
    entrada->marco = marco;
    entrada->modificada = false;
    entrada->ultimo_acceso = ++reloj_acceso;
    marcos_placa[marco].ocupado = true;
    marcos_placa[marco].jid = jid;
    marcos_placa[marco].pagina = pagina;
    log_info(logger, "## JID: %d - Subida a Memoria - Página: %u - Marco: %d", jid, pagina, marco);
    return true;
}

bool desbloquear_paginas_memoria(int32_t jid) {
    t_job_placa* job = buscar_job(jid);
    if (job == NULL) return false;
    for (int i = 0; i < list_size(job->paginas); i++) ((t_pagina_placa*)list_get(job->paginas, i))->lockeada = false;
    return true;
}

static bool rango_fisico_valido(int32_t jid, uint32_t direccion_fisica, uint32_t tamanio) {
    if (tamanio_pagina == 0 || buscar_job(jid) == NULL || direccion_fisica > tamanio_memoria ||
        tamanio > tamanio_memoria - direccion_fisica)
        return false;

    if (tamanio == 0) return true;
    uint32_t primer_marco = direccion_fisica / tamanio_pagina;
    uint32_t ultimo_marco = (direccion_fisica + tamanio - 1) / tamanio_pagina;
    if (ultimo_marco >= cantidad_marcos_placa) return false;

    for (uint32_t marco = primer_marco; marco <= ultimo_marco; marco++) {
        if (!marcos_placa[marco].ocupado || marcos_placa[marco].jid != jid)
            return false;
    }
    return true;
}

bool leer_memoria_fisica(int32_t jid, uint32_t direccion_fisica, uint32_t tamanio, void* destino) {
    if (destino == NULL || !rango_fisico_valido(jid, direccion_fisica, tamanio))
        return false;
    pthread_mutex_lock(&mutex_memoria_placa);
    memcpy(destino, memoria_datos + direccion_fisica, tamanio);
    pthread_mutex_unlock(&mutex_memoria_placa);
    return true;
}

bool escribir_memoria_fisica(int32_t jid, uint32_t direccion_fisica, uint32_t tamanio, const void* origen) {
    if (origen == NULL || !rango_fisico_valido(jid, direccion_fisica, tamanio))
        return false;
    pthread_mutex_lock(&mutex_memoria_placa);
    memcpy(memoria_datos + direccion_fisica, origen, tamanio);
    uint32_t primer_marco = tamanio == 0 ? 0 : direccion_fisica / tamanio_pagina;
    uint32_t ultimo_marco = tamanio == 0 ? 0 : (direccion_fisica + tamanio - 1) / tamanio_pagina;
    for (uint32_t marco = primer_marco; marco <= ultimo_marco && tamanio > 0; marco++) {
        t_job_placa* job = buscar_job(jid);
        t_pagina_placa* pagina = buscar_pagina(job, marcos_placa[marco].pagina);
        if (pagina != NULL) {
            pagina->modificada = true;
            pagina->ultimo_acceso = ++reloj_acceso;
        }
    }
    pthread_mutex_unlock(&mutex_memoria_placa);
    return true;
}

bool leer_memoria(int32_t jid, uint32_t direccion, uint32_t tamanio, void* destino) {
    return leer_memoria_resultado(jid, direccion, tamanio, destino) == ACCESO_MEMORIA_OK;
}

t_resultado_acceso_memoria leer_memoria_resultado(int32_t jid, uint32_t direccion, uint32_t tamanio, void* destino) {
    t_job_placa* job = buscar_job(jid);
    if (job == NULL || destino == NULL || tamanio > UINT32_MAX - direccion)
        return ACCESO_MEMORIA_INVALIDO;
    if (tamanio == 0) return ACCESO_MEMORIA_OK;
    uint32_t pagina_final = (direccion + tamanio - 1) / tamanio_pagina;
    if (pagina_final >= job->paginas_totales) return ACCESO_MEMORIA_INVALIDO;

    uint8_t* salida = destino;
    while (tamanio > 0) {
        uint32_t pagina_numero = direccion / tamanio_pagina;
        uint32_t desplazamiento = direccion % tamanio_pagina;
        uint32_t cantidad = tamanio_pagina - desplazamiento;
        if (cantidad > tamanio) cantidad = tamanio;
        t_pagina_placa* pagina = buscar_pagina(job, pagina_numero);
        if (pagina == NULL || !pagina->asignada) return ACCESO_MEMORIA_INVALIDO;
        if (!pagina->presente) return ACCESO_MEMORIA_PAGE_FAULT;
        uint32_t direccion_fisica = (uint32_t)pagina->marco * tamanio_pagina + desplazamiento;
        memcpy(salida, memoria_datos + direccion_fisica, cantidad);
        pagina->ultimo_acceso = ++reloj_acceso;
        salida += cantidad; direccion += cantidad; tamanio -= cantidad;
    }
    return ACCESO_MEMORIA_OK;
}

bool escribir_memoria(int32_t jid, uint32_t direccion, uint32_t tamanio, const void* origen) {
    return escribir_memoria_resultado(jid, direccion, tamanio, origen) == ACCESO_MEMORIA_OK;
}

t_resultado_acceso_memoria escribir_memoria_resultado(int32_t jid, uint32_t direccion, uint32_t tamanio, const void* origen) {
    t_job_placa* job = buscar_job(jid);
    if (job == NULL || origen == NULL || tamanio > UINT32_MAX - direccion)
        return ACCESO_MEMORIA_INVALIDO;
    if (tamanio == 0) return ACCESO_MEMORIA_OK;
    uint32_t pagina_final = (direccion + tamanio - 1) / tamanio_pagina;
    if (pagina_final >= job->paginas_totales) return ACCESO_MEMORIA_INVALIDO;

    const uint8_t* entrada_origen = origen;
    while (tamanio > 0) {
        uint32_t pagina_numero = direccion / tamanio_pagina;
        uint32_t desplazamiento = direccion % tamanio_pagina;
        uint32_t cantidad = tamanio_pagina - desplazamiento;
        if (cantidad > tamanio) cantidad = tamanio;
        t_pagina_placa* pagina = buscar_pagina(job, pagina_numero);
        if (pagina == NULL || !pagina->asignada) return ACCESO_MEMORIA_INVALIDO;
        if (!pagina->presente) return ACCESO_MEMORIA_PAGE_FAULT;
        uint32_t direccion_fisica = (uint32_t)pagina->marco * tamanio_pagina + desplazamiento;
        memcpy(memoria_datos + direccion_fisica, entrada_origen, cantidad);
        pagina->modificada = true; pagina->ultimo_acceso = ++reloj_acceso;
        entrada_origen += cantidad; direccion += cantidad; tamanio -= cantidad;
    }
    return ACCESO_MEMORIA_OK;
}

void imprimir_info_memoria(void) {
    uint32_t ocupados = 0, lockeados = 0;
    for (uint32_t i = 0; i < cantidad_marcos_placa; i++) {
        ocupados += marcos_placa[i].ocupado;
        if (marcos_placa[i].ocupado) {
            t_job_placa* job = buscar_job(marcos_placa[i].jid);
            t_pagina_placa* pagina = job ? buscar_pagina(job, marcos_placa[i].pagina) : NULL;
            lockeados += pagina != NULL && pagina->lockeada;
        }
    }
    uint32_t jobs = dictionary_size(jobs_placa);
    log_info(logger, "INFO: Memoria %.2f%% ocupada - Frames libres: %u, lockeados: %u, totales: %u - Jobs: %u",
        cantidad_marcos_placa ? 100.0 * ocupados / cantidad_marcos_placa : 0, cantidad_marcos_placa - ocupados,
        lockeados, cantidad_marcos_placa, jobs);
}

void imprimir_tls_memoria(void) {
    void imprimir_job(char* clave, void* valor) {
        t_job_placa* job = valor;
        uint32_t residentes = 0;
        for (int i = 0; i < list_size(job->paginas); i++) residentes += ((t_pagina_placa*)list_get(job->paginas, i))->presente;
        log_info(logger, "TLS: JID: %s - Páginas residentes: %u - Páginas totales: %u", clave, residentes, job->paginas_totales);
    }
    dictionary_iterator(jobs_placa, imprimir_job);
}

void inicializar_memoria_placa(void) {
    tamanio_memoria = config_get_int_value(config, "TAM_MEMORIA");
    tamanio_pagina = config_get_int_value(config, "TAM_PAGINA");
    proximo_offload = 0;
    cantidad_marcos_placa = tamanio_memoria / tamanio_pagina;
    memoria_datos = calloc(1, tamanio_memoria);
    marcos_placa = calloc(cantidad_marcos_placa, sizeof(t_marco_placa));
    if (!inicializar_offload_placa())
        log_error(logger, "No se pudo inicializar el Offload");
}

void finalizar_memoria_placa(void) {
    finalizar_offload_placa();
    free(memoria_datos);
    free(marcos_placa);
}

uint32_t cantidad_paginas_job(int32_t jid) {
    t_job_placa* job = buscar_job(jid);
    return job == NULL ? 0 : job->paginas_totales;
}
