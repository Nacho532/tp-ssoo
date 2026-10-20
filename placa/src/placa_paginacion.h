#ifndef PLACA_PAGINACION_H_
#define PLACA_PAGINACION_H_

#include "placa_global.h"

bool inicializar_offload_placa(void);
void finalizar_offload_placa(void);
bool leer_pagina_offload(uint32_t pagina_offload, void* destino);
bool escribir_pagina_offload(uint32_t pagina_offload, const void* origen);

t_job_placa* buscar_job_tabla_paginas(int32_t jid);
t_pagina_placa* buscar_pagina_tabla_paginas(t_job_placa* job, uint32_t pagina);
uint32_t paginas_necesarias(uint32_t tamanio, uint32_t tamanio_pagina);

t_pagina_placa* elegir_victima_reemplazo(void);
void avanzar_reloj_reemplazo(void);

#endif
