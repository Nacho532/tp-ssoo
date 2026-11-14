#ifndef STORAGE_FS_H_
#define STORAGE_FS_H_

#include "storage_global.h"
#include <stdbool.h>
#include <pthread.h>

#define FAT_LIBRE 0x00000000
#define FAT_FIN 0x0FFFFFFF
#define FAT_RESERVADO 0x0FFFFFFE
#define TAM_NOMBRE_CHECKPOINT 23
#define TAM_ENTRADA_DIRECTORIO 32

typedef struct {
    uint8_t estado;
    char nombre[TAM_NOMBRE_CHECKPOINT];
    uint32_t tamanio;
    uint32_t bloque_inicial;
} t_entrada_directorio;

extern FILE* archivo_filesystem;
extern uint32_t* tabla_fat;
extern uint32_t primer_bloque_datos;
extern uint32_t cantidad_entradas_directorio;
extern pthread_mutex_t mutex_filesystem;

bool inicializar_filesystem(void);
void finalizar_filesystem(void);
void comando_info(void);
void comando_ls(void);
void comando_cat(char* nombre, uint32_t cantidad_bytes);
bool guardar_checkpoint_local(char* nombre, const void* contenido, uint32_t tamanio);
bool leer_checkpoint_local(char* nombre, void** contenido, uint32_t* tamanio);
bool eliminar_checkpoint_local(char* nombre);
void* atender_consola_storage(void* unused);

#endif /* STORAGE_FS_H_ */