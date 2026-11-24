#ifndef STORAGE_FS_H_
#define STORAGE_FS_H_

#include "storage_global.h"
#include <stdbool.h>
#include <stdint.h>
#include <pthread.h>
#include <utils/estructuras.h>

#define FAT_LIBRE      0x00000000
#define FAT_FIN        0x0FFFFFFF
#define FAT_RESERVADO  0x0FFFFFFE
#define FAT_MASCARA    0x0FFFFFFF   // de los 32 bits solo los 28 menos significativos son el número de bloque

#define FIRMA_FS               "FAT32_TRAIN"
#define TAM_FIRMA              11
#define TAM_NOMBRE_CHECKPOINT  23   // incluye el '\0': nombres de hasta 22 caracteres
#define TAM_ENTRADA_DIRECTORIO 32   // 1 estado + 23 nombre + 4 tamaño + 4 primer bloque

typedef struct {
    uint8_t  estado;                        // 0 libre, 1 ocupada
    char     nombre[TAM_NOMBRE_CHECKPOINT];
    uint32_t tamanio;
    uint32_t bloque_inicial;
} t_entrada_directorio;

/* Geometría del volumen (se calcula al iniciar y no cambia) */
extern uint32_t cant_bloques;
extern uint32_t tam_bloque;
extern uint32_t bloques_fat;
extern uint32_t bloques_directorio;
extern uint32_t primer_bloque_datos;
extern uint32_t cantidad_entradas_directorio;

/* Copia en memoria de la FAT: se lee del volumen al iniciar y se escribe al aplicar cada asiento */
extern uint32_t* tabla_fat;

/* Serializa todas las operaciones sobre el volumen y el journal */
extern pthread_mutex_t mutex_filesystem;

bool inicializar_filesystem(void);
void finalizar_filesystem(void);

/* Operaciones (Planificador y consola). Toman el mutex y loguean lo obligatorio. */
t_resultado_storage guardar_checkpoint(const char* nombre, const void* contenido, uint32_t tamanio);
t_resultado_storage cargar_checkpoint(const char* nombre, void** contenido, uint32_t* tamanio);
t_resultado_storage eliminar_checkpoint(const char* nombre);

/* Consola */
void comando_info(void);
void comando_ls(void);

/* Acceso de bajo nivel al volumen, usado al aplicar asientos (sin mutex: lo tiene quien llama) */
bool fs_leer_bloque(uint32_t nro_bloque, void* destino);
bool fs_escribir_bloque(uint32_t nro_bloque, const void* origen);
bool fs_escribir_entrada_directorio(uint32_t indice, const t_entrada_directorio* entrada);
bool fs_persistir_entradas_fat(const uint32_t* entradas, uint32_t cantidad);
bool fs_sincronizar(void);
void fs_log_acceso_fat(uint32_t entrada);

#endif /* STORAGE_FS_H_ */
