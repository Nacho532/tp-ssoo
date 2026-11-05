#include "placa_paginacion.h"
#include <commons/string.h>
#include <stdio.h>
#include <unistd.h>

static FILE* archivo_offload;
static uint32_t tamanio_pagina_offload;
static uint32_t paginas_offload;
static uint32_t tamanio_offload;
static uint32_t indice_clock;

static bool acceder_offload(uint32_t pagina, void* buffer, bool escribir) {
    if (archivo_offload == NULL || pagina >= paginas_offload || buffer == NULL) return false;

    pthread_mutex_lock(&mutex_memoria_placa);
    usleep((useconds_t)config_get_int_value(config, "RETARDO_OFFLOAD") * 1000);
    bool posicion_valida = fseek(archivo_offload, (long)pagina * tamanio_pagina_offload, SEEK_SET) == 0;
    size_t resultado = 0;
    if (posicion_valida) {
        resultado = escribir
            ? fwrite(buffer, 1, tamanio_pagina_offload, archivo_offload)
            : fread(buffer, 1, tamanio_pagina_offload, archivo_offload);
        if (escribir) fflush(archivo_offload);
    }
    pthread_mutex_unlock(&mutex_memoria_placa);
    return posicion_valida && resultado == tamanio_pagina_offload;
}

bool inicializar_offload_placa(void) {
    tamanio_pagina_offload = config_get_int_value(config, "TAM_PAGINA");
    tamanio_offload = config_get_int_value(config, "TAM_OFFLOAD");
    paginas_offload = tamanio_pagina_offload == 0 ? 0 : tamanio_offload / tamanio_pagina_offload;
    archivo_offload = fopen(config_get_string_value(config, "PATH_OFFLOAD"), "r+b");
    if (archivo_offload == NULL)
        archivo_offload = fopen(config_get_string_value(config, "PATH_OFFLOAD"), "w+b");
    if (archivo_offload == NULL) return false;

    fseek(archivo_offload, 0, SEEK_END);
    long tamanio_actual = ftell(archivo_offload);
    if (tamanio_actual < 0 || (uint32_t)tamanio_actual < tamanio_offload) {
        if (fseek(archivo_offload, (long)tamanio_offload - 1, SEEK_SET) != 0 ||
            fputc(0, archivo_offload) == EOF || fflush(archivo_offload) != 0) {
            finalizar_offload_placa();
            return false;
        }
    }
    return true;
}

void finalizar_offload_placa(void) {
    if (archivo_offload != NULL) fclose(archivo_offload);
    archivo_offload = NULL;
}

bool leer_pagina_offload(uint32_t pagina_offload, void* destino) {
    return acceder_offload(pagina_offload, destino, false);
}

bool escribir_pagina_offload(uint32_t pagina_offload, const void* origen) {
    return acceder_offload(pagina_offload, (void*)origen, true);
}

t_job_placa* buscar_job_tabla_paginas(int32_t jid) {
    char* clave = string_itoa(jid);
    t_job_placa* job = dictionary_get(jobs_placa, clave);
    free(clave);
    return job;
}

t_pagina_placa* buscar_pagina_tabla_paginas(t_job_placa* job, uint32_t pagina) {
    if (job == NULL) return NULL;
    for (int i = 0; i < list_size(job->paginas); i++) {
        t_pagina_placa* entrada = list_get(job->paginas, i);
        if (entrada->pagina == pagina) return entrada;
    }
    return NULL;
}

uint32_t paginas_necesarias(uint32_t tamanio, uint32_t tamanio_pagina) {
    if (tamanio == 0 || tamanio_pagina == 0) return 0;
    return ((tamanio - 1) / tamanio_pagina) + 1;
}

t_pagina_placa* elegir_victima_reemplazo(void) {
    t_pagina_placa* victima = NULL;
    char* algoritmo = config_get_string_value(config, "ALGORITMO_REEMPLAZO");

    for (uint32_t recorrido = 0; recorrido < cantidad_marcos_placa; recorrido++) {
        uint32_t indice = (indice_clock + recorrido) % cantidad_marcos_placa;
        t_marco_placa* marco = &marcos_placa[indice];
        if (!marco->ocupado) continue;

        t_job_placa* job = buscar_job_tabla_paginas(marco->jid);
        t_pagina_placa* pagina = buscar_pagina_tabla_paginas(job, marco->pagina);
        if (pagina == NULL || pagina->lockeada) continue;

        if (string_equals_ignore_case(algoritmo, "LRU")) {
            if (victima == NULL || pagina->ultimo_acceso < victima->ultimo_acceso)
                victima = pagina;
            continue;
        }

        if (!pagina->modificada) {
            indice_clock = (indice + 1) % cantidad_marcos_placa;
            return pagina;
        }
        if (victima == NULL) victima = pagina;
    }
    if (victima != NULL) avanzar_reloj_reemplazo();
    return victima;
}

void avanzar_reloj_reemplazo(void) {
    if (cantidad_marcos_placa > 0)
        indice_clock = (indice_clock + 1) % cantidad_marcos_placa;
}
