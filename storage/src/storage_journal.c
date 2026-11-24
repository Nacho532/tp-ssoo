#include "storage_journal.h"
#include <commons/string.h>
#include <errno.h>
#include <string.h>
#include <unistd.h>
#include <stdint.h>

static FILE* archivo_journal = NULL;
static uint32_t proximo_id = 1;
static uint32_t retardo_commit = 0;
static char* path_abierto = NULL;

#define PREFIJO_STARTED  "RECORD_STARTED: "
#define PREFIJO_COMMIT   "RECORD_COMMITED: "
#define PREFIJO_APPLIED  "RECORD_APPLIED: "
#define PREFIJO_DIR      "OP_DIR: "
#define PREFIJO_FAT      "OP_FAT: "
#define PREFIJO_WRITE    "OP_WRITE: "
#define SEPARADOR_NOMBRE " - Checkpoint "

/* ================================ Asientos ================================ */

t_asiento* asiento_crear(void) {
    t_asiento* asiento = malloc(sizeof(t_asiento));
    asiento->id = 0;
    asiento->modificaciones = list_create();
    return asiento;
}

static t_modificacion* modificacion_crear(t_tipo_modificacion tipo, uint32_t indice) {
    t_modificacion* m = calloc(1, sizeof(t_modificacion));
    m->tipo = tipo;
    m->indice = indice;
    return m;
}

void asiento_agregar_dir(t_asiento* asiento, uint32_t indice, const t_entrada_directorio* entrada) {
    t_modificacion* m = modificacion_crear(MOD_DIR, indice);
    m->entrada = *entrada;
    list_add(asiento->modificaciones, m);
}

void asiento_agregar_fat(t_asiento* asiento, uint32_t entrada, uint32_t valor) {
    t_modificacion* m = modificacion_crear(MOD_FAT, entrada);
    m->valor = valor;
    list_add(asiento->modificaciones, m);
}

void asiento_agregar_write(t_asiento* asiento, uint32_t bloque, const void* contenido) {
    t_modificacion* m = modificacion_crear(MOD_WRITE, bloque);
    m->contenido = malloc(tam_bloque);
    memcpy(m->contenido, contenido, tam_bloque);
    list_add(asiento->modificaciones, m);
}

static void modificacion_destruir(void* elemento) {
    t_modificacion* m = elemento;
    free(m->contenido);
    free(m);
}

void asiento_destruir(t_asiento* asiento) {
    if (asiento == NULL) return;
    list_destroy_and_destroy_elements(asiento->modificaciones, modificacion_destruir);
    free(asiento);
}

/* ================================ Texto del journal ================================ */

static char* bytes_a_hexa(const uint8_t* bytes, uint32_t cantidad) {
    char* hexa = malloc(cantidad * 2 + 1);
    for (uint32_t i = 0; i < cantidad; i++)
        sprintf(hexa + i * 2, "%02X", bytes[i]);
    hexa[cantidad * 2] = '\0';
    return hexa;
}

static bool hexa_a_bytes(const char* hexa, uint8_t* destino, uint32_t cantidad) {
    if (strlen(hexa) != cantidad * 2) return false;
    for (uint32_t i = 0; i < cantidad; i++) {
        unsigned int valor;
        if (sscanf(hexa + i * 2, "%2x", &valor) != 1) return false;
        destino[i] = (uint8_t) valor;
    }
    return true;
}

// Con contenido = la línea del journal; sin contenido = la descripción corta para el log
static char* modificacion_a_texto(const t_modificacion* m, bool con_contenido) {
    switch (m->tipo) {
        case MOD_DIR:
            return string_from_format(PREFIJO_DIR "Directorio %u - Estado %u - Tamaño %u - Bloque Inicial 0x%08X" SEPARADOR_NOMBRE "%s",
                                      m->indice, m->entrada.estado, m->entrada.tamanio,
                                      m->entrada.bloque_inicial, m->entrada.nombre);
        case MOD_FAT:
            return string_from_format(PREFIJO_FAT "Entrada 0x%08X -> Valor 0x%08X", m->indice, m->valor);
        case MOD_WRITE: {
            if (!con_contenido) return string_from_format(PREFIJO_WRITE "Bloque 0x%08X", m->indice);
            char* hexa = bytes_a_hexa(m->contenido, tam_bloque);
            char* linea = string_from_format(PREFIJO_WRITE "Bloque 0x%08X - Contenido: %s", m->indice, hexa);
            free(hexa);
            return linea;
        }
    }
    return string_duplicate("");
}

// Devuelve NULL si la línea no es una modificación bien formada
static t_modificacion* texto_a_modificacion(const char* linea) {
    unsigned int indice, valor, estado, tamanio, bloque;
    int consumidos = 0;

    if (string_starts_with((char*) linea, PREFIJO_DIR)) {
        if (sscanf(linea, PREFIJO_DIR "Directorio %u - Estado %u - Tamaño %u - Bloque Inicial 0x%x",
                   &indice, &estado, &tamanio, &bloque) != 4) return NULL;
        const char* nombre = strstr(linea, SEPARADOR_NOMBRE);
        if (nombre == NULL) return NULL;
        nombre += strlen(SEPARADOR_NOMBRE);
        if (strlen(nombre) >= TAM_NOMBRE_CHECKPOINT) return NULL;

        t_modificacion* m = modificacion_crear(MOD_DIR, indice);
        m->entrada.estado = (uint8_t) estado;
        strncpy(m->entrada.nombre, nombre, TAM_NOMBRE_CHECKPOINT - 1);
        m->entrada.tamanio = tamanio;
        m->entrada.bloque_inicial = bloque;
        return m;
    }
    if (string_starts_with((char*) linea, PREFIJO_FAT)) {
        if (sscanf(linea, PREFIJO_FAT "Entrada 0x%x -> Valor 0x%x", &indice, &valor) != 2) return NULL;
        t_modificacion* m = modificacion_crear(MOD_FAT, indice);
        m->valor = valor;
        return m;
    }
    if (string_starts_with((char*) linea, PREFIJO_WRITE)) {
        if (sscanf(linea, PREFIJO_WRITE "Bloque 0x%x - Contenido: %n", &indice, &consumidos) != 1 || consumidos == 0)
            return NULL;
        t_modificacion* m = modificacion_crear(MOD_WRITE, indice);
        m->contenido = malloc(tam_bloque);
        if (!hexa_a_bytes(linea + consumidos, m->contenido, tam_bloque)) {
            modificacion_destruir(m);
            return NULL;
        }
        return m;
    }
    return NULL;
}

/* ================================ Escritura ================================ */

// fwrite + fflush + fsync: el asiento queda en disco antes de seguir
static bool journal_escribir(const char* linea) {
    if (fprintf(archivo_journal, "%s\n", linea) < 0) return false;
    return fflush(archivo_journal) == 0 && fsync(fileno(archivo_journal)) == 0;
}

static bool journal_marcar(uint32_t id, bool applied) {
    char* linea = string_from_format("%s%u", applied ? PREFIJO_APPLIED : PREFIJO_COMMIT, id);
    bool correcto = journal_escribir(linea);
    free(linea);
    if (correcto)
        log_info(logger, "## Nueva marca en asiento: %u: - %s", id, applied ? "APPLIED" : "COMMIT");
    return correcto;
}

/* ================================ Aplicar ================================ */

static bool modificacion_valida(const t_modificacion* m) {
    switch (m->tipo) {
        case MOD_DIR:   return m->indice < cantidad_entradas_directorio;
        case MOD_FAT:   return m->indice >= primer_bloque_datos && m->indice < cant_bloques;
        case MOD_WRITE: return m->indice >= primer_bloque_datos && m->indice < cant_bloques;
    }
    return false;
}

// Escribe en el volumen el contenido final de cada modificación. Idempotente.
static bool aplicar_asiento(t_asiento* asiento) {
    int cantidad = list_size(asiento->modificaciones);
    uint32_t* entradas_fat = malloc(sizeof(uint32_t) * (cantidad > 0 ? cantidad : 1));
    uint32_t cant_fat = 0;
    t_modificacion* dir = NULL;
    const char* nombre = "";

    // Nombre para el log de acceso a bloques: el de la entrada de directorio del asiento
    for (int i = 0; i < cantidad; i++) {
        t_modificacion* m = list_get(asiento->modificaciones, i);
        if (m->tipo == MOD_DIR) { dir = m; nombre = m->entrada.nombre; }
    }

    bool correcto = true;
    for (int i = 0; correcto && i < cantidad; i++) {
        t_modificacion* m = list_get(asiento->modificaciones, i);
        if (!modificacion_valida(m)) {
            log_error(logger, "Asiento %u: modificación fuera de rango (entrada/bloque %u)", asiento->id, m->indice);
            correcto = false;
            break;
        }
        if (m->tipo == MOD_WRITE) {
            correcto = fs_escribir_bloque(m->indice, m->contenido);
            if (correcto) log_info(logger, "## Acceso Bloque - Checkpoint: %s - Bloque: %u", nombre, m->indice);
        } else if (m->tipo == MOD_FAT) {
            tabla_fat[m->indice] = m->valor;
            fs_log_acceso_fat(m->indice);
            entradas_fat[cant_fat++] = m->indice;
        }
    }

    // La FAT se escribe una vez por bloque modificado, y la entrada de directorio al final
    if (correcto) correcto = fs_persistir_entradas_fat(entradas_fat, cant_fat);
    if (correcto && dir != NULL) correcto = fs_escribir_entrada_directorio(dir->indice, &dir->entrada);
    if (correcto) correcto = fs_sincronizar();

    free(entradas_fat);
    return correcto;
}

bool asiento_ejecutar(t_asiento* asiento) {
    asiento->id = proximo_id++;

    // 1) El asiento completo al journal
    log_info(logger, "## Asiento iniciado: %u", asiento->id);
    char* inicio = string_from_format("%s%u", PREFIJO_STARTED, asiento->id);
    bool correcto = fprintf(archivo_journal, "%s\n", inicio) >= 0;
    free(inicio);

    for (int i = 0; correcto && i < list_size(asiento->modificaciones); i++) {
        t_modificacion* m = list_get(asiento->modificaciones, i);
        char* linea = modificacion_a_texto(m, true);
        correcto = fprintf(archivo_journal, "%s\n", linea) >= 0;
        free(linea);
        char* descripcion = modificacion_a_texto(m, false);
        log_info(logger, "## Asiento: %u - Modificacion: %s", asiento->id, descripcion);
        free(descripcion);
    }
    correcto = correcto && fflush(archivo_journal) == 0 && fsync(fileno(archivo_journal)) == 0;
    if (!correcto) {
        log_error(logger, "No se pudo escribir el asiento %u en el journal", asiento->id);
        return false;
    }

    // 2) Recién con el asiento en disco se marca COMMIT
    if (retardo_commit > 0) usleep(retardo_commit * 1000);
    if (!journal_marcar(asiento->id, false)) return false;

    // 3) Se aplica al filesystem y se marca APPLIED
    if (!aplicar_asiento(asiento)) {
        log_error(logger, "Falló la aplicación del asiento %u: se reintentará al reiniciar", asiento->id);
        return false;
    }
    return journal_marcar(asiento->id, true);
}

/* ================================ Recuperación ================================ */

typedef struct {
    t_asiento* asiento;
    bool commit;
    bool applied;
    bool corrupto;
} t_asiento_leido;

// Asiento con COMMIT y sin APPLIED -> se re-aplica. Cualquier otro -> se descarta.
// Devuelve true si hay que agregarle la marca APPLIED al journal.
static bool recuperar_asiento(t_asiento_leido* leido) {
    if (leido->asiento == NULL) return false;
    uint32_t id = leido->asiento->id;
    bool reaplicar = leido->commit && !leido->applied;

    if (reaplicar && leido->corrupto) {
        log_error(logger, "El asiento %u tiene COMMIT pero líneas ilegibles: no se puede re-aplicar", id);
        reaplicar = false;
    }

    bool aplicado = reaplicar && aplicar_asiento(leido->asiento);
    if (reaplicar && !aplicado)
        log_error(logger, "No se pudo re-aplicar el asiento %u", id);

    log_info(logger, "## Recuperación - Asiento: %u - %s", id, aplicado ? "APLICADO" : "DESCARTADO");

    asiento_destruir(leido->asiento);
    leido->asiento = NULL;
    return aplicado;
}

static void finalizar_lectura(t_asiento_leido* leido, t_list* para_marcar) {
    if (leido->asiento == NULL) return;
    uint32_t id = leido->asiento->id;
    if (recuperar_asiento(leido)) list_add(para_marcar, (void*) (uintptr_t) id);
}

static bool recorrer_journal(const char* path, t_list* para_marcar, uint32_t* ultimo_id) {
    FILE* archivo = fopen(path, "r");
    if (archivo == NULL) return errno == ENOENT;   // primer inicio: no hay journal todavía

    t_asiento_leido actual = {0};
    char* linea = NULL;
    size_t capacidad = 0;
    ssize_t largo;
    unsigned int id;

    while ((largo = getline(&linea, &capacidad, archivo)) != -1) {
        // Una línea sin '\n' quedó cortada por una caída: no cuenta
        if (largo == 0 || linea[largo - 1] != '\n') continue;
        linea[largo - 1] = '\0';

        if (string_starts_with(linea, PREFIJO_STARTED) && sscanf(linea, PREFIJO_STARTED "%u", &id) == 1) {
            finalizar_lectura(&actual, para_marcar);
            actual = (t_asiento_leido) {0};
            actual.asiento = asiento_crear();
            actual.asiento->id = id;
            if (id > *ultimo_id) *ultimo_id = id;
        } else if (actual.asiento == NULL) {
            continue;   // línea suelta antes del primer asiento
        } else if (string_starts_with(linea, PREFIJO_COMMIT)) {
            if (sscanf(linea, PREFIJO_COMMIT "%u", &id) == 1 && id == actual.asiento->id) actual.commit = true;
        } else if (string_starts_with(linea, PREFIJO_APPLIED)) {
            if (sscanf(linea, PREFIJO_APPLIED "%u", &id) == 1 && id == actual.asiento->id) actual.applied = true;
        } else if (!actual.commit) {
            t_modificacion* m = texto_a_modificacion(linea);
            if (m != NULL) list_add(actual.asiento->modificaciones, m);
            else actual.corrupto = true;
        }
    }
    finalizar_lectura(&actual, para_marcar);   // el último asiento (el único que puede estar incompleto)
    free(linea);
    fclose(archivo);
    return true;
}

// Si el archivo quedó cortado a mitad de una línea, la próxima escritura empieza en un renglón nuevo
static bool terminar_en_renglon_nuevo(FILE* archivo) {
    if (fseek(archivo, 0, SEEK_END) != 0) return false;
    long tamanio = ftell(archivo);
    if (tamanio <= 0) return true;
    FILE* lector = fopen(path_abierto, "r");
    if (lector == NULL) return false;
    fseek(lector, tamanio - 1, SEEK_SET);
    int ultimo = fgetc(lector);
    fclose(lector);
    return ultimo == '\n' || fputc('\n', archivo) != EOF;
}

bool journal_inicializar(const char* path_journal) {
    retardo_commit = (uint32_t) config_get_int_value(config, "RETARDO_COMMIT");

    t_list* para_marcar = list_create();
    uint32_t ultimo_id = 0;
    if (!recorrer_journal(path_journal, para_marcar, &ultimo_id)) {
        log_error(logger, "No se pudo leer el journal %s", path_journal);
        list_destroy(para_marcar);
        return false;
    }
    proximo_id = ultimo_id + 1;

    path_abierto = string_duplicate((char*) path_journal);
    archivo_journal = fopen(path_journal, "a");
    bool correcto = archivo_journal != NULL && terminar_en_renglon_nuevo(archivo_journal);

    // Los asientos re-aplicados quedan marcados, así no se vuelven a aplicar en el próximo inicio
    for (int i = 0; correcto && i < list_size(para_marcar); i++)
        correcto = journal_marcar((uint32_t) (uintptr_t) list_get(para_marcar, i), true);

    list_destroy(para_marcar);
    if (!correcto) log_error(logger, "No se pudo abrir el journal %s", path_journal);
    return correcto;
}

void journal_finalizar(void) {
    if (archivo_journal != NULL) fclose(archivo_journal);
    archivo_journal = NULL;
    free(path_abierto);
    path_abierto = NULL;
}
