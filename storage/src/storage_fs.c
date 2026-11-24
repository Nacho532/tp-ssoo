#include "storage_fs.h"
#include "storage_journal.h"
#include <commons/string.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>

uint32_t cant_bloques = 0;
uint32_t tam_bloque = 0;
uint32_t bloques_fat = 0;
uint32_t bloques_directorio = 0;
uint32_t primer_bloque_datos = 0;
uint32_t cantidad_entradas_directorio = 0;
uint32_t* tabla_fat = NULL;
pthread_mutex_t mutex_filesystem = PTHREAD_MUTEX_INITIALIZER;

static int fd_volumen = -1;
static uint32_t retardo_acceso = 0;
static bool sincronizar_volumen = false;   // SYNC_FILESYSTEM: fsync del volumen al aplicar cada asiento
static char* path_volumen = NULL;
static char* path_journal = NULL;

/* ================================ Acceso a bloques ================================ */

static void esperar_retardo(void) {
    if (retardo_acceso > 0) usleep(retardo_acceso * 1000);
}

// pread/pwrite van directo al kernel (sin buffer de stdio): lo escrito no se pierde con un kill -9
bool fs_leer_bloque(uint32_t nro_bloque, void* destino) {
    if (nro_bloque >= cant_bloques) return false;
    esperar_retardo();
    ssize_t leidos = pread(fd_volumen, destino, tam_bloque, (off_t) nro_bloque * tam_bloque);
    return leidos == (ssize_t) tam_bloque;
}

bool fs_escribir_bloque(uint32_t nro_bloque, const void* origen) {
    if (nro_bloque >= cant_bloques) return false;
    esperar_retardo();
    ssize_t escritos = pwrite(fd_volumen, origen, tam_bloque, (off_t) nro_bloque * tam_bloque);
    return escritos == (ssize_t) tam_bloque;
}

bool fs_sincronizar(void) {
    if (!sincronizar_volumen) return true;
    return fsync(fd_volumen) == 0;
}

/* ================================ FAT ================================ */

void fs_log_acceso_fat(uint32_t entrada) {
    log_info(logger, "## Acceso FAT - Entrada: %u - Valor: 0x%08X", entrada, tabla_fat[entrada] & FAT_MASCARA);
}

static uint32_t entradas_fat_por_bloque(void) {
    return tam_bloque / sizeof(uint32_t);
}

// Escribe en el volumen SOLO los bloques de la FAT que contienen alguna de estas entradas
bool fs_persistir_entradas_fat(const uint32_t* entradas, uint32_t cantidad) {
    if (cantidad == 0) return true;
    uint32_t por_bloque = entradas_fat_por_bloque();
    bool* modificado = calloc(bloques_fat, sizeof(bool));
    uint8_t* bloque = malloc(tam_bloque);
    bool correcto = modificado != NULL && bloque != NULL;

    for (uint32_t i = 0; correcto && i < cantidad; i++)
        modificado[entradas[i] / por_bloque] = true;

    for (uint32_t b = 0; correcto && b < bloques_fat; b++) {
        if (!modificado[b]) continue;
        memset(bloque, 0, tam_bloque);
        uint32_t desde = b * por_bloque;
        uint32_t hasta = desde + por_bloque < cant_bloques ? desde + por_bloque : cant_bloques;
        memcpy(bloque, &tabla_fat[desde], (hasta - desde) * sizeof(uint32_t));
        correcto = fs_escribir_bloque(1 + b, bloque);
    }

    free(modificado);
    free(bloque);
    return correcto;
}

static bool cargar_fat(void) {
    uint32_t por_bloque = entradas_fat_por_bloque();
    uint8_t* bloque = malloc(tam_bloque);
    if (bloque == NULL) return false;

    for (uint32_t b = 0; b < bloques_fat; b++) {
        if (!fs_leer_bloque(1 + b, bloque)) { free(bloque); return false; }
        uint32_t desde = b * por_bloque;
        uint32_t hasta = desde + por_bloque < cant_bloques ? desde + por_bloque : cant_bloques;
        memcpy(&tabla_fat[desde], bloque, (hasta - desde) * sizeof(uint32_t));
    }
    free(bloque);
    return true;
}

static bool es_bloque_de_datos(uint32_t bloque) {
    return bloque >= primer_bloque_datos && bloque < cant_bloques;
}

// Recorre la cadena desde bloque_inicial. Devuelve un array (malloc) con los bloques en orden.
static bool obtener_cadena(uint32_t bloque_inicial, uint32_t** cadena, uint32_t* cantidad) {
    *cadena = NULL;
    *cantidad = 0;
    if (!es_bloque_de_datos(bloque_inicial)) return false;

    uint32_t* bloques = malloc(sizeof(uint32_t) * (cant_bloques - primer_bloque_datos));
    if (bloques == NULL) return false;

    uint32_t actual = bloque_inicial;
    uint32_t n = 0;
    while (true) {
        if (!es_bloque_de_datos(actual) || n >= cant_bloques - primer_bloque_datos) {
            log_error(logger, "Cadena de la FAT corrupta desde el bloque %u", bloque_inicial);
            free(bloques);
            return false;
        }
        bloques[n++] = actual;
        fs_log_acceso_fat(actual);
        uint32_t siguiente = tabla_fat[actual] & FAT_MASCARA;
        if (siguiente == FAT_FIN) break;
        actual = siguiente;
    }
    *cadena = bloques;
    *cantidad = n;
    return true;
}

// Elige `cantidad` bloques libres (sin marcarlos: eso lo hace el asiento al aplicarse)
static bool elegir_bloques_libres(uint32_t* destino, uint32_t cantidad) {
    uint32_t encontrados = 0;
    for (uint32_t i = primer_bloque_datos; i < cant_bloques && encontrados < cantidad; i++) {
        if ((tabla_fat[i] & FAT_MASCARA) == FAT_LIBRE)
            destino[encontrados++] = i;
    }
    return encontrados == cantidad;
}

static uint32_t contar_bloques_libres(void) {
    uint32_t libres = 0;
    for (uint32_t i = primer_bloque_datos; i < cant_bloques; i++)
        if ((tabla_fat[i] & FAT_MASCARA) == FAT_LIBRE) libres++;
    return libres;
}

/* ================================ Directorio ================================ */

static uint32_t entradas_por_bloque_directorio(void) {
    return tam_bloque / TAM_ENTRADA_DIRECTORIO;
}

static void decodificar_entrada(const uint8_t* datos, t_entrada_directorio* entrada) {
    entrada->estado = datos[0];
    memcpy(entrada->nombre, datos + 1, TAM_NOMBRE_CHECKPOINT);
    entrada->nombre[TAM_NOMBRE_CHECKPOINT - 1] = '\0';
    memcpy(&entrada->tamanio, datos + 24, sizeof(uint32_t));
    memcpy(&entrada->bloque_inicial, datos + 28, sizeof(uint32_t));
}

static void codificar_entrada(uint8_t* datos, const t_entrada_directorio* entrada) {
    memset(datos, 0, TAM_ENTRADA_DIRECTORIO);
    datos[0] = entrada->estado;
    memcpy(datos + 1, entrada->nombre, TAM_NOMBRE_CHECKPOINT);
    memcpy(datos + 24, &entrada->tamanio, sizeof(uint32_t));
    memcpy(datos + 28, &entrada->bloque_inicial, sizeof(uint32_t));
}

bool fs_escribir_entrada_directorio(uint32_t indice, const t_entrada_directorio* entrada) {
    if (indice >= cantidad_entradas_directorio) return false;
    uint32_t nro_bloque = 1 + bloques_fat + indice / entradas_por_bloque_directorio();
    uint32_t desplazamiento = (indice % entradas_por_bloque_directorio()) * TAM_ENTRADA_DIRECTORIO;

    uint8_t* bloque = malloc(tam_bloque);
    bool correcto = bloque != NULL && fs_leer_bloque(nro_bloque, bloque);
    if (correcto) {
        codificar_entrada(bloque + desplazamiento, entrada);
        correcto = fs_escribir_bloque(nro_bloque, bloque);
    }
    free(bloque);
    return correcto;
}

typedef struct {
    int encontrada;                 // índice de la entrada con ese nombre, o -1
    int libre;                      // primera entrada libre, o -1
    t_entrada_directorio entrada;   // contenido de la encontrada
} t_busqueda;

// Lee cada bloque del directorio UNA vez (antes era un bloque por entrada) y corta al encontrarla
static bool buscar_en_directorio(const char* nombre, t_busqueda* resultado) {
    resultado->encontrada = -1;
    resultado->libre = -1;
    uint32_t por_bloque = entradas_por_bloque_directorio();
    uint8_t* bloque = malloc(tam_bloque);
    if (bloque == NULL) return false;

    for (uint32_t b = 0; b < bloques_directorio && resultado->encontrada < 0; b++) {
        if (!fs_leer_bloque(1 + bloques_fat + b, bloque)) { free(bloque); return false; }
        for (uint32_t j = 0; j < por_bloque; j++) {
            uint32_t indice = b * por_bloque + j;
            if (indice >= cantidad_entradas_directorio) break;
            t_entrada_directorio entrada;
            decodificar_entrada(bloque + j * TAM_ENTRADA_DIRECTORIO, &entrada);
            if (entrada.estado == 1 && strcmp(entrada.nombre, nombre) == 0) {
                resultado->encontrada = (int) indice;
                resultado->entrada = entrada;
                break;
            }
            if (entrada.estado == 0 && resultado->libre < 0)
                resultado->libre = (int) indice;
        }
    }
    free(bloque);
    return true;
}

static bool nombre_valido(const char* nombre) {
    return nombre != NULL && strlen(nombre) > 0 && strlen(nombre) < TAM_NOMBRE_CHECKPOINT;
}

/* ================================ Operaciones ================================ */

t_resultado_storage guardar_checkpoint(const char* nombre, const void* contenido, uint32_t tamanio) {
    log_info(logger, "## Solicitud Guardar Checkpoint: %s", nombre != NULL ? nombre : "");
    if (!nombre_valido(nombre)) return STORAGE_NOMBRE_INVALIDO;
    if (tamanio > 0 && contenido == NULL) return STORAGE_ERROR_INTERNO;

    pthread_mutex_lock(&mutex_filesystem);

    t_busqueda busqueda;
    if (!buscar_en_directorio(nombre, &busqueda)) {
        pthread_mutex_unlock(&mutex_filesystem);
        return STORAGE_ERROR_INTERNO;
    }
    if (busqueda.encontrada < 0 && busqueda.libre < 0) {
        log_error(logger, "## ERROR - Directorio lleno al intentar guardar: %s", nombre);
        pthread_mutex_unlock(&mutex_filesystem);
        return STORAGE_DIRECTORIO_LLENO;
    }

    // Si ya existe, se reutilizan sus bloques en el mismo orden y se liberan los que sobren
    uint32_t* anterior = NULL;
    uint32_t cant_anterior = 0;
    if (busqueda.encontrada >= 0 &&
        !obtener_cadena(busqueda.entrada.bloque_inicial, &anterior, &cant_anterior)) {
        pthread_mutex_unlock(&mutex_filesystem);
        return STORAGE_ERROR_INTERNO;
    }

    // Un checkpoint vacío ocupa igual un bloque, así su "primer bloque" siempre es válido
    uint32_t necesarios = tamanio == 0 ? 1 : (tamanio + tam_bloque - 1) / tam_bloque;
    uint32_t reusados = necesarios < cant_anterior ? necesarios : cant_anterior;
    uint32_t nuevos = necesarios - reusados;

    uint32_t* cadena = malloc(sizeof(uint32_t) * necesarios);
    if (cadena == NULL) {
        free(anterior);
        pthread_mutex_unlock(&mutex_filesystem);
        return STORAGE_ERROR_INTERNO;
    }
    if (reusados > 0) memcpy(cadena, anterior, sizeof(uint32_t) * reusados);

    if (!elegir_bloques_libres(cadena + reusados, nuevos)) {
        log_error(logger, "## ERROR - Falta de espacio en FAT al intentar guardar: %s", nombre);
        free(anterior);
        free(cadena);
        pthread_mutex_unlock(&mutex_filesystem);
        return STORAGE_SIN_ESPACIO;
    }

    // Asiento: contenido final de cada bloque, cada entrada de FAT y la entrada de directorio
    t_asiento* asiento = asiento_crear();
    uint8_t* bloque = malloc(tam_bloque);
    const uint8_t* bytes = contenido;
    for (uint32_t i = 0; i < necesarios; i++) {
        memset(bloque, 0, tam_bloque);
        uint32_t desde = i * tam_bloque;
        if (desde < tamanio) {
            uint32_t copiar = tamanio - desde < tam_bloque ? tamanio - desde : tam_bloque;
            memcpy(bloque, bytes + desde, copiar);
        }
        asiento_agregar_write(asiento, cadena[i], bloque);
    }
    free(bloque);

    for (uint32_t i = 0; i < necesarios; i++)
        asiento_agregar_fat(asiento, cadena[i], i + 1 < necesarios ? cadena[i + 1] : FAT_FIN);
    for (uint32_t i = reusados; i < cant_anterior; i++)
        asiento_agregar_fat(asiento, anterior[i], FAT_LIBRE);

    t_entrada_directorio nueva = {0};
    nueva.estado = 1;
    strncpy(nueva.nombre, nombre, TAM_NOMBRE_CHECKPOINT - 1);
    nueva.tamanio = tamanio;
    nueva.bloque_inicial = cadena[0];
    uint32_t indice = busqueda.encontrada >= 0 ? (uint32_t) busqueda.encontrada : (uint32_t) busqueda.libre;
    asiento_agregar_dir(asiento, indice, &nueva);

    bool correcto = asiento_ejecutar(asiento);

    asiento_destruir(asiento);
    free(anterior);
    free(cadena);

    if (correcto)
        log_info(logger, "## Guardado Checkpoint: %s - Tamaño: %u completada", nombre, tamanio);
    else
        log_error(logger, "Falló el guardado del Checkpoint %s", nombre);

    pthread_mutex_unlock(&mutex_filesystem);
    return correcto ? STORAGE_OK : STORAGE_ERROR_INTERNO;
}

t_resultado_storage cargar_checkpoint(const char* nombre, void** contenido, uint32_t* tamanio) {
    log_info(logger, "## Solicitud Cargar Checkpoint: %s", nombre != NULL ? nombre : "");
    *contenido = NULL;
    *tamanio = 0;
    if (!nombre_valido(nombre)) return STORAGE_NOMBRE_INVALIDO;

    pthread_mutex_lock(&mutex_filesystem);

    t_busqueda busqueda;
    if (!buscar_en_directorio(nombre, &busqueda)) {
        pthread_mutex_unlock(&mutex_filesystem);
        return STORAGE_ERROR_INTERNO;
    }
    if (busqueda.encontrada < 0) {
        log_warning(logger, "El Checkpoint %s no existe", nombre);
        pthread_mutex_unlock(&mutex_filesystem);
        return STORAGE_NO_EXISTE;
    }

    uint32_t* cadena = NULL;
    uint32_t cantidad = 0;
    uint32_t total = busqueda.entrada.tamanio;
    if (!obtener_cadena(busqueda.entrada.bloque_inicial, &cadena, &cantidad) ||
        (uint64_t) cantidad * tam_bloque < total) {
        free(cadena);
        pthread_mutex_unlock(&mutex_filesystem);
        return STORAGE_ERROR_INTERNO;
    }

    uint8_t* datos = malloc(total > 0 ? total : 1);
    uint8_t* bloque = malloc(tam_bloque);
    bool correcto = datos != NULL && bloque != NULL;

    for (uint32_t i = 0, leido = 0; correcto && leido < total; i++) {
        correcto = fs_leer_bloque(cadena[i], bloque);
        if (!correcto) break;
        log_info(logger, "## Acceso Bloque - Checkpoint: %s - Bloque: %u", nombre, cadena[i]);
        uint32_t copiar = total - leido < tam_bloque ? total - leido : tam_bloque;
        memcpy(datos + leido, bloque, copiar);
        leido += copiar;
    }

    free(bloque);
    free(cadena);

    if (correcto) {
        *contenido = datos;
        *tamanio = total;
        log_info(logger, "## Carga Checkpoint: %s - Tamaño: %u completada", nombre, total);
    } else {
        free(datos);
    }

    pthread_mutex_unlock(&mutex_filesystem);
    return correcto ? STORAGE_OK : STORAGE_ERROR_INTERNO;
}

t_resultado_storage eliminar_checkpoint(const char* nombre) {
    log_info(logger, "## Solicitud Eliminacion Checkpoint: %s", nombre != NULL ? nombre : "");
    if (!nombre_valido(nombre)) return STORAGE_NOMBRE_INVALIDO;

    pthread_mutex_lock(&mutex_filesystem);

    t_busqueda busqueda;
    if (!buscar_en_directorio(nombre, &busqueda)) {
        pthread_mutex_unlock(&mutex_filesystem);
        return STORAGE_ERROR_INTERNO;
    }
    if (busqueda.encontrada < 0) {
        log_warning(logger, "El Checkpoint %s no existe", nombre);
        pthread_mutex_unlock(&mutex_filesystem);
        return STORAGE_NO_EXISTE;
    }

    uint32_t* cadena = NULL;
    uint32_t cantidad = 0;
    if (!obtener_cadena(busqueda.entrada.bloque_inicial, &cadena, &cantidad)) {
        pthread_mutex_unlock(&mutex_filesystem);
        return STORAGE_ERROR_INTERNO;
    }

    t_asiento* asiento = asiento_crear();
    for (uint32_t i = 0; i < cantidad; i++)
        asiento_agregar_fat(asiento, cadena[i], FAT_LIBRE);
    t_entrada_directorio libre = {0};
    asiento_agregar_dir(asiento, (uint32_t) busqueda.encontrada, &libre);

    bool correcto = asiento_ejecutar(asiento);
    asiento_destruir(asiento);
    free(cadena);

    if (correcto)
        log_info(logger, "## Eliminacion Checkpoint: %s - Tamaño: %u completada", nombre, busqueda.entrada.tamanio);
    else
        log_error(logger, "Falló la eliminación del Checkpoint %s", nombre);

    pthread_mutex_unlock(&mutex_filesystem);
    return correcto ? STORAGE_OK : STORAGE_ERROR_INTERNO;
}

/* ================================ Formateo e inicio ================================ */

// El superbloque se escribe ÚLTIMO: si el proceso muere formateando, al reiniciar no
// tiene la firma y se vuelve a formatear desde cero.
static bool formatear_filesystem(void) {
    if (ftruncate(fd_volumen, (off_t) cant_bloques * tam_bloque) != 0) return false;

    for (uint32_t i = 0; i < cant_bloques; i++)
        tabla_fat[i] = i < primer_bloque_datos ? FAT_RESERVADO : FAT_LIBRE;

    uint8_t* bloque = calloc(1, tam_bloque);
    if (bloque == NULL) return false;
    bool correcto = true;

    uint32_t por_bloque = entradas_fat_por_bloque();
    for (uint32_t b = 0; correcto && b < bloques_fat; b++) {
        memset(bloque, 0, tam_bloque);
        uint32_t desde = b * por_bloque;
        uint32_t hasta = desde + por_bloque < cant_bloques ? desde + por_bloque : cant_bloques;
        memcpy(bloque, &tabla_fat[desde], (hasta - desde) * sizeof(uint32_t));
        correcto = fs_escribir_bloque(1 + b, bloque);
    }

    memset(bloque, 0, tam_bloque);
    for (uint32_t b = 0; correcto && b < bloques_directorio; b++)
        correcto = fs_escribir_bloque(1 + bloques_fat + b, bloque);

    if (correcto) {
        memset(bloque, 0, tam_bloque);
        memcpy(bloque, FIRMA_FS, TAM_FIRMA);
        memcpy(bloque + 11, &tam_bloque, sizeof(uint32_t));
        memcpy(bloque + 15, &cant_bloques, sizeof(uint32_t));
        memcpy(bloque + 19, &bloques_directorio, sizeof(uint32_t));
        correcto = fs_escribir_bloque(0, bloque) && fsync(fd_volumen) == 0;
    }

    free(bloque);
    if (correcto) log_info(logger, "Filesystem creado y formateado: %u bloques de %u bytes", cant_bloques, tam_bloque);
    return correcto;
}

typedef enum { VOLUMEN_VALIDO, VOLUMEN_SIN_FORMATO, VOLUMEN_INCOMPATIBLE } t_estado_volumen;

static t_estado_volumen revisar_volumen(void) {
    struct stat st;
    if (fstat(fd_volumen, &st) != 0 || st.st_size < (off_t) tam_bloque) return VOLUMEN_SIN_FORMATO;

    uint8_t* superbloque = malloc(tam_bloque);
    if (superbloque == NULL || !fs_leer_bloque(0, superbloque)) { free(superbloque); return VOLUMEN_SIN_FORMATO; }

    uint32_t tam, cant, dir;
    memcpy(&tam, superbloque + 11, sizeof(uint32_t));
    memcpy(&cant, superbloque + 15, sizeof(uint32_t));
    memcpy(&dir, superbloque + 19, sizeof(uint32_t));
    bool firmado = memcmp(superbloque, FIRMA_FS, TAM_FIRMA) == 0;
    free(superbloque);

    if (!firmado) return VOLUMEN_SIN_FORMATO;
    if (tam != tam_bloque || cant != cant_bloques || dir != bloques_directorio ||
        (uint64_t) st.st_size != (uint64_t) cant_bloques * tam_bloque)
        return VOLUMEN_INCOMPATIBLE;
    return VOLUMEN_VALIDO;
}

static char* armar_path(const char* carpeta, const char* archivo) {
    bool con_barra = carpeta[strlen(carpeta) - 1] == '/';
    return string_from_format("%s%s%s", carpeta, con_barra ? "" : "/", archivo);
}

bool inicializar_filesystem(void) {
    int cant = config_get_int_value(config, "CANT_BLOQUES");
    int tam = config_get_int_value(config, "TAM_BLOQUE");
    int dir = config_get_int_value(config, "BLOQUES_DIRECTORIO");
    int retardo = config_get_int_value(config, "RETARDO_ACCESO_BLOQUE");
    char* path_storage = config_get_string_value(config, "PATH_STORAGE");

    if (cant <= 0 || tam < 32 || (tam & (tam - 1)) != 0 || dir <= 0 || retardo < 0 ||
        path_storage == NULL || strlen(path_storage) == 0) {
        log_error(logger, "Configuración del filesystem inválida");
        return false;
    }

    cant_bloques = (uint32_t) cant;
    tam_bloque = (uint32_t) tam;
    bloques_directorio = (uint32_t) dir;
    retardo_acceso = (uint32_t) retardo;
    sincronizar_volumen = config_has_property(config, "SYNC_FILESYSTEM") &&
                          string_equals_ignore_case(config_get_string_value(config, "SYNC_FILESYSTEM"), "true");

    bloques_fat = (uint32_t) (((uint64_t) cant_bloques * sizeof(uint32_t) + tam_bloque - 1) / tam_bloque);
    primer_bloque_datos = 1 + bloques_fat + bloques_directorio;
    cantidad_entradas_directorio = bloques_directorio * entradas_por_bloque_directorio();

    if (primer_bloque_datos >= cant_bloques) {
        log_error(logger, "No quedan bloques de datos: FAT %u + directorio %u + superbloque >= %u bloques",
                  bloques_fat, bloques_directorio, cant_bloques);
        return false;
    }

    mkdir(path_storage, 0777);
    path_volumen = armar_path(path_storage, "filesystem.dat");
    path_journal = armar_path(path_storage, "journal.txt");

    tabla_fat = calloc(cant_bloques, sizeof(uint32_t));
    if (tabla_fat == NULL) return false;

    fd_volumen = open(path_volumen, O_RDWR | O_CREAT, 0644);
    if (fd_volumen == -1) {
        log_error(logger, "No se pudo abrir el volumen %s: %s", path_volumen, strerror(errno));
        return false;
    }

    bool formateado = false;
    switch (revisar_volumen()) {
        case VOLUMEN_SIN_FORMATO:
            if (!formatear_filesystem()) return false;
            formateado = true;
            break;
        case VOLUMEN_INCOMPATIBLE:
            log_error(logger, "El volumen %s no coincide con la configuración actual (borrarlo para reformatear)", path_volumen);
            return false;
        case VOLUMEN_VALIDO:
            if (!cargar_fat()) return false;
            log_info(logger, "Filesystem existente cargado: %u bloques de %u bytes", cant_bloques, tam_bloque);
            break;
    }

    // Un volumen recién formateado empieza con un journal vacío
    if (formateado) unlink(path_journal);
    return journal_inicializar(path_journal);
}

void finalizar_filesystem(void) {
    journal_finalizar();
    if (fd_volumen != -1) close(fd_volumen);
    fd_volumen = -1;
    free(tabla_fat);
    tabla_fat = NULL;
    free(path_volumen);
    path_volumen = NULL;
    free(path_journal);
    path_journal = NULL;
}

/* ================================ Consola ================================ */

void comando_info(void) {
    pthread_mutex_lock(&mutex_filesystem);
    uint8_t* bloque = malloc(tam_bloque);
    if (bloque != NULL && fs_leer_bloque(0, bloque)) {
        char firma[TAM_FIRMA + 1] = {0};
        uint32_t tam, cant, dir;
        memcpy(firma, bloque, TAM_FIRMA);
        memcpy(&tam, bloque + 11, sizeof(uint32_t));
        memcpy(&cant, bloque + 15, sizeof(uint32_t));
        memcpy(&dir, bloque + 19, sizeof(uint32_t));
        printf("Superbloque\n");
        printf("  Firma:                  %s\n", firma);
        printf("  Tamaño de bloque:       %u bytes\n", tam);
        printf("  Cantidad de bloques:    %u\n", cant);
        printf("  Bloques de directorio:  %u\n", dir);
        printf("Calculado\n");
        printf("  Bloques de FAT:         %u\n", bloques_fat);
        printf("  Entradas de directorio: %u\n", cantidad_entradas_directorio);
        printf("  Primer bloque de datos: %u\n", primer_bloque_datos);
        printf("  Bloques de datos libres: %u de %u\n", contar_bloques_libres(), cant_bloques - primer_bloque_datos);
    } else {
        printf("Error: no se pudo leer el superbloque\n");
    }
    free(bloque);
    pthread_mutex_unlock(&mutex_filesystem);
}

void comando_ls(void) {
    pthread_mutex_lock(&mutex_filesystem);
    uint32_t por_bloque = entradas_por_bloque_directorio();
    uint8_t* bloque = malloc(tam_bloque);
    uint32_t ocupadas = 0;

    printf("%-8s %-24s %-12s %-14s\n", "Entrada", "Checkpoint", "Tamaño", "Primer bloque");
    for (uint32_t b = 0; bloque != NULL && b < bloques_directorio; b++) {
        if (!fs_leer_bloque(1 + bloques_fat + b, bloque)) break;
        for (uint32_t j = 0; j < por_bloque; j++) {
            t_entrada_directorio entrada;
            decodificar_entrada(bloque + j * TAM_ENTRADA_DIRECTORIO, &entrada);
            if (entrada.estado != 1) continue;
            ocupadas++;
            printf("%-8u %-24s %-12u 0x%08X\n", b * por_bloque + j, entrada.nombre, entrada.tamanio, entrada.bloque_inicial);
        }
    }
    printf("%u entradas ocupadas, %u libres\n", ocupadas, cantidad_entradas_directorio - ocupadas);
    free(bloque);
    pthread_mutex_unlock(&mutex_filesystem);
}
