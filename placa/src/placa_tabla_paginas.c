#include "placa_tabla_paginas.h"
#include <commons/string.h>

t_job_placa* buscar_job_tabla_paginas(int32_t jid) {
    char* clave = string_itoa(jid);
    t_job_placa* job = dictionary_get(jobs_placa, clave);
    free(clave);
    return job;
}

t_pagina_placa* buscar_pagina_tabla_paginas(t_job_placa* job, uint32_t pagina) {
    if (job == NULL) return NULL;
    for (int i = 0; i < list_size(job->paginas); i++) {
        t_pagina_placa* entrada = list_get(job->paginas, i);
        if (entrada->pagina == pagina) return entrada;
    }
    return NULL;
}

uint32_t paginas_necesarias(uint32_t tamanio, uint32_t tamanio_pagina) {
    if (tamanio == 0 || tamanio_pagina == 0) return 0;
    return ((tamanio - 1) / tamanio_pagina) + 1;
}
