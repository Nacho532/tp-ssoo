#include "storage_fs.h"
#include <commons/string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>

FILE* archivo_filesystem = NULL;
uint32_t* tabla_fat = NULL;
uint32_t primer_bloque_datos = 0;
uint32_t cantidad_entradas_directorio = 0;
pthread_mutex_t mutex_filesystem = PTHREAD_MUTEX_INITIALIZER;

static uint32_t cant_bloques;
static uint32_t tam_bloque;
static uint32_t bloques_directorio;
static uint32_t bloques_fat;
static uint32_t retardo_acceso;
static char* path_archivo_filesystem = NULL;
static char* path_archivo_journal = NULL;

static void log_acceso_fat(uint32_t entrada) {
    log_info(logger, "## Acceso FAT - Entrada: %u - Valor: 0x%08X",
        entrada, tabla_fat[entrada] & 0x0FFFFFFF);
}

static void esperar_retardo(void) {
    if (retardo_acceso > 0) usleep(retardo_acceso * 1000);
}

static bool leer_bloque(uint32_t nro_bloque, void* destino) {
    if (nro_bloque >= cant_bloques) return false;

    esperar_retardo();

    if (fseek(archivo_filesystem, (long)nro_bloque * tam_bloque, SEEK_SET) != 0)
        return false;

    if (fread(destino, tam_bloque, 1, archivo_filesystem) != 1)
        return false;

    return true;
}

static bool escribir_bloque(uint32_t nro_bloque, const void* origen) {
    if (nro_bloque >= cant_bloques) return false;

    esperar_retardo();

    if (fseek(archivo_filesystem, (long)nro_bloque * tam_bloque, SEEK_SET) != 0)
        return false;

    if (fwrite(origen, tam_bloque, 1, archivo_filesystem) != 1)
        return false;

    fflush(archivo_filesystem);

    return true;
}

// DIRECTORIO

static bool leer_entrada_directorio(uint32_t indice, t_entrada_directorio* entrada) {
    if (indice >= cantidad_entradas_directorio) return false;

    uint32_t offset = indice * TAM_ENTRADA_DIRECTORIO;
    uint32_t nro_bloque = 1 + bloques_fat + offset / tam_bloque;
    uint32_t desplazamiento = offset % tam_bloque;

    uint8_t* bloque = malloc(tam_bloque);
    if (bloque == NULL) return false;

    bool correcto = leer_bloque(nro_bloque, bloque);

    if (correcto) {
        uint8_t* datos = bloque + desplazamiento;

        entrada->estado = datos[0];
        memcpy(entrada->nombre, datos + 1, TAM_NOMBRE_CHECKPOINT);
        memcpy(&entrada->tamanio, datos + 24, sizeof(uint32_t));
        memcpy(&entrada->bloque_inicial, datos + 28, sizeof(uint32_t));
    }

    free(bloque);

    return correcto;
}

static bool escribir_entrada_directorio(uint32_t indice, const t_entrada_directorio* entrada) {
    if (indice >= cantidad_entradas_directorio) return false;

    uint32_t offset = indice * TAM_ENTRADA_DIRECTORIO;
    uint32_t nro_bloque = 1 + bloques_fat + offset / tam_bloque;
    uint32_t desplazamiento = offset % tam_bloque;

    uint8_t* bloque = malloc(tam_bloque);
    if (bloque == NULL) return false;

    bool correcto = leer_bloque(nro_bloque, bloque);

    if (correcto) {
        uint8_t* datos = bloque + desplazamiento;

        memset(datos, 0, TAM_ENTRADA_DIRECTORIO);

        datos[0] = entrada->estado;
        memcpy(datos + 1, entrada->nombre, TAM_NOMBRE_CHECKPOINT);
        memcpy(datos + 24, &entrada->tamanio, sizeof(uint32_t));
        memcpy(datos + 28, &entrada->bloque_inicial, sizeof(uint32_t));

        correcto = escribir_bloque(nro_bloque, bloque);
    }

    free(bloque);

    return correcto;
}

static int buscar_entrada(char* nombre) {
    t_entrada_directorio entrada;

    for (uint32_t i = 0; i < cantidad_entradas_directorio; i++) {
        if (!leer_entrada_directorio(i, &entrada)) return -1;

        if (entrada.estado == 1 && strcmp(entrada.nombre, nombre) == 0)
            return (int)i;
    }

    return -1;
}

static int buscar_entrada_libre(void) {
    t_entrada_directorio entrada;

    for (uint32_t i = 0; i < cantidad_entradas_directorio; i++) {
        if (!leer_entrada_directorio(i, &entrada)) return -1;

        if (entrada.estado == 0) return (int)i;
    }

    return -1;
}

// FAT

static uint32_t contar_bloques_cadena(uint32_t bloque_inicial) {
    if (bloque_inicial < primer_bloque_datos || bloque_inicial >= cant_bloques)
        return 0;

    uint32_t cantidad = 0;
    uint32_t actual = bloque_inicial;

    while (actual >= primer_bloque_datos &&
           actual < cant_bloques &&
           cantidad < cant_bloques) {

        cantidad++;

        log_acceso_fat(actual);

        uint32_t siguiente = tabla_fat[actual] & 0x0FFFFFFF;

        if (siguiente == FAT_FIN) break;

        if (siguiente < primer_bloque_datos || siguiente >= cant_bloques)
            return 0;

        actual = siguiente;
    }

    return cantidad;
}

static void liberar_cadena(uint32_t bloque_inicial) {
    if (bloque_inicial < primer_bloque_datos || bloque_inicial >= cant_bloques)
        return;

    uint32_t actual = bloque_inicial;
    uint32_t recorridos = 0;

    while (actual >= primer_bloque_datos &&
           actual < cant_bloques &&
           recorridos < cant_bloques) {

        log_acceso_fat(actual);

        uint32_t siguiente = tabla_fat[actual] & 0x0FFFFFFF;

        tabla_fat[actual] = FAT_LIBRE;

        log_info(logger, "## Acceso FAT - Entrada: %u - Valor: 0x%08X",
            actual, tabla_fat[actual]);

        recorridos++;

        if (siguiente == FAT_FIN ||
            siguiente < primer_bloque_datos ||
            siguiente >= cant_bloques)
            break;

        actual = siguiente;
    }
}

static uint32_t contar_bloques_libres(void) {
    uint32_t libres = 0;

    for (uint32_t i = primer_bloque_datos; i < cant_bloques; i++) {
        if ((tabla_fat[i] & 0x0FFFFFFF) == FAT_LIBRE)
            libres++;
    }

    return libres;
}

static bool persistir_fat(void) {
    uint32_t entradas_por_bloque = tam_bloque / sizeof(uint32_t);
    uint32_t indice = 0;

    uint8_t* bloque = calloc(1, tam_bloque);
    if (bloque == NULL) return false;

    for (uint32_t b = 0; b < bloques_fat; b++) {
        memset(bloque, 0, tam_bloque);

        for (uint32_t j = 0;
             j < entradas_por_bloque && indice < cant_bloques;
             j++, indice++) {

            memcpy(bloque + j * sizeof(uint32_t),
                &tabla_fat[indice], sizeof(uint32_t));
        }

        if (!escribir_bloque(1 + b, bloque)) {
            free(bloque);
            return false;
        }
    }

    free(bloque);

    return true;
}

// FORMATEO

static bool formatear_filesystem(void) {
    uint64_t tamanio_total = (uint64_t)cant_bloques * tam_bloque;

    int fd = fileno(archivo_filesystem);

    if (ftruncate(fd, (off_t)tamanio_total) != 0)
        return false;

    uint8_t* bloque = calloc(1, tam_bloque);
    if (bloque == NULL) return false;

    // Crear superbloque

    memcpy(bloque, "FAT32_TRAIN", 11);
    memcpy(bloque + 11, &tam_bloque, sizeof(uint32_t));
    memcpy(bloque + 15, &cant_bloques, sizeof(uint32_t));
    memcpy(bloque + 19, &bloques_directorio, sizeof(uint32_t));

    if (!escribir_bloque(0, bloque)) {
        free(bloque);
        return false;
    }

    free(bloque);

    // Inicializar FAT

    for (uint32_t i = 0; i < cant_bloques; i++) {
        tabla_fat[i] = (i < primer_bloque_datos)
            ? FAT_RESERVADO
            : FAT_LIBRE;
    }

    if (!persistir_fat()) return false;

    // Inicializar directorio

    bloque = calloc(1, tam_bloque);
    if (bloque == NULL) return false;

    for (uint32_t i = 0; i < bloques_directorio; i++) {
        if (!escribir_bloque(1 + bloques_fat + i, bloque)) {
            free(bloque);
            return false;
        }
    }

    free(bloque);

    fflush(archivo_filesystem);

    log_info(logger, "Filesystem creado y formateado correctamente");

    return true;
}

// CARGAR FAT EXISTENTE

static bool cargar_fat(void) {
    uint8_t* bloque = malloc(tam_bloque);
    if (bloque == NULL) return false;

    uint32_t indice = 0;

    for (uint32_t b = 0; b < bloques_fat; b++) {
        if (!leer_bloque(1 + b, bloque)) {
            free(bloque);
            return false;
        }

        for (uint32_t j = 0;
             j < tam_bloque / sizeof(uint32_t) && indice < cant_bloques;
             j++, indice++) {

            memcpy(&tabla_fat[indice],
                bloque + j * sizeof(uint32_t), sizeof(uint32_t));
        }
    }

    free(bloque);

    return true;
}


/*
 * Journaling por snapshot: antes de modificar el volumen se persiste una
 * copia completa. Si el proceso cae antes de confirmar, al reiniciar se
 * restaura el volumen anterior. El archivo se elimina solamente despues
 * de sincronizar el Filesystem actualizado.
 */
static bool journal_iniciar(void) {
    FILE* origen = fopen(path_archivo_filesystem, "rb");
    if (origen == NULL) return false;
    FILE* journal = fopen(path_archivo_journal, "wb");
    if (journal == NULL) { fclose(origen); return false; }

    uint8_t* bloque = malloc(tam_bloque);
    bool correcto = bloque != NULL;
    for (uint32_t i = 0; correcto && i < cant_bloques; i++) {
        if (fread(bloque, tam_bloque, 1, origen) != 1 ||
            fwrite(bloque, tam_bloque, 1, journal) != 1)
            correcto = false;
    }
    free(bloque);
    if (correcto) correcto = fflush(journal) == 0 && fsync(fileno(journal)) == 0;
    fclose(origen);
    fclose(journal);
    if (!correcto) unlink(path_archivo_journal);
    return correcto;
}

static bool journal_restaurar(void) {
    FILE* journal = fopen(path_archivo_journal, "rb");
    if (journal == NULL) return errno == ENOENT;

    FILE* destino = fopen(path_archivo_filesystem, "r+b");
    if (destino == NULL) { fclose(journal); return false; }

    uint8_t* bloque = malloc(tam_bloque);
    bool correcto = bloque != NULL;
    for (uint32_t i = 0; correcto && i < cant_bloques; i++) {
        if (fread(bloque, tam_bloque, 1, journal) != 1 ||
            fwrite(bloque, tam_bloque, 1, destino) != 1)
            correcto = false;
    }
    free(bloque);
    if (correcto) correcto = fflush(destino) == 0 && fsync(fileno(destino)) == 0;
    fclose(journal);
    fclose(destino);
    if (correcto) {
        unlink(path_archivo_journal);
        log_info(logger, "## JOURNAL - Filesystem restaurado correctamente");
    }
    return correcto;
}

static bool journal_confirmar(void) {
    if (fflush(archivo_filesystem) != 0 ||
        fsync(fileno(archivo_filesystem)) != 0)
        return false;
    if (unlink(path_archivo_journal) != 0 && errno != ENOENT)
        return false;
    log_info(logger, "## JOURNAL - Operacion confirmada correctamente");
    return true;
}

static bool journal_cancelar(void) {
    if (!journal_restaurar()) return false;
    return cargar_fat();
}

// INICIALIZACION

bool inicializar_filesystem(void) {
    int cant_bloques_config = config_get_int_value(config, "CANT_BLOQUES");
    int tam_bloque_config = config_get_int_value(config, "TAM_BLOQUE");
    int bloques_directorio_config = config_get_int_value(config, "BLOQUES_DIRECTORIO");
    int retardo_acceso_config = config_get_int_value(config, "RETARDO_ACCESO_BLOQUE");

    if (cant_bloques_config <= 0 ||
        tam_bloque_config < 32 ||
        (tam_bloque_config & (tam_bloque_config - 1)) != 0 ||
        bloques_directorio_config <= 0 ||
        retardo_acceso_config < 0 ||
        tam_bloque_config % sizeof(uint32_t) != 0) {

        log_error(logger, "Configuracion de filesystem invalida");
        return false;
    }

    cant_bloques = (uint32_t)cant_bloques_config;
    tam_bloque = (uint32_t)tam_bloque_config;
    bloques_directorio = (uint32_t)bloques_directorio_config;
    retardo_acceso = (uint32_t)retardo_acceso_config;

    bloques_fat = (uint32_t)(
        ((uint64_t)cant_bloques * sizeof(uint32_t) + tam_bloque - 1)
        / tam_bloque
    );

    primer_bloque_datos = 1 + bloques_fat + bloques_directorio;

    if (primer_bloque_datos >= cant_bloques) {
        log_error(logger, "No hay bloques disponibles para datos");
        return false;
    }

    cantidad_entradas_directorio =
        (bloques_directorio * tam_bloque) / TAM_ENTRADA_DIRECTORIO;

    if (cantidad_entradas_directorio == 0) return false;

    char* path_storage = config_get_string_value(config, "PATH_STORAGE");

    if (path_storage == NULL || strlen(path_storage) == 0)
        return false;

    mkdir(path_storage, 0777);

    path_archivo_filesystem = string_from_format("%s%s",
        path_storage,
        (path_storage[strlen(path_storage) - 1] == '/')
            ? "filesystem.dat"
            : "/filesystem.dat"
    );

    path_archivo_journal = string_from_format("%s%s",
        path_storage,
        (path_storage[strlen(path_storage) - 1] == '/') ? "journal.dat" : "/journal.dat"
    );

    tabla_fat = malloc(cant_bloques * sizeof(uint32_t));

    if (tabla_fat == NULL) return false;

    archivo_filesystem = fopen(path_archivo_filesystem, "r+b");

    if (archivo_filesystem == NULL && errno == ENOENT)
        archivo_filesystem = fopen(path_archivo_filesystem, "w+b");

    if (archivo_filesystem == NULL) {
        log_error(logger, "No se pudo abrir el volumen %s",
            path_archivo_filesystem);
        return false;
    }

    struct stat st;

    if (stat(path_archivo_filesystem, &st) != 0)
        return false;

    // Si quedó un Journal por una caída, restaurar antes de validar la FAT.
    if (access(path_archivo_journal, F_OK) == 0) {
        if (!journal_restaurar()) {
            log_error(logger, "No se pudo recuperar el Filesystem desde el Journal");
            return false;
        }
        if (stat(path_archivo_filesystem, &st) != 0) return false;
    }

    // Si no existe contenido, formatear

    if (st.st_size == 0)
        return formatear_filesystem();

    // Validar superbloque existente

    uint8_t* superbloque = calloc(1, tam_bloque);

    if (superbloque == NULL)
        return false;

    bool leido = leer_bloque(0, superbloque);

    uint32_t tam_guardado = 0;
    uint32_t bloques_guardados = 0;
    uint32_t directorio_guardado = 0;

    if (leido) {
        memcpy(&tam_guardado, superbloque + 11, sizeof(uint32_t));
        memcpy(&bloques_guardados, superbloque + 15, sizeof(uint32_t));
        memcpy(&directorio_guardado, superbloque + 19, sizeof(uint32_t));
    }

    bool valido =
        leido &&
        memcmp(superbloque, "FAT32_TRAIN", 11) == 0 &&
        tam_guardado == tam_bloque &&
        bloques_guardados == cant_bloques &&
        directorio_guardado == bloques_directorio &&
        (uint64_t)st.st_size == (uint64_t)cant_bloques * tam_bloque;

    free(superbloque);

    if (!valido) {
        log_error(logger,
            "El volumen existente no coincide con la configuracion actual");
        return false;
    }

    if (!cargar_fat()) return false;

    log_info(logger, "Filesystem existente cargado correctamente");

    return true;
}

void finalizar_filesystem(void) {
    if (archivo_filesystem != NULL)
        fclose(archivo_filesystem);

    archivo_filesystem = NULL;

    free(tabla_fat);
    tabla_fat = NULL;

    free(path_archivo_filesystem);
    path_archivo_filesystem = NULL;
    free(path_archivo_journal);
    path_archivo_journal = NULL;
}

// COMANDO INFO

void comando_info(void) {
    pthread_mutex_lock(&mutex_filesystem);

    uint8_t* bloque = malloc(tam_bloque);

    if (bloque != NULL && leer_bloque(0, bloque)) {
        uint32_t tam, cant, dir;

        memcpy(&tam, bloque + 11, sizeof(uint32_t));
        memcpy(&cant, bloque + 15, sizeof(uint32_t));
        memcpy(&dir, bloque + 19, sizeof(uint32_t));

        printf("Superbloque FAT32_TRAIN\n");
        printf("Tamaño de bloque: %u bytes\n", tam);
        printf("Cantidad de bloques: %u\n", cant);
        printf("Bloques de directorio: %u\n", dir);
        printf("Bloques FAT: %u\n", bloques_fat);
        printf("Primer bloque de datos: %u\n", primer_bloque_datos);
        printf("Bloques de datos libres: %u\n", contar_bloques_libres());
    }

    free(bloque);

    pthread_mutex_unlock(&mutex_filesystem);
}

// COMANDO LS

void comando_ls(void) {
    pthread_mutex_lock(&mutex_filesystem);

    printf("%-24s %-12s %-16s\n",
        "Checkpoint", "Tamaño", "Bloque inicial");

    t_entrada_directorio entrada;

    for (uint32_t i = 0; i < cantidad_entradas_directorio; i++) {
        if (leer_entrada_directorio(i, &entrada) && entrada.estado == 1) {
            printf("%-24s %-12u %-16u\n",
                entrada.nombre,
                entrada.tamanio,
                entrada.bloque_inicial);
        }
    }

    pthread_mutex_unlock(&mutex_filesystem);
}

// COMANDO CAT

void comando_cat(char* nombre, uint32_t cantidad_bytes) {
    pthread_mutex_lock(&mutex_filesystem);

    int indice = buscar_entrada(nombre);

    if (indice < 0) {
        printf("Error: el Checkpoint %s no existe\n", nombre);
        pthread_mutex_unlock(&mutex_filesystem);
        return;
    }

    t_entrada_directorio entrada;

    if (!leer_entrada_directorio((uint32_t)indice, &entrada)) {
        pthread_mutex_unlock(&mutex_filesystem);
        return;
    }

    uint32_t a_leer = cantidad_bytes < entrada.tamanio
        ? cantidad_bytes
        : entrada.tamanio;

    uint8_t* contenido = malloc(a_leer == 0 ? 1 : a_leer);

    if (contenido == NULL) {
        pthread_mutex_unlock(&mutex_filesystem);
        return;
    }

    uint32_t restante = a_leer;
    uint32_t posicion = 0;
    uint32_t actual = entrada.bloque_inicial;

    uint8_t* bloque = malloc(tam_bloque);

    if (bloque == NULL) {
        free(contenido);
        pthread_mutex_unlock(&mutex_filesystem);
        return;
    }

    while (restante > 0 &&
           actual >= primer_bloque_datos &&
           actual < cant_bloques) {

        if (!leer_bloque(actual, bloque))
            break;

        uint32_t copiar = restante < tam_bloque
            ? restante
            : tam_bloque;

        memcpy(contenido + posicion, bloque, copiar);

        posicion += copiar;
        restante -= copiar;

        log_info(logger,
            "## Acceso Bloque - Checkpoint: %s - Bloque: %u",
            nombre, actual);

        log_acceso_fat(actual);

        uint32_t siguiente = tabla_fat[actual] & 0x0FFFFFFF;

        if (siguiente == FAT_FIN)
            break;

        actual = siguiente;
    }

    printf("%s: ", nombre);

    for (uint32_t i = 0; i < posicion; i++)
        printf("%02X", contenido[i]);

    printf("\n");

    free(bloque);
    free(contenido);

    pthread_mutex_unlock(&mutex_filesystem);
}

// GUARDAR CHECKPOINT

bool guardar_checkpoint_local(char* nombre, const void* contenido, uint32_t tamanio) {
    if (nombre == NULL ||
        strlen(nombre) == 0 ||
        strlen(nombre) >= TAM_NOMBRE_CHECKPOINT ||
        (tamanio > 0 && contenido == NULL))
        return false;

    pthread_mutex_lock(&mutex_filesystem);

    int indice = buscar_entrada(nombre);

    bool es_nuevo = indice < 0;

    if (es_nuevo)
        indice = buscar_entrada_libre();

    if (indice < 0) {
        log_error(logger,
            "## ERROR - Directorio lleno al intentar guardar: %s",
            nombre);

        pthread_mutex_unlock(&mutex_filesystem);
        return false;
    }

    t_entrada_directorio anterior = {0};

    if (!es_nuevo)
        leer_entrada_directorio((uint32_t)indice, &anterior);

    uint32_t bloques_necesarios =
        (tamanio + tam_bloque - 1) / tam_bloque;

    uint32_t bloques_anteriores = es_nuevo
        ? 0
        : contar_bloques_cadena(anterior.bloque_inicial);

    if (contar_bloques_libres() + bloques_anteriores < bloques_necesarios) {
        log_error(logger,
            "## ERROR - Falta de espacio en FAT al intentar guardar: %s",
            nombre);

        pthread_mutex_unlock(&mutex_filesystem);
        return false;
    }

    uint32_t* bloques = NULL;

    if (bloques_necesarios > 0) {
        bloques = malloc(bloques_necesarios * sizeof(uint32_t));

        if (bloques == NULL) {
            pthread_mutex_unlock(&mutex_filesystem);
            return false;
        }
    }

    if (!journal_iniciar()) {
        free(bloques);
        pthread_mutex_unlock(&mutex_filesystem);
        log_error(logger, "No se pudo crear Journal antes de guardar");
        return false;
    }

    if (!es_nuevo)
        liberar_cadena(anterior.bloque_inicial);

    if (bloques_necesarios > 0) {
        uint32_t encontrados = 0;

        for (uint32_t i = primer_bloque_datos;
             i < cant_bloques && encontrados < bloques_necesarios;
             i++) {

            if ((tabla_fat[i] & 0x0FFFFFFF) == FAT_LIBRE)
                bloques[encontrados++] = i;
        }

        for (uint32_t i = 0; i < bloques_necesarios; i++) {
            tabla_fat[bloques[i]] =
                (i + 1 == bloques_necesarios)
                    ? FAT_FIN
                    : bloques[i + 1];

            log_acceso_fat(bloques[i]);
        }
    }

    const uint8_t* bytes = contenido;

    uint8_t* bloque = calloc(1, tam_bloque);

    uint32_t posicion = 0;

    bool correcto = bloque != NULL;

    for (uint32_t i = 0; correcto && i < bloques_necesarios; i++) {
        memset(bloque, 0, tam_bloque);

        uint32_t copiar = tamanio - posicion < tam_bloque
            ? tamanio - posicion
            : tam_bloque;

        memcpy(bloque, bytes + posicion, copiar);

        correcto = escribir_bloque(bloques[i], bloque);

        log_info(logger,
            "## Acceso Bloque - Checkpoint: %s - Bloque: %u",
            nombre, bloques[i]);

        posicion += copiar;
    }

    if (correcto) {
        correcto = persistir_fat();

        t_entrada_directorio nueva = {0};

        nueva.estado = 1;

        strncpy(nueva.nombre, nombre, TAM_NOMBRE_CHECKPOINT - 1);

        nueva.tamanio = tamanio;

        nueva.bloque_inicial = bloques_necesarios > 0
            ? bloques[0]
            : 0;

        if (correcto)
            correcto = escribir_entrada_directorio((uint32_t)indice, &nueva);
    }

    free(bloque);
    free(bloques);

    fflush(archivo_filesystem);

    if (correcto)
        correcto = journal_confirmar();

    if (!correcto) {
        if (!journal_cancelar())
            log_error(logger, "## JOURNAL - Error al deshacer guardado de %s", nombre);
    }

    if (correcto) {
        log_info(logger,
            "## Guardado Checkpoint: %s - Tamaño: %u completada",
            nombre, tamanio);
    }

    pthread_mutex_unlock(&mutex_filesystem);

    return correcto;
}


bool leer_checkpoint_local(char* nombre, void** contenido, uint32_t* tamanio) {
    if (nombre == NULL || contenido == NULL || tamanio == NULL) return false;
    *contenido = NULL;
    *tamanio = 0;
    pthread_mutex_lock(&mutex_filesystem);

    int indice = buscar_entrada(nombre);
    t_entrada_directorio entrada;
    bool correcto = indice >= 0 && leer_entrada_directorio((uint32_t)indice, &entrada);
    uint8_t* datos = NULL;
    uint8_t* bloque = NULL;

    if (correcto) {
        datos = malloc(entrada.tamanio ? entrada.tamanio : 1);
        bloque = malloc(tam_bloque);
        correcto = datos != NULL && bloque != NULL;
    }

    uint32_t restante = correcto ? entrada.tamanio : 0;
    uint32_t posicion = 0;
    uint32_t actual = correcto ? entrada.bloque_inicial : 0;
    uint32_t recorridos = 0;

    while (correcto && restante > 0) {
        if (actual < primer_bloque_datos || actual >= cant_bloques ||
            recorridos++ >= cant_bloques || !leer_bloque(actual, bloque)) {
            correcto = false;
            break;
        }
        uint32_t copiar = restante < tam_bloque ? restante : tam_bloque;
        memcpy(datos + posicion, bloque, copiar);
        posicion += copiar;
        restante -= copiar;
        uint32_t siguiente = tabla_fat[actual] & 0x0FFFFFFF;
        if (restante > 0) {
            if (siguiente == FAT_FIN) correcto = false;
            else actual = siguiente;
        } else if (siguiente != FAT_FIN) correcto = false;
    }

    free(bloque);
    if (correcto) {
        *contenido = datos;
        *tamanio = entrada.tamanio;
    } else {
        free(datos);
    }
    pthread_mutex_unlock(&mutex_filesystem);
    return correcto;
}

// ELIMINAR CHECKPOINT

bool eliminar_checkpoint_local(char* nombre) {
    pthread_mutex_lock(&mutex_filesystem);

    int indice = buscar_entrada(nombre);

    if (indice < 0) {
        printf("Error: el Checkpoint %s no existe\n", nombre);
        pthread_mutex_unlock(&mutex_filesystem);
        return false;
    }

    t_entrada_directorio entrada;

    leer_entrada_directorio((uint32_t)indice, &entrada);

    if (!journal_iniciar()) {
        pthread_mutex_unlock(&mutex_filesystem);
        log_error(logger, "No se pudo crear Journal antes de eliminar");
        return false;
    }

    liberar_cadena(entrada.bloque_inicial);

    bool correcto = persistir_fat();

    t_entrada_directorio libre = {0};

    if (correcto)
        correcto = escribir_entrada_directorio((uint32_t)indice, &libre);

    if (correcto)
        correcto = journal_confirmar();

    if (!correcto) {
        if (!journal_cancelar())
            log_error(logger, "## JOURNAL - Error al deshacer eliminacion de %s", nombre);
    }

    if (correcto) {
        log_info(logger,
            "## Eliminacion Checkpoint: %s - Tamaño: %u completada",
            nombre, entrada.tamanio);
    }

    pthread_mutex_unlock(&mutex_filesystem);

    return correcto;
}

// CONSOLA LOCAL

void* atender_consola_storage(void* unused) {
    (void)unused;

    char* linea = NULL;
    size_t capacidad = 0;

    while (getline(&linea, &capacidad, stdin) != -1) {
        string_trim(&linea);

        if (string_is_empty(linea))
            continue;

        char** partes = string_split(linea, " ");

        if (partes[0] == NULL) {
            string_array_destroy(partes);
            continue;
        }

        if (string_equals_ignore_case(partes[0], "INFO")) {
            comando_info();

        } else if (string_equals_ignore_case(partes[0], "LS")) {
            comando_ls();

        } else if (string_equals_ignore_case(partes[0], "CAT") &&
                   partes[1] != NULL &&
                   partes[2] != NULL) {

            comando_cat(partes[1], (uint32_t)strtoul(partes[2], NULL, 10));

        } else if (string_equals_ignore_case(partes[0], "WRITE") &&
                   partes[1] != NULL &&
                   partes[2] != NULL) {

            size_t largo = strlen(partes[2]);

            if (largo % 2 != 0 || largo / 2 > 20) {
                printf("Error: WRITE acepta hasta 20 bytes hexadecimales\n");

            } else {
                uint8_t contenido[20];

                bool valido = true;

                for (size_t i = 0; i < largo / 2; i++) {
                    char byte[3] = {
                        partes[2][i * 2],
                        partes[2][i * 2 + 1],
                        '\0'
                    };

                    char* fin;

                    unsigned long valor = strtoul(byte, &fin, 16);

                    if (*fin != '\0' || valor > 255)
                        valido = false;

                    contenido[i] = (uint8_t)valor;
                }

                if (valido) {
                    guardar_checkpoint_local(
                        partes[1],
                        contenido,
                        (uint32_t)(largo / 2)
                    );
                } else {
                    printf("Error: contenido hexadecimal invalido\n");
                }
            }

        } else if (string_equals_ignore_case(partes[0], "RM") &&
                   partes[1] != NULL) {

            eliminar_checkpoint_local(partes[1]);

        } else {
            printf("Comando invalido. Use INFO, LS, CAT, WRITE o RM\n");
        }

        string_array_destroy(partes);
    }

    free(linea);

    return NULL;
}