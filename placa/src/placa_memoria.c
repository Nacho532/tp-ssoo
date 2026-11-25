#include "placa_global.h"
#include "placa_paginacion.h"
#include "administrador_archivos.h"
#include <commons/string.h>
#include <limits.h>
#include <string.h>
#include <unistd.h>

static void* memoria_datos;
static uint32_t tamanio_memoria;
static uint32_t tamanio_pagina;
static uint32_t cantidad_paginas_offload;
static uint32_t retardo_memoria;
static bool* paginas_offload_reservadas;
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

static void esperar_retardo_memoria(void) {
    if (retardo_memoria > 0)
        usleep((useconds_t)retardo_memoria * 1000);
}

static bool reservar_paginas_offload(uint32_t cantidad, uint32_t* paginas) {
    uint32_t reservadas = 0;
    for (uint32_t i = 0; i < cantidad_paginas_offload && reservadas < cantidad; i++) {
        if (!paginas_offload_reservadas[i])
            paginas[reservadas++] = i;
    }
    if (reservadas != cantidad) return false;

    uint8_t* ceros = calloc(1, tamanio_pagina);
    if (ceros == NULL) return false;

    for (uint32_t i = 0; i < cantidad; i++)
        paginas_offload_reservadas[paginas[i]] = true;

    bool correcto = true;
    for (uint32_t i = 0; i < cantidad && correcto; i++)
        correcto = escribir_pagina_offload(paginas[i], ceros);

    free(ceros);
    if (!correcto) {
        for (uint32_t i = 0; i < cantidad; i++)
            paginas_offload_reservadas[paginas[i]] = false;
    }
    return correcto;
}

static void liberar_pagina_offload(uint32_t pagina) {
    if (pagina < cantidad_paginas_offload)
        paginas_offload_reservadas[pagina] = false;
}

static void liberar_marco(uint32_t marco) {
    marcos_placa[marco].ocupado = false;
    marcos_placa[marco].jid = -1;
    marcos_placa[marco].pagina = 0;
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
    pthread_mutex_lock(&mutex_memoria_placa);
    if (buscar_job(jid) != NULL) {
        pthread_mutex_unlock(&mutex_memoria_placa);
        return false;
    }

    t_job_placa* job = calloc(1, sizeof(t_job_placa));
    if (job == NULL) {
        pthread_mutex_unlock(&mutex_memoria_placa);
        return false;
    }
    job->jid = jid;
    job->paginas = list_create();
    job->reservas = list_create();
    if (job->paginas == NULL || job->reservas == NULL) {
        if (job->paginas != NULL) list_destroy(job->paginas);
        if (job->reservas != NULL) list_destroy(job->reservas);
        free(job);
        pthread_mutex_unlock(&mutex_memoria_placa);
        return false;
    }

    char* clave = string_itoa(jid);
    dictionary_put(jobs_placa, clave, job);
    free(clave);
    pthread_mutex_unlock(&mutex_memoria_placa);
    return true;
}

bool terminar_job_memoria(int32_t jid) {
    pthread_mutex_lock(&mutex_memoria_placa);
    t_job_placa* job = buscar_job(jid);
    if (job == NULL) {
        pthread_mutex_unlock(&mutex_memoria_placa);
        return false;
    }

    for (int i = 0; i < list_size(job->paginas); i++) {
        t_pagina_placa* pagina = list_get(job->paginas, i);
        if (!pagina->asignada) continue;
        if (pagina->presente)
            liberar_marco((uint32_t)pagina->marco);
        liberar_pagina_offload(pagina->pagina_offload);
    }

    char* clave = string_itoa(jid);
    dictionary_remove_and_destroy(jobs_placa, clave, destruir_job_placa);
    pthread_mutex_unlock(&mutex_memoria_placa);
    eliminar_memoria_instrucciones_job(jid);
    free(clave);
    return true;
}

int32_t asignar_espacio_memoria(int32_t jid, uint32_t tamanio) {
    pthread_mutex_lock(&mutex_memoria_placa);
    t_job_placa* job = buscar_job(jid);
    if (job == NULL || tamanio_pagina == 0) {
        pthread_mutex_unlock(&mutex_memoria_placa);
        return -1;
    }
    uint32_t paginas = paginas_necesarias(tamanio, tamanio_pagina);
    uint64_t nuevo_tamanio_logico = (uint64_t)job->proxima_direccion +
                                    (uint64_t)paginas * tamanio_pagina;
    if (paginas == 0 || paginas > UINT32_MAX - job->paginas_totales ||
        nuevo_tamanio_logico > UINT32_MAX) {
        pthread_mutex_unlock(&mutex_memoria_placa);
        return -1;
    }

    uint32_t* slots_offload = malloc(sizeof(uint32_t) * paginas);
    t_pagina_placa** nuevas_paginas = calloc(paginas, sizeof(t_pagina_placa*));
    t_reserva_placa* reserva = malloc(sizeof(t_reserva_placa));
    if (slots_offload == NULL || nuevas_paginas == NULL || reserva == NULL) {
        free(slots_offload);
        free(nuevas_paginas);
        free(reserva);
        pthread_mutex_unlock(&mutex_memoria_placa);
        return -1;
    }

    bool memoria_ok = true;
    for (uint32_t i = 0; i < paginas && memoria_ok; i++) {
        nuevas_paginas[i] = calloc(1, sizeof(t_pagina_placa));
        memoria_ok = nuevas_paginas[i] != NULL;
    }
    if (!memoria_ok || !reservar_paginas_offload(paginas, slots_offload)) {
        for (uint32_t i = 0; i < paginas; i++) free(nuevas_paginas[i]);
        free(slots_offload);
        free(nuevas_paginas);
        free(reserva);
        pthread_mutex_unlock(&mutex_memoria_placa);
        return -1;
    }

    reserva->inicio = job->proxima_direccion;
    reserva->paginas = paginas;
    list_add(job->reservas, reserva);
    for (uint32_t i = 0; i < paginas; i++) {
        t_pagina_placa* pagina = nuevas_paginas[i];
        pagina->pagina = job->paginas_totales + i;
        pagina->marco = -1;
        pagina->pagina_offload = slots_offload[i];
        pagina->asignada = true;
        list_add(job->paginas, pagina);
    }
    job->paginas_totales += paginas;
    job->proxima_direccion = (uint32_t)nuevo_tamanio_logico;

    uint32_t direccion_inicio = reserva->inicio;
    log_info(logger, "## JID: %d - Asignación - Dirección Lógica: %u - Tamaño: %u",
             jid, direccion_inicio, tamanio);
    free(slots_offload);
    free(nuevas_paginas);
    pthread_mutex_unlock(&mutex_memoria_placa);
    return (int32_t)direccion_inicio;
}

bool liberar_espacio_memoria(int32_t jid, uint32_t direccion) {
    pthread_mutex_lock(&mutex_memoria_placa);
    t_job_placa* job = buscar_job(jid);
    if (job == NULL || tamanio_pagina == 0 || direccion % tamanio_pagina != 0) {
        pthread_mutex_unlock(&mutex_memoria_placa);
        return false;
    }

    for (int i = 0; i < list_size(job->reservas); i++) {
        t_reserva_placa* reserva = list_get(job->reservas, i);
        if (reserva->inicio != direccion) continue;

        uint32_t pagina_inicial = direccion / tamanio_pagina;
        for (uint32_t p = 0; p < reserva->paginas; p++) {
            t_pagina_placa* pagina = list_get(job->paginas, pagina_inicial + p);
            if (pagina->presente)
                liberar_marco((uint32_t)pagina->marco);
            liberar_pagina_offload(pagina->pagina_offload);
            pagina->presente = false;
            pagina->asignada = false;
            pagina->modificada = false;
            pagina->lockeada = false;
            pagina->referenciada = false;
            pagina->marco = -1;
        }
        uint32_t tamanio_reserva = reserva->paginas * tamanio_pagina;
        t_reserva_placa* reserva_liberada = list_remove(job->reservas, i);
        liberar_reserva(reserva_liberada);
        log_info(logger, "## JID: %d - Liberación - Dirección Lógica: %u - Tamaño: %u",
                 jid, direccion, tamanio_reserva);
        pthread_mutex_unlock(&mutex_memoria_placa);
        return true;
    }

    pthread_mutex_unlock(&mutex_memoria_placa);
    return false;
}

int32_t consultar_marco_memoria(int32_t jid, uint32_t pagina) {
    pthread_mutex_lock(&mutex_memoria_placa);
    t_job_placa* job = buscar_job(jid);
    t_pagina_placa* entrada = job ? buscar_pagina(job, pagina) : NULL;
    if (entrada == NULL || !entrada->asignada || !entrada->presente) {
        pthread_mutex_unlock(&mutex_memoria_placa);
        return -1;
    }
    entrada->lockeada = true;
    entrada->referenciada = true;
    entrada->ultimo_acceso = ++reloj_acceso;
    int32_t marco = entrada->marco;
    esperar_retardo_memoria();
    pthread_mutex_unlock(&mutex_memoria_placa);
    return marco;
}

bool cargar_pagina_memoria(int32_t jid, uint32_t pagina) {
    pthread_mutex_lock(&mutex_memoria_placa);
    t_job_placa* job = buscar_job(jid);
    t_pagina_placa* entrada = job ? buscar_pagina(job, pagina) : NULL;
    if (entrada == NULL || !entrada->asignada) {
        pthread_mutex_unlock(&mutex_memoria_placa);
        return false;
    }
    if (entrada->presente) {
        pthread_mutex_unlock(&mutex_memoria_placa);
        return true;
    }

    int32_t marco = buscar_marco_libre();
    t_pagina_placa* victima = NULL;
    if (marco < 0) {
        victima = elegir_victima_reemplazo();
        if (victima == NULL) {
            pthread_mutex_unlock(&mutex_memoria_placa);
            return false;
        }
        marco = victima->marco;
    }

    uint8_t* contenido = malloc(tamanio_pagina);
    if (contenido == NULL) {
        pthread_mutex_unlock(&mutex_memoria_placa);
        return false;
    }

    t_marco_placa* marco_victima = victima != NULL ? &marcos_placa[marco] : NULL;
    t_job_placa* job_victima = marco_victima != NULL ? buscar_job(marco_victima->jid) : NULL;
    if (victima != NULL && job_victima == NULL) {
        free(contenido);
        pthread_mutex_unlock(&mutex_memoria_placa);
        log_error(logger, "El marco %d referencia un JID inexistente", marco);
        return false;
    }
    bool victima_escrita = victima != NULL && victima->modificada;
    if (victima_escrita) {
        uint8_t* marco_memoria = memoria_datos + (uint32_t)marco * tamanio_pagina;
        if (!escribir_pagina_offload(victima->pagina_offload, marco_memoria)) {
            free(contenido);
            pthread_mutex_unlock(&mutex_memoria_placa);
            return false;
        }
    }
    if (!leer_pagina_offload(entrada->pagina_offload, contenido)) {
        free(contenido);
        pthread_mutex_unlock(&mutex_memoria_placa);
        log_error(logger, "No se pudo leer la página %u del offload para el JID %d", pagina, jid);
        return false;
    }

    memcpy(memoria_datos + (uint32_t)marco * tamanio_pagina, contenido, tamanio_pagina);
    free(contenido);

    if (victima != NULL) {
        if (victima_escrita)
            log_info(logger, "## JID: %d - Bajada al Offload - Página: %u",
                     marco_victima->jid, victima->pagina);
        log_info(logger, "## Reemplazo - Marco: %d - JID Víctima: %d - Página Víctima: %u",
                 marco, marco_victima->jid, victima->pagina);
        victima->presente = false;
        victima->marco = -1;
        victima->referenciada = false;
    }

    entrada->presente = true;
    entrada->marco = marco;
    entrada->modificada = false;
    entrada->referenciada = false;
    entrada->ultimo_acceso = ++reloj_acceso;
    marcos_placa[marco].ocupado = true;
    marcos_placa[marco].jid = jid;
    marcos_placa[marco].pagina = pagina;
    log_info(logger, "## JID: %d - Subida a Memoria - Página: %u - Marco: %d",
             jid, pagina, marco);
    pthread_mutex_unlock(&mutex_memoria_placa);
    return true;
}

bool desbloquear_paginas_memoria(int32_t jid) {
    pthread_mutex_lock(&mutex_memoria_placa);
    t_job_placa* job = buscar_job(jid);
    if (job == NULL) {
        pthread_mutex_unlock(&mutex_memoria_placa);
        return false;
    }
    for (int i = 0; i < list_size(job->paginas); i++)
        ((t_pagina_placa*)list_get(job->paginas, i))->lockeada = false;
    pthread_mutex_unlock(&mutex_memoria_placa);
    return true;
}

static bool rango_fisico_valido(int32_t jid, uint32_t direccion_fisica, uint32_t tamanio) {
    if (tamanio_pagina == 0 || buscar_job(jid) == NULL ||
        direccion_fisica > tamanio_memoria ||
        tamanio > tamanio_memoria - direccion_fisica)
        return false;
    if (tamanio == 0) return true;

    uint32_t primer_marco = direccion_fisica / tamanio_pagina;
    uint32_t ultimo_marco = (direccion_fisica + tamanio - 1) / tamanio_pagina;
    if (ultimo_marco >= cantidad_marcos_placa) return false;
    for (uint32_t marco = primer_marco; marco <= ultimo_marco; marco++)
        if (!marcos_placa[marco].ocupado || marcos_placa[marco].jid != jid)
            return false;
    return true;
}

bool leer_memoria_fisica(int32_t jid, uint32_t direccion_fisica, uint32_t tamanio, void* destino) {
    if (destino == NULL) return false;
    pthread_mutex_lock(&mutex_memoria_placa);
    if (!rango_fisico_valido(jid, direccion_fisica, tamanio)) {
        pthread_mutex_unlock(&mutex_memoria_placa);
        return false;
    }

    esperar_retardo_memoria();
    memcpy(destino, memoria_datos + direccion_fisica, tamanio);
    if (tamanio > 0) {
        uint32_t primer_marco = direccion_fisica / tamanio_pagina;
        uint32_t ultimo_marco = (direccion_fisica + tamanio - 1) / tamanio_pagina;
        for (uint32_t marco = primer_marco; marco <= ultimo_marco; marco++) {
            t_pagina_placa* pagina = buscar_pagina(buscar_job(jid), marcos_placa[marco].pagina);
            if (pagina != NULL) {
                pagina->referenciada = true;
                pagina->ultimo_acceso = ++reloj_acceso;
            }
        }
    }
    log_info(logger, "## JID: %d - Lectura - Dir. Física: %u - Tamaño: %u",
             jid, direccion_fisica, tamanio);
    pthread_mutex_unlock(&mutex_memoria_placa);
    return true;
}

bool escribir_memoria_fisica(int32_t jid, uint32_t direccion_fisica, uint32_t tamanio, const void* origen) {
    if (origen == NULL) return false;
    pthread_mutex_lock(&mutex_memoria_placa);
    if (!rango_fisico_valido(jid, direccion_fisica, tamanio)) {
        pthread_mutex_unlock(&mutex_memoria_placa);
        return false;
    }

    esperar_retardo_memoria();
    memcpy(memoria_datos + direccion_fisica, origen, tamanio);
    if (tamanio > 0) {
        uint32_t primer_marco = direccion_fisica / tamanio_pagina;
        uint32_t ultimo_marco = (direccion_fisica + tamanio - 1) / tamanio_pagina;
        t_job_placa* job = buscar_job(jid);
        for (uint32_t marco = primer_marco; marco <= ultimo_marco; marco++) {
            t_pagina_placa* pagina = buscar_pagina(job, marcos_placa[marco].pagina);
            if (pagina != NULL) {
                pagina->modificada = true;
                pagina->referenciada = true;
                pagina->ultimo_acceso = ++reloj_acceso;
            }
        }
    }
    log_info(logger, "## JID: %d - Escritura - Dir. Física: %u - Tamaño: %u",
             jid, direccion_fisica, tamanio);
    pthread_mutex_unlock(&mutex_memoria_placa);
    return true;
}

bool leer_memoria(int32_t jid, uint32_t direccion, uint32_t tamanio, void* destino) {
    return leer_memoria_resultado(jid, direccion, tamanio, destino) == ACCESO_MEMORIA_OK;
}

t_resultado_acceso_memoria leer_memoria_resultado(int32_t jid, uint32_t direccion, uint32_t tamanio, void* destino) {
    pthread_mutex_lock(&mutex_memoria_placa);
    t_job_placa* job = buscar_job(jid);
    if (job == NULL || destino == NULL || tamanio_pagina == 0 ||
        tamanio > UINT32_MAX - direccion) {
        pthread_mutex_unlock(&mutex_memoria_placa);
        return ACCESO_MEMORIA_INVALIDO;
    }
    if (tamanio == 0) {
        pthread_mutex_unlock(&mutex_memoria_placa);
        return ACCESO_MEMORIA_OK;
    }
    uint32_t pagina_final = (direccion + tamanio - 1) / tamanio_pagina;
    if (pagina_final >= job->paginas_totales) {
        pthread_mutex_unlock(&mutex_memoria_placa);
        return ACCESO_MEMORIA_INVALIDO;
    }

    uint8_t* salida = destino;
    uint32_t direccion_actual = direccion;
    uint32_t restante = tamanio;
    while (restante > 0) {
        uint32_t pagina_numero = direccion_actual / tamanio_pagina;
        uint32_t desplazamiento = direccion_actual % tamanio_pagina;
        uint32_t cantidad = tamanio_pagina - desplazamiento;
        if (cantidad > restante) cantidad = restante;
        t_pagina_placa* pagina = buscar_pagina(job, pagina_numero);
        if (pagina == NULL || !pagina->asignada) {
            pthread_mutex_unlock(&mutex_memoria_placa);
            return ACCESO_MEMORIA_INVALIDO;
        }
        if (!pagina->presente) {
            pthread_mutex_unlock(&mutex_memoria_placa);
            return ACCESO_MEMORIA_PAGE_FAULT;
        }
        uint32_t direccion_fisica = (uint32_t)pagina->marco * tamanio_pagina + desplazamiento;
        memcpy(salida, memoria_datos + direccion_fisica, cantidad);
        pagina->referenciada = true;
        pagina->ultimo_acceso = ++reloj_acceso;
        salida += cantidad;
        direccion_actual += cantidad;
        restante -= cantidad;
    }
    esperar_retardo_memoria();
    pthread_mutex_unlock(&mutex_memoria_placa);
    return ACCESO_MEMORIA_OK;
}

bool escribir_memoria(int32_t jid, uint32_t direccion, uint32_t tamanio, const void* origen) {
    return escribir_memoria_resultado(jid, direccion, tamanio, origen) == ACCESO_MEMORIA_OK;
}

t_resultado_acceso_memoria escribir_memoria_resultado(int32_t jid, uint32_t direccion, uint32_t tamanio, const void* origen) {
    pthread_mutex_lock(&mutex_memoria_placa);
    t_job_placa* job = buscar_job(jid);
    if (job == NULL || origen == NULL || tamanio_pagina == 0 ||
        tamanio > UINT32_MAX - direccion) {
        pthread_mutex_unlock(&mutex_memoria_placa);
        return ACCESO_MEMORIA_INVALIDO;
    }
    if (tamanio == 0) {
        pthread_mutex_unlock(&mutex_memoria_placa);
        return ACCESO_MEMORIA_OK;
    }
    uint32_t pagina_final = (direccion + tamanio - 1) / tamanio_pagina;
    if (pagina_final >= job->paginas_totales) {
        pthread_mutex_unlock(&mutex_memoria_placa);
        return ACCESO_MEMORIA_INVALIDO;
    }

    const uint8_t* entrada = origen;
    uint32_t direccion_actual = direccion;
    uint32_t restante = tamanio;
    while (restante > 0) {
        uint32_t pagina_numero = direccion_actual / tamanio_pagina;
        uint32_t desplazamiento = direccion_actual % tamanio_pagina;
        uint32_t cantidad = tamanio_pagina - desplazamiento;
        if (cantidad > restante) cantidad = restante;
        t_pagina_placa* pagina = buscar_pagina(job, pagina_numero);
        if (pagina == NULL || !pagina->asignada) {
            pthread_mutex_unlock(&mutex_memoria_placa);
            return ACCESO_MEMORIA_INVALIDO;
        }
        if (!pagina->presente) {
            pthread_mutex_unlock(&mutex_memoria_placa);
            return ACCESO_MEMORIA_PAGE_FAULT;
        }
        uint32_t direccion_fisica = (uint32_t)pagina->marco * tamanio_pagina + desplazamiento;
        memcpy(memoria_datos + direccion_fisica, entrada, cantidad);
        pagina->modificada = true;
        pagina->referenciada = true;
        pagina->ultimo_acceso = ++reloj_acceso;
        entrada += cantidad;
        direccion_actual += cantidad;
        restante -= cantidad;
    }
    esperar_retardo_memoria();
    pthread_mutex_unlock(&mutex_memoria_placa);
    return ACCESO_MEMORIA_OK;
}

void imprimir_info_memoria(void) {
    pthread_mutex_lock(&mutex_memoria_placa);
    uint32_t ocupados = 0;
    uint32_t lockeados = 0;
    uint32_t offload_usado = 0;
    for (uint32_t i = 0; i < cantidad_marcos_placa; i++) {
        ocupados += marcos_placa[i].ocupado;
        if (marcos_placa[i].ocupado) {
            t_job_placa* job = buscar_job(marcos_placa[i].jid);
            t_pagina_placa* pagina = job ? buscar_pagina(job, marcos_placa[i].pagina) : NULL;
            lockeados += pagina != NULL && pagina->lockeada;
        }
    }
    for (uint32_t i = 0; i < cantidad_paginas_offload; i++)
        offload_usado += paginas_offload_reservadas[i];

    uint32_t jobs = dictionary_size(jobs_placa);
    double porcentaje_memoria = cantidad_marcos_placa
        ? 100.0 * ocupados / cantidad_marcos_placa : 0.0;
    double porcentaje_offload = cantidad_paginas_offload
        ? 100.0 * offload_usado / cantidad_paginas_offload : 0.0;
    log_info(logger,
             "INFO: Memoria %.2f%% ocupada - Offload %.2f%% ocupado - Frames libres: %u, lockeados: %u, totales: %u - Jobs: %u",
             porcentaje_memoria, porcentaje_offload, cantidad_marcos_placa - ocupados,
             lockeados, cantidad_marcos_placa, jobs);
    pthread_mutex_unlock(&mutex_memoria_placa);
}

void imprimir_tls_memoria(void) {
    pthread_mutex_lock(&mutex_memoria_placa);
    void imprimir_job(char* clave, void* valor) {
        t_job_placa* job = valor;
        uint32_t residentes = 0;
        uint32_t asignadas = 0;
        for (int i = 0; i < list_size(job->paginas); i++) {
            t_pagina_placa* pagina = list_get(job->paginas, i);
            if (!pagina->asignada) continue;
            asignadas++;
            residentes += pagina->presente;
        }
        log_info(logger, "TLS: JID: %s - Páginas residentes: %u - Páginas totales: %u",
                 clave, residentes, asignadas);
    }
    dictionary_iterator(jobs_placa, imprimir_job);
    pthread_mutex_unlock(&mutex_memoria_placa);
}

bool inicializar_memoria_placa(void) {
    int memoria_config = config_get_int_value(config, "TAM_MEMORIA");
    int pagina_config = config_get_int_value(config, "TAM_PAGINA");
    int offload_config = config_get_int_value(config, "TAM_OFFLOAD");
    int retardo_config = config_get_int_value(config, "RETARDO_MEMORIA");
    char* algoritmo = config_get_string_value(config, "ALGORITMO_REEMPLAZO");
    bool memoria_potencia_dos = memoria_config > 0 &&
        (((uint32_t)memoria_config & ((uint32_t)memoria_config - 1)) == 0);
    bool pagina_potencia_dos = pagina_config > 0 &&
        (((uint32_t)pagina_config & ((uint32_t)pagina_config - 1)) == 0);
    if (!memoria_potencia_dos || !pagina_potencia_dos || offload_config <= 0 ||
        retardo_config < 0 || memoria_config % pagina_config != 0 ||
        offload_config % pagina_config != 0 || algoritmo == NULL ||
        (!string_equals_ignore_case(algoritmo, "LRU") &&
         !string_equals_ignore_case(algoritmo, "CLOCK-M"))) {
        log_error(logger, "Configuración de memoria u offload inválida");
        return false;
    }

    tamanio_memoria = (uint32_t)memoria_config;
    tamanio_pagina = (uint32_t)pagina_config;
    cantidad_paginas_offload = (uint32_t)offload_config / tamanio_pagina;
    retardo_memoria = (uint32_t)retardo_config;
    cantidad_marcos_placa = tamanio_memoria / tamanio_pagina;
    memoria_datos = calloc(1, tamanio_memoria);
    marcos_placa = calloc(cantidad_marcos_placa, sizeof(t_marco_placa));
    paginas_offload_reservadas = calloc(cantidad_paginas_offload, sizeof(bool));
    if (memoria_datos == NULL || marcos_placa == NULL ||
        paginas_offload_reservadas == NULL) {
        log_error(logger, "No se pudo reservar la memoria configurada para Placa");
        finalizar_memoria_placa();
        return false;
    }
    for (uint32_t i = 0; i < cantidad_marcos_placa; i++)
        marcos_placa[i].jid = -1;
    if (!inicializar_offload_placa()) {
        log_error(logger, "No se pudo inicializar el Offload");
        finalizar_memoria_placa();
        return false;
    }
    return true;
}

void finalizar_memoria_placa(void) {
    finalizar_offload_placa();
    free(memoria_datos);
    memoria_datos = NULL;
    free(marcos_placa);
    marcos_placa = NULL;
    free(paginas_offload_reservadas);
    paginas_offload_reservadas = NULL;
    cantidad_marcos_placa = 0;
    cantidad_paginas_offload = 0;
}

uint32_t cantidad_paginas_job(int32_t jid) {
    pthread_mutex_lock(&mutex_memoria_placa);
    t_job_placa* job = buscar_job(jid);
    uint32_t cantidad = 0;
    if (job != NULL) {
        for (int i = 0; i < list_size(job->paginas); i++)
            cantidad += ((t_pagina_placa*)list_get(job->paginas, i))->asignada;
    }
    pthread_mutex_unlock(&mutex_memoria_placa);
    return cantidad;
}
