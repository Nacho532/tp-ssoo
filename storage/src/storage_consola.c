#include "storage_consola.h"
#include "storage_fs.h"
#include <commons/string.h>
#include <utils/conexion.h>
#include <poll.h>
#include <string.h>

#define MAX_BYTES_WRITE 20

static void comando_cat(const char* nombre, uint32_t cantidad_bytes) {
    void* contenido = NULL;
    uint32_t tamanio = 0;
    t_resultado_storage r = cargar_checkpoint(nombre, &contenido, &tamanio);
    if (r != STORAGE_OK) {
        printf("Error: %s (%s)\n", nombre, resultado_storage_to_string(r));
        return;
    }
    uint32_t mostrar = cantidad_bytes < tamanio ? cantidad_bytes : tamanio;
    printf("%s (%u de %u bytes): ", nombre, mostrar, tamanio);
    for (uint32_t i = 0; i < mostrar; i++)
        printf("%02X", ((uint8_t*) contenido)[i]);
    printf("\n");
    free(contenido);
}

static void comando_write(const char* nombre, const char* hexa) {
    size_t largo = strlen(hexa);
    if (largo == 0 || largo % 2 != 0 || largo / 2 > MAX_BYTES_WRITE) {
        printf("Error: WRITE acepta de 1 a %d bytes en hexadecimal (cantidad par de dígitos)\n", MAX_BYTES_WRITE);
        return;
    }
    uint8_t bytes[MAX_BYTES_WRITE];
    for (size_t i = 0; i < largo / 2; i++) {
        unsigned int valor;
        if (sscanf(hexa + i * 2, "%2x", &valor) != 1) {
            printf("Error: contenido hexadecimal inválido\n");
            return;
        }
        bytes[i] = (uint8_t) valor;
    }
    t_resultado_storage r = guardar_checkpoint(nombre, bytes, (uint32_t) (largo / 2));
    printf(r == STORAGE_OK ? "OK\n" : "Error: %s\n", resultado_storage_to_string(r));
}

static void comando_rm(const char* nombre) {
    t_resultado_storage r = eliminar_checkpoint(nombre);
    printf(r == STORAGE_OK ? "OK\n" : "Error: %s\n", resultado_storage_to_string(r));
}

void* atender_consola_storage(void* unused) {
    (void) unused;
    char* linea = NULL;
    size_t capacidad = 0;
    struct pollfd entrada = { .fd = STDIN_FILENO, .events = POLLIN };

    while (!cierre_solicitado()) {
        int listo = poll(&entrada, 1, 250);
        if (listo == 0 || (listo < 0 && errno == EINTR)) continue;
        if (listo < 0 || (entrada.revents & (POLLERR | POLLNVAL)) ||
            !(entrada.revents & (POLLIN | POLLHUP)) ||
            getline(&linea, &capacidad, stdin) == -1) break;
        // Se recorta una COPIA: string_trim hace realloc, y getline seguiría usando
        // la capacidad vieja del buffer (escribe fuera de la memoria en la próxima línea)
        char* comando = string_duplicate(linea);
        string_trim(&comando);
        if (string_is_empty(comando)) { free(comando); continue; }

        char** partes = string_split(comando, " ");
        int cantidad = string_array_size(partes);

        if (string_equals_ignore_case(partes[0], "INFO") && cantidad == 1)
            comando_info();
        else if (string_equals_ignore_case(partes[0], "LS") && cantidad == 1)
            comando_ls();
        else if (string_equals_ignore_case(partes[0], "CAT") && cantidad == 3)
            comando_cat(partes[1], (uint32_t) strtoul(partes[2], NULL, 10));
        else if (string_equals_ignore_case(partes[0], "WRITE") && cantidad == 3)
            comando_write(partes[1], partes[2]);
        else if (string_equals_ignore_case(partes[0], "RM") && cantidad == 2)
            comando_rm(partes[1]);
        else
            printf("Comandos: INFO | LS | CAT <nombre> <cantBytes> | WRITE <nombre> <hexa> | RM <nombre>\n");

        string_array_destroy(partes);
        free(comando);
        fflush(stdout);
    }
    free(linea);
    return NULL;
}
