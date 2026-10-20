#include "placa_reemplazo.h"
#include "placa_tabla_paginas.h"

static uint32_t indice_clock;

t_pagina_placa* elegir_victima_reemplazo(void) {
    t_pagina_placa* victima = NULL;
    const char* algoritmo = config_get_string_value(config, "ALGORITMO_REEMPLAZO");

    for (uint32_t recorrido = 0; recorrido < cantidad_marcos_placa; recorrido++) {
        uint32_t indice = (indice_clock + recorrido) % cantidad_marcos_placa;
        t_marco_placa* marco = &marcos_placa[indice];
        if (!marco->ocupado) continue;

        t_job_placa* job = buscar_job_tabla_paginas(marco->jid);
        t_pagina_placa* pagina = buscar_pagina_tabla_paginas(job, marco->pagina);
        if (pagina == NULL || pagina->lockeada) continue;

        if (string_equals_ignore_case(algoritmo, "LRU")) {
            if (victima == NULL || pagina->ultimo_acceso < victima->ultimo_acceso)
                victima = pagina;
            continue;
        }

        if (!pagina->modificada) {
            indice_clock = (indice + 1) % cantidad_marcos_placa;
            return pagina;
        }
        if (victima == NULL) victima = pagina;
    }
    if (victima != NULL) avanzar_reloj_reemplazo();
    return victima;
}

void avanzar_reloj_reemplazo(void) {
    if (cantidad_marcos_placa > 0)
        indice_clock = (indice_clock + 1) % cantidad_marcos_placa;
}
