#ifndef CORE_MMU_H_
#define CORE_MMU_H_

#include <stdint.h>
#include <stdbool.h>
#include <commons/collections/list.h>

typedef struct {
    uint32_t direccion_fisica;
    uint32_t tamanio;
} t_segmento_fisico;

typedef enum {
    MMU_OK,
    MMU_PAGE_FAULT,
    MMU_ERROR          // la Placa respondió mal o se cortó la conexión
} t_resultado_mmu;

extern uint32_t tam_pagina;

// Traduce [dir_logica, dir_logica + tamanio) a un segmento físico por página.
// Las páginas que obtiene quedan lockeadas en la Placa.
t_resultado_mmu mmu_traducir(int jid, uint32_t dir_logica, uint32_t tamanio, t_list* segmentos, uint32_t* pagina_fault);

// Devuelven false si alguna lectura/escritura en la Placa falló
bool mmu_leer(int jid, t_list* segmentos, void* destino);
bool mmu_escribir(int jid, t_list* segmentos, void* origen);

void mmu_liberar_paginas(int jid);
void mmu_ceder_paginas_al_planificador(void);
void mmu_destruir_segmentos(t_list* segmentos);

#endif
