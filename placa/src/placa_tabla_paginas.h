#ifndef PLACA_TABLA_PAGINAS_H_
#define PLACA_TABLA_PAGINAS_H_

#include "placa_global.h"

t_job_placa* buscar_job_tabla_paginas(int32_t jid);
t_pagina_placa* buscar_pagina_tabla_paginas(t_job_placa* job, uint32_t pagina);
uint32_t paginas_necesarias(uint32_t tamanio, uint32_t tamanio_pagina);

#endif
