#ifndef STORAGE_JOURNAL_H_
#define STORAGE_JOURNAL_H_

#include "storage_fs.h"
#include <commons/collections/list.h>

/*
 * Journal de tipo redo: cada operación (Guardar / Eliminar) se describe primero en un
 * "asiento" de texto con el contenido FINAL de cada bloque, entrada de FAT y entrada de
 * directorio que modifica. Recién cuando el asiento está en disco (COMMIT) se aplica al
 * volumen, y al terminar se marca APPLIED. Como cada modificación escribe un valor final,
 * aplicar el mismo asiento dos veces deja el mismo resultado (idempotente).
 *
 * Formato (una línea por renglón):
 *   RECORD_STARTED: 7
 *   OP_DIR: Directorio 3 - Estado 1 - Tamaño 60 - Bloque Inicial 0x0000000F - Checkpoint modelo7
 *   OP_FAT: Entrada 0x0000000F -> Valor 0x00000010
 *   OP_WRITE: Bloque 0x0000000F - Contenido: 0011AABB...   (TAM_BLOQUE bytes en hexa)
 *   RECORD_COMMITED: 7
 *   RECORD_APPLIED: 7
 */

typedef enum { MOD_DIR, MOD_FAT, MOD_WRITE } t_tipo_modificacion;

typedef struct {
    t_tipo_modificacion tipo;
    uint32_t indice;                 // DIR: entrada de directorio · FAT: entrada · WRITE: bloque
    uint32_t valor;                  // FAT: valor nuevo de la entrada
    t_entrada_directorio entrada;    // DIR: contenido nuevo de la entrada
    uint8_t* contenido;              // WRITE: TAM_BLOQUE bytes
} t_modificacion;

typedef struct {
    uint32_t id;
    t_list* modificaciones;          // de t_modificacion*
} t_asiento;

/* Abre (o crea) el journal y re-aplica los asientos con COMMIT y sin APPLIED.
   Requiere el volumen abierto y la FAT cargada. */
bool journal_inicializar(const char* path_journal);
void journal_finalizar(void);

t_asiento* asiento_crear(void);
void asiento_agregar_dir(t_asiento* asiento, uint32_t indice, const t_entrada_directorio* entrada);
void asiento_agregar_fat(t_asiento* asiento, uint32_t entrada, uint32_t valor);
void asiento_agregar_write(t_asiento* asiento, uint32_t bloque, const void* contenido);
void asiento_destruir(t_asiento* asiento);

/* Escribe el asiento + COMMIT (fwrite, fflush, fsync), lo aplica y marca APPLIED.
   Requiere mutex_filesystem tomado. */
bool asiento_ejecutar(t_asiento* asiento);

#endif /* STORAGE_JOURNAL_H_ */
