#include "placa_offload.h"
#include "placa_global.h"
#include <commons/string.h>
#include <stdio.h>
#include <unistd.h>

static FILE* archivo_offload;
static uint32_t tamanio_pagina;
static uint32_t paginas_offload;
static uint32_t tamanio_offload;

static bool acceder(uint32_t pagina, void* buffer, bool escribir) {
    if (archivo_offload == NULL || pagina >= paginas_offload || buffer == NULL) return false;

    pthread_mutex_lock(&mutex_memoria_placa);
    usleep((useconds_t)config_get_int_value(config, "RETARDO_OFFLOAD") * 1000);
    bool posicion_valida = fseek(archivo_offload, (long)pagina * tamanio_pagina, SEEK_SET) == 0;
    size_t resultado = 0;
    if (posicion_valida) {
        resultado = escribir
            ? fwrite(buffer, 1, tamanio_pagina, archivo_offload)
            : fread(buffer, 1, tamanio_pagina, archivo_offload);
        if (escribir) fflush(archivo_offload);
    }
    pthread_mutex_unlock(&mutex_memoria_placa);
    return posicion_valida && resultado == tamanio_pagina;
}

bool inicializar_offload_placa(void) {
    tamanio_pagina = config_get_int_value(config, "TAM_PAGINA");
    tamanio_offload = config_get_int_value(config, "TAM_OFFLOAD");
    paginas_offload = tamanio_pagina == 0 ? 0 : tamanio_offload / tamanio_pagina;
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
    return acceder(pagina_offload, destino, false);
}

bool escribir_pagina_offload(uint32_t pagina_offload, const void* origen) {
    return acceder(pagina_offload, (void*)origen, true);
}
