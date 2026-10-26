#include "mmu.h"
#include "core_global.h"     
#include "core_to_placa.h"   
#include <stdlib.h>
 
uint32_t tam_pagina = 0;
static bool hay_paginas_lockeadas = false;
 
bool mmu_traducir(int jid, uint32_t dir_logica, uint32_t tamanio, t_list* segmentos, uint32_t* pagina_fault) {
    uint32_t actual = dir_logica;
    uint32_t restante = tamanio;
 
    while (restante > 0) {
        uint32_t nro_pagina = actual / tam_pagina;
        uint32_t desplazamiento = actual % tam_pagina;
 
        uint32_t marco;
        if (!placa_obtener_marco(socket_placa, jid, nro_pagina, &marco)) {
            log_info(logger, "## JID: %d - Page Fault - Página: %u", jid, nro_pagina);
            *pagina_fault = nro_pagina;
            return false;
        }
        hay_paginas_lockeadas = true;
        
        uint32_t bytes_en_pagina = tam_pagina - desplazamiento;
        if (bytes_en_pagina > restante)
            bytes_en_pagina = restante;
 
        t_segmento_fisico* segmento = malloc(sizeof(t_segmento_fisico));
        segmento->direccion_fisica = marco * tam_pagina + desplazamiento;
        segmento->tamanio = bytes_en_pagina;
        list_add(segmentos, segmento);
 
        actual += bytes_en_pagina;
        restante -= bytes_en_pagina;
    }
    return true;
}
 
void mmu_leer(int jid, t_list* segmentos, void* destino) {
    uint32_t offset = 0;
    for (int i = 0; i < list_size(segmentos); i++) {
        t_segmento_fisico* s = list_get(segmentos, i);
        placa_leer(socket_placa, jid, s->direccion_fisica, s->tamanio, (char*)destino + offset);
        log_info(logger, "## JID: %d - Acción: Lectura - Dirección Física: %u - Tamaño: %u",
                 jid, s->direccion_fisica, s->tamanio);
        offset += s->tamanio;
    }
}
 
void mmu_escribir(int jid, t_list* segmentos, void* origen) {
    uint32_t offset = 0;
    for (int i = 0; i < list_size(segmentos); i++) {
        t_segmento_fisico* s = list_get(segmentos, i);
        placa_escribir(socket_placa, jid, s->direccion_fisica, s->tamanio, (char*)origen + offset);
        log_info(logger, "## JID: %d - Acción: Escritura - Dirección Física: %u - Tamaño: %u",
                 jid, s->direccion_fisica, s->tamanio);
        offset += s->tamanio;
    }
}
 
void mmu_liberar_paginas(int jid) {
    if (!hay_paginas_lockeadas) return;
    placa_deslockear(socket_placa, jid);
    hay_paginas_lockeadas = false;
}
 
void mmu_ceder_paginas_al_planificador(void) {
    hay_paginas_lockeadas = false;
}
 
void mmu_destruir_segmentos(t_list* segmentos) {
    list_destroy_and_destroy_elements(segmentos, free);
}