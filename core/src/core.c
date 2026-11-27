#include "core.h"

// Última interrupción recibida: se identifica por JID + número de ráfaga, para que una
// interrupción atrasada de una ráfaga anterior del mismo Job no desaloje a la actual.
pthread_mutex_t mutex_interrupciones = PTHREAD_MUTEX_INITIALIZER;
int jid_interrumpido = -1;
uint32_t rafaga_interrumpida = 0;

static t_resultado_execute resultado_continuar(void) {
    t_resultado_execute r = { .sigue_ejecutando = true, .modifico_pc = false, .cede_paginas = false,
                              .motivo = SIN_MOTIVO, .datos_extra = NULL };
    return r;
}
 
static t_resultado_execute resultado_devolver(t_motivo_devolucion motivo, t_buffer* datos_extra) {
    t_resultado_execute r = resultado_continuar();
    r.sigue_ejecutando = false;
    r.motivo = motivo;
    r.datos_extra = datos_extra;
    return r;
}
 
static t_resultado_execute resultado_page_fault(uint32_t pagina) {
    return resultado_devolver(PAGE_FAULT, armar_page_fault(pagina));
}

static t_resultado_execute resultado_fin(t_motivo_fin motivo) {
    return resultado_devolver(FIN_JOB, armar_fin_job(motivo));
}

// Page Fault y error de la Placa devuelven el Job; MMU_OK sigue
static t_resultado_execute resultado_mmu(t_resultado_mmu r, uint32_t pagina_fault) {
    if (r == MMU_PAGE_FAULT) return resultado_page_fault(pagina_fault);
    return resultado_fin(FIN_POR_ERROR_MEMORIA);
}



int main(int argc, char* argv[]) {    
    if (argc < 3) {
        printf("PARAMETROS INSUFICIENTES\n");
        return EXIT_FAILURE;
    }
    char* path_config = argv[1];
    char* identificador = argv[2];

    iniciar_logger_config(path_config, identificador);
    log_info(logger, "Iniciando Core con ID: %s", identificador);


    socket_planificador = conectar_con_planificador();
    if (socket_planificador == -1) {
        log_error(logger, "No se pudo conectar al Planificador. Abortando...");
        finalizar_core();
        return EXIT_FAILURE;
    }

    int socket_interrupcion = conectar_con_planificador_interrupciones();
    if (socket_interrupcion == -1) {
        log_error(logger, "No se pudo abrir el canal de interrupciones");
        liberar_conexion(socket_planificador);
        finalizar_core();
        return EXIT_FAILURE;
    }

    socket_placa = conectar_con_placa();
    if (socket_placa == -1) {
        log_error(logger, "No se pudo conectar a la Placa. Abortando...");
        liberar_conexion(socket_planificador);
        liberar_conexion(socket_interrupcion);
        finalizar_core();
        return EXIT_FAILURE;
    }

    tam_pagina = placa_pedir_tam_pagina(socket_placa);
    if (tam_pagina == 0) {
        log_error(logger, "No se pudo obtener el tamaño de página de la Placa. Abortando...");
        liberar_conexion(socket_planificador);
        liberar_conexion(socket_interrupcion);
        liberar_conexion(socket_placa);
        finalizar_core();
        return EXIT_FAILURE;
    }

    if (!instalar_manejador_cierre() ||
        !registrar_socket_controlado(socket_planificador) ||
        !registrar_socket_controlado(socket_interrupcion) ||
        !registrar_socket_controlado(socket_placa)) {
        log_error(logger, "No se pudo preparar el apagado controlado del Core");
        liberar_conexion(socket_planificador);
        liberar_conexion(socket_interrupcion);
        liberar_conexion(socket_placa);
        finalizar_core();
        return EXIT_FAILURE;
    }

    if (!crear_hilo_controlado(escuchar_interrupciones, &socket_interrupcion)) {
        log_error(logger, "No se pudo iniciar el hilo de interrupciones");
        interrumpir_sockets_controlados();
        liberar_conexion(socket_planificador);
        liberar_conexion(socket_interrupcion);
        liberar_conexion(socket_placa);
        finalizar_core();
        return EXIT_FAILURE;
    }

    bool placa_caida = false;

    while (!placa_caida && !cierre_solicitado()) {
        t_paquete* paquete_planificador = recibir_paquete(socket_planificador);
        if (paquete_planificador == NULL) {
            if (cierre_solicitado())
                log_info(logger, "Cierre solicitado mientras Core esperaba un dispatch");
            else
                log_error(logger, "El Planificador se desconecto. Finalizando Core");
            break;
        }
        if (paquete_planificador->codigo_operacion != DISPATCH) {
            log_error(logger, "Operación inesperada del Planificador: %d", paquete_planificador->codigo_operacion);
            destruir_paquete(paquete_planificador);
            break;
        }

        // DISPATCH [jid, registros (14 x uint32), nro_rafaga]
        int jid_actual = buffer_read_int32(paquete_planificador->buffer);
        t_registros* registros = desempaquetar_registros(paquete_planificador->buffer);
        uint32_t rafaga_actual = (uint32_t) buffer_read_int32(paquete_planificador->buffer);
        destruir_paquete(paquete_planificador);

        log_info(logger, "## JID: %d - Comienza ejecución", jid_actual);

        t_resultado_execute resultado = resultado_continuar();
        bool en_ejecucion = true;


        while (en_ejecucion && !cierre_solicitado()) {
            //FETCH
            char* instruccion_txt = fetch(socket_placa, jid_actual, registros->PC);
            if (instruccion_txt == NULL) {
                placa_caida = true;
                break;
            }
            string_trim_right(&instruccion_txt);
            
            //DECODE
            t_instruccion instruccion = decode(instruccion_txt);
            free(instruccion_txt);
            
            //EXECUTE
            resultado = execute(&instruccion, registros, jid_actual);
            liberar_instruccion(&instruccion);  
    
            if (resultado.cede_paginas)
                mmu_ceder_paginas_al_planificador();
            else
                mmu_liberar_paginas(jid_actual);
            if (!resultado.modifico_pc && resultado.motivo != PAGE_FAULT)
                registros->PC++;

            en_ejecucion = resultado.sigue_ejecutando;

            // CHECK INTERRUPT
            if (en_ejecucion && hay_interrupcion(jid_actual, rafaga_actual)) {
                resultado.motivo = INTERRUPCION;
                en_ejecucion = false;
            }
        }
        
        if (placa_caida) {
            if (!cierre_solicitado())
                log_error(logger, "Se perdió la conexión con la Placa. Finalizando Core");
            free(registros);
            break;
        }
            
        if (!cierre_solicitado())
            enviar_devolucion_contexto(socket_planificador, jid_actual, registros,
                                       resultado.motivo, resultado.datos_extra);
        free(registros);
    }

    if (cierre_solicitado())
        log_info(logger, "Iniciando apagado ordenado del Core");
    interrumpir_sockets_controlados();
    esperar_hilos_controlados();
    liberar_conexion(socket_planificador);
    liberar_conexion(socket_interrupcion);
    liberar_conexion(socket_placa);
    finalizar_core();
    finalizar_control_hilos();
    return EXIT_SUCCESS;

}


/* =============================== DECODE ============================================================================================= */
t_instruccion decode(char* instruccion_cruda) {
    t_instruccion instruccion;
    instruccion.parametro1 = NULL;
    instruccion.parametro2 = NULL;
    instruccion.parametro3 = NULL;
    instruccion.parametro4 = NULL;
    instruccion.operacion = OP_DESCONOCIDA;

    char** partes = string_split(instruccion_cruda, " ");
     if (partes[0] == NULL) {
        string_array_destroy(partes);
        return instruccion;
    }
    if (strcmp(partes[0], "NOOP") == 0) {
        instruccion.operacion = OP_NOOP;
    } else if (strcmp(partes[0], "SET") == 0) {
        instruccion.operacion = OP_SET;
        instruccion.parametro1 = strdup(partes[1]);
        instruccion.parametro2 = strdup(partes[2]);
    } else if (strcmp(partes[0], "SUM") == 0) {
        instruccion.operacion = OP_SUM;
        instruccion.parametro1 = strdup(partes[1]);
        instruccion.parametro2 = strdup(partes[2]);
    } else if (strcmp(partes[0], "SUB") == 0) {
        instruccion.operacion = OP_SUB;
        instruccion.parametro1 = strdup(partes[1]);
        instruccion.parametro2 = strdup(partes[2]);
    } else if (strcmp(partes[0], "JNZ") == 0) {
        instruccion.operacion = OP_JNZ;
        instruccion.parametro1 = strdup(partes[1]);
        instruccion.parametro2 = strdup(partes[2]);
    } else if (strcmp(partes[0], "FORWARD") == 0) {          
        instruccion.operacion = OP_FORWARD;
        instruccion.parametro1 = strdup(partes[1]);
        instruccion.parametro2 = strdup(partes[2]);
        instruccion.parametro3 = strdup(partes[3]);
        instruccion.parametro4 = strdup(partes[4]);
    } else if (strcmp(partes[0], "BACKWARD") == 0) {         
        instruccion.operacion = OP_BACKWARD;
        instruccion.parametro1 = strdup(partes[1]);
        instruccion.parametro2 = strdup(partes[2]);
        instruccion.parametro3 = strdup(partes[3]);
        instruccion.parametro4 = strdup(partes[4]);
    } else if (strcmp(partes[0], "UPDATE") == 0) {           
        instruccion.operacion = OP_UPDATE;
        instruccion.parametro1 = strdup(partes[1]);
        instruccion.parametro2 = strdup(partes[2]);
        instruccion.parametro3 = strdup(partes[3]);
    } else if (strcmp(partes[0], "INIT_JOB") == 0) {         
        instruccion.operacion = OP_INIT_JOB;
        instruccion.parametro1 = strdup(partes[1]);
    } else if (strcmp(partes[0], "ALLOC") == 0) {            
        instruccion.operacion = OP_ALLOC;
        instruccion.parametro1 = strdup(partes[1]);
        instruccion.parametro2 = strdup(partes[2]);
    } else if (strcmp(partes[0], "FREE") == 0) {             
        instruccion.operacion = OP_FREE;
        instruccion.parametro1 = strdup(partes[1]);
    } else if (strcmp(partes[0], "LOAD_BATCH") == 0) {       
        instruccion.operacion = OP_LOAD_BATCH;
        instruccion.parametro1 = strdup(partes[1]);
        instruccion.parametro2 = strdup(partes[2]);
        instruccion.parametro3 = strdup(partes[3]);
    } else if (strcmp(partes[0], "LABEL") == 0) {            
        instruccion.operacion = OP_LABEL;
        instruccion.parametro1 = strdup(partes[1]);
        instruccion.parametro2 = strdup(partes[2]);
    } else if (strcmp(partes[0], "REPORT") == 0) {           
        instruccion.operacion = OP_REPORT;
        instruccion.parametro1 = strdup(partes[1]);
        instruccion.parametro2 = strdup(partes[2]);
    } else if (strcmp(partes[0], "SAVE_CHECKPOINT") == 0) {  
        instruccion.operacion = OP_SAVE_CHECKPOINT;
        instruccion.parametro1 = strdup(partes[1]);
        instruccion.parametro2 = strdup(partes[2]);
        instruccion.parametro3 = strdup(partes[3]);
    } else if (strcmp(partes[0], "LOAD_CHECKPOINT") == 0) {  
        instruccion.operacion = OP_LOAD_CHECKPOINT;
        instruccion.parametro1 = strdup(partes[1]);
        instruccion.parametro2 = strdup(partes[2]);
        instruccion.parametro3 = strdup(partes[3]);
    } else if (strcmp(partes[0], "DELETE_CHECKPOINT") == 0) {
        instruccion.operacion = OP_DELETE_CHECKPOINT;
        instruccion.parametro1 = strdup(partes[1]);
    } else if (strcmp(partes[0], "EXIT") == 0) {
        instruccion.operacion = OP_EXIT;
    }
    

    string_array_destroy(partes);
    return instruccion;
}
static const char* nombre_instruccion(t_codigo_instruccion codigo) {
    switch (codigo) {
        case OP_NOOP:              return "NOOP";
        case OP_SET:               return "SET";
        case OP_SUM:               return "SUM";
        case OP_SUB:               return "SUB";
        case OP_JNZ:               return "JNZ";
        case OP_FORWARD:           return "FORWARD";
        case OP_BACKWARD:          return "BACKWARD";
        case OP_UPDATE:            return "UPDATE";
        case OP_INIT_JOB:          return "INIT_JOB";
        case OP_ALLOC:             return "ALLOC";
        case OP_FREE:              return "FREE";
        case OP_LOAD_BATCH:        return "LOAD_BATCH";
        case OP_LABEL:             return "LABEL";
        case OP_REPORT:            return "REPORT";
        case OP_SAVE_CHECKPOINT:   return "SAVE_CHECKPOINT";
        case OP_LOAD_CHECKPOINT:   return "LOAD_CHECKPOINT";
        case OP_DELETE_CHECKPOINT: return "DELETE_CHECKPOINT";
        case OP_EXIT:              return "EXIT";
        default:                   return "DESCONOCIDA";
    }
}
// Traduce los 3 operandos antes de tocar memoria o registros
static t_resultado_mmu traducir_operandos(int jid, t_registros* registros, t_instruccion* instruccion,
                                          t_list* segmentos[3], uint32_t* pagina_fault) {
    char* parametros[3] = { instruccion->parametro1, instruccion->parametro2, instruccion->parametro3 };
    for (int i = 0; i < 3; i++) {
        uint32_t dir_logica = get_registro(registros, parametros[i]);
        t_resultado_mmu r = mmu_traducir(jid, dir_logica, sizeof(uint32_t), segmentos[i], pagina_fault);
        if (r != MMU_OK) return r;
    }
    return MMU_OK;
}
static void destruir_operandos(t_list* segmentos[3]) {
    for (int i = 0; i < 3; i++)
        mmu_destruir_segmentos(segmentos[i]);
}

/* =============================== Instrucciones de entrenamiento ====================================================================== */
// FORWARD:  acum = acum + E1*E2 ; E3 = acum
// BACKWARD: acum = acum - E1*E2 ; E3 = acum

static t_resultado_execute ejecutar_forward_backward(t_instruccion* instruccion, t_registros* registros, int jid) {
    t_list* segmentos[3] = { list_create(), list_create(), list_create() };
    uint32_t pagina_fault;

    t_resultado_mmu r = traducir_operandos(jid, registros, instruccion, segmentos, &pagina_fault);
    if (r != MMU_OK) {
        destruir_operandos(segmentos);
        return resultado_mmu(r, pagina_fault);
    }

    if (!mmu_leer(jid, segmentos[0], &registros->E1) ||
        !mmu_leer(jid, segmentos[1], &registros->E2)) {
        destruir_operandos(segmentos);
        return resultado_fin(FIN_POR_ERROR_MEMORIA);
    }

    uint32_t acumulador = get_registro(registros, instruccion->parametro4);
    uint32_t producto = registros->E1 * registros->E2;
    acumulador = (instruccion->operacion == OP_FORWARD) ? acumulador + producto : acumulador - producto;
    set_registro(registros, instruccion->parametro4, acumulador);

    registros->E3 = acumulador;
    bool escribio = mmu_escribir(jid, segmentos[2], &registros->E3);

    destruir_operandos(segmentos);
    return escribio ? resultado_continuar() : resultado_fin(FIN_POR_ERROR_MEMORIA);
}
// UPDATE: E2 = (E2 + E1) / 2 ; E3 = E3 - E2
static t_resultado_execute ejecutar_update(t_instruccion* instruccion, t_registros* registros, int jid) {
    t_list* segmentos[3] = { list_create(), list_create(), list_create() };
    uint32_t pagina_fault;

    t_resultado_mmu r = traducir_operandos(jid, registros, instruccion, segmentos, &pagina_fault);
    if (r != MMU_OK) {
        destruir_operandos(segmentos);
        return resultado_mmu(r, pagina_fault);
    }

    if (!mmu_leer(jid, segmentos[0], &registros->E1) ||
        !mmu_leer(jid, segmentos[1], &registros->E2) ||
        !mmu_leer(jid, segmentos[2], &registros->E3)) {
        destruir_operandos(segmentos);
        return resultado_fin(FIN_POR_ERROR_MEMORIA);
    }

    registros->E2 = (registros->E2 + registros->E1) / 2;
    registros->E3 = registros->E3 - registros->E2;

    bool escribio = mmu_escribir(jid, segmentos[1], &registros->E2) &&
                    mmu_escribir(jid, segmentos[2], &registros->E3);

    destruir_operandos(segmentos);
    return escribio ? resultado_continuar() : resultado_fin(FIN_POR_ERROR_MEMORIA);
}

/* =============================== SYSCALL ============================================================================================= */
static t_resultado_execute syscall_init_job(t_instruccion* instruccion, int jid) {
    if (!planificador_syscall_init_job(socket_planificador, jid, instruccion->parametro1))
        return resultado_fin(FIN_POR_ERROR_SYSCALL);
    return resultado_continuar();
}

static t_resultado_execute syscall_alloc(t_instruccion* instruccion, t_registros* registros, int jid) {
    uint32_t tamanio = resolver_valor(registros, instruccion->parametro2);
    uint32_t dir_logica;
    if (!planificador_syscall_alloc(socket_planificador, jid, tamanio, &dir_logica))
        return resultado_fin(FIN_POR_OUT_OF_MEMORY);
    set_registro(registros, instruccion->parametro1, dir_logica);
    return resultado_continuar();
}

static t_resultado_execute syscall_free(t_instruccion* instruccion, t_registros* registros, int jid) {
    uint32_t dir_logica = get_registro(registros, instruccion->parametro1);
    if (!planificador_syscall_free(socket_planificador, jid, dir_logica))
        return resultado_fin(FIN_POR_ERROR_SYSCALL);
    return resultado_continuar();
}
static t_resultado_execute syscall_memoria(int jid, t_registros* registros, t_syscall codigo,
                                           char* nombre, char* registro_dir, char* registro_tamanio) {
    uint32_t dir_logica = get_registro(registros, registro_dir);
    uint32_t tamanio = get_registro(registros, registro_tamanio);
    t_list* segmentos = list_create();
    uint32_t pagina_fault;
    t_resultado_execute resultado;

    t_resultado_mmu r = mmu_traducir(jid, dir_logica, tamanio, segmentos, &pagina_fault);
    if (r != MMU_OK) {
        resultado = resultado_mmu(r, pagina_fault);
    } else {
        resultado = resultado_devolver(SYSCALL_BLOQUEANTE,
                                       armar_syscall_memoria(codigo, nombre, tamanio, segmentos));
        resultado.cede_paginas = true;
    }

    mmu_destruir_segmentos(segmentos);
    return resultado;
}

static void log_ejecucion(int jid, t_instruccion* instruccion) {
    char* parametros[] = { instruccion->parametro1, instruccion->parametro2,
                           instruccion->parametro3, instruccion->parametro4 };
    char* texto = string_new();
    for (int i = 0; i < 4 && parametros[i] != NULL; i++) {
        if (i > 0) string_append(&texto, " ");
        string_append(&texto, parametros[i]);
    }
    log_info(logger, "## JID: %d - Ejecutando: %s - %s", jid, nombre_instruccion(instruccion->operacion), texto);
    free(texto);
}

/* =============================== EXECUTE ============================================================================================= */
t_resultado_execute execute(t_instruccion* instruccion, t_registros* registros, int jid) {
    t_resultado_execute resultado = resultado_continuar();
    log_ejecucion(jid, instruccion);

    switch (instruccion->operacion) {
        case OP_NOOP:
            break;

        case OP_SET: {
            uint32_t valor = resolver_valor(registros, instruccion->parametro2);
            set_registro(registros, instruccion->parametro1, valor);
            if (strcmp(instruccion->parametro1, "PC") == 0) resultado.modifico_pc = true;
            break;
        }

        case OP_SUM: {
            uint32_t a = get_registro(registros, instruccion->parametro1);
            uint32_t b = resolver_valor(registros, instruccion->parametro2);
            set_registro(registros, instruccion->parametro1, a + b);
            if (strcmp(instruccion->parametro1, "PC") == 0) resultado.modifico_pc = true;
            break;
        }

        case OP_SUB: {
            uint32_t a = get_registro(registros, instruccion->parametro1);
            uint32_t b = resolver_valor(registros, instruccion->parametro2);
            set_registro(registros, instruccion->parametro1, a - b);
            if (strcmp(instruccion->parametro1, "PC") == 0) resultado.modifico_pc = true;
            break;
        }

        case OP_JNZ: {
            if (get_registro(registros, instruccion->parametro1) != 0) {
                registros->PC = atoi(instruccion->parametro2);
                resultado.modifico_pc = true;
            }
            break;
        }
        case OP_FORWARD:
        
        case OP_BACKWARD:
            return ejecutar_forward_backward(instruccion, registros, jid);
 
        case OP_UPDATE:
            return ejecutar_update(instruccion, registros, jid);
 
        case OP_INIT_JOB:
            return syscall_init_job(instruccion, jid);
 
        case OP_ALLOC:
            return syscall_alloc(instruccion, registros, jid);
 
        case OP_FREE:
            return syscall_free(instruccion, registros, jid);
        
        case OP_LOAD_BATCH:         
            return syscall_memoria(jid, registros, SC_LOAD_BATCH, instruccion->parametro1,
                                   instruccion->parametro2, instruccion->parametro3);
 
        case OP_LABEL:              
            return syscall_memoria(jid, registros, SC_LABEL, NULL,
                                   instruccion->parametro1, instruccion->parametro2);
 
        case OP_REPORT:             
            return syscall_memoria(jid, registros, SC_REPORT, NULL,
                                   instruccion->parametro1, instruccion->parametro2);
 
        case OP_SAVE_CHECKPOINT:    
            return syscall_memoria(jid, registros, SC_SAVE_CHECKPOINT, instruccion->parametro1,
                                   instruccion->parametro2, instruccion->parametro3);
 
        case OP_LOAD_CHECKPOINT:    
            return syscall_memoria(jid, registros, SC_LOAD_CHECKPOINT, instruccion->parametro1,
                                   instruccion->parametro2, instruccion->parametro3);
 
        case OP_DELETE_CHECKPOINT:  
            return resultado_devolver(SYSCALL_BLOQUEANTE, armar_syscall_delete_checkpoint(instruccion->parametro1));
 
        case OP_EXIT:
            return resultado_fin(FIN_POR_EXIT);
 
        default:
            log_error(logger, "## JID: %d - Instrucción desconocida", jid);
            return resultado_fin(FIN_POR_INSTRUCCION_INVALIDA);
    } 
    return resultado;
}

/* =============================== Registros ============================================================================================= */
uint32_t get_registro(t_registros* r, char* nombre) {
    if (!strcmp(nombre, "PC")) return r->PC;
    if (!strcmp(nombre, "AX")) return r->AX;
    if (!strcmp(nombre, "BX")) return r->BX;
    if (!strcmp(nombre, "CX")) return r->CX;
    if (!strcmp(nombre, "DX")) return r->DX;
    if (!strcmp(nombre, "P0")) return r->P0;
    if (!strcmp(nombre, "P1")) return r->P1;
    if (!strcmp(nombre, "P2")) return r->P2;
    if (!strcmp(nombre, "P3")) return r->P3;
    if (!strcmp(nombre, "P4")) return r->P4;
    if (!strcmp(nombre, "P5")) return r->P5;
    if (!strcmp(nombre, "E1")) return r->E1;
    if (!strcmp(nombre, "E2")) return r->E2;
    if (!strcmp(nombre, "E3")) return r->E3;
    log_error(logger, "Registro desconocido: %s", nombre);
    return 0;
}

void set_registro(t_registros* r, char* nombre, uint32_t valor) {
    if      (!strcmp(nombre, "PC")) r->PC = valor;
    else if (!strcmp(nombre, "AX")) r->AX = valor;
    else if (!strcmp(nombre, "BX")) r->BX = valor;
    else if (!strcmp(nombre, "CX")) r->CX = valor;
    else if (!strcmp(nombre, "DX")) r->DX = valor;
    else if (!strcmp(nombre, "P0")) r->P0 = valor;
    else if (!strcmp(nombre, "P1")) r->P1 = valor;
    else if (!strcmp(nombre, "P2")) r->P2 = valor;
    else if (!strcmp(nombre, "P3")) r->P3 = valor;
    else if (!strcmp(nombre, "P4")) r->P4 = valor;
    else if (!strcmp(nombre, "P5")) r->P5 = valor;
    else if (!strcmp(nombre, "E1")) r->E1 = valor;
    else if (!strcmp(nombre, "E2")) r->E2 = valor;
    else if (!strcmp(nombre, "E3")) r->E3 = valor;
    else log_error(logger, "Registro desconocido: %s", nombre);
}
uint32_t resolver_valor(t_registros* registros, char* parametro) {

    if (strcmp(parametro, "PC") == 0 || strcmp(parametro, "AX") == 0 ||
        strcmp(parametro, "BX") == 0 || strcmp(parametro, "CX") == 0 ||
        strcmp(parametro, "DX") == 0 || strcmp(parametro, "P0") == 0 ||
        strcmp(parametro, "P1") == 0 || strcmp(parametro, "P2") == 0 ||
        strcmp(parametro, "P3") == 0 || strcmp(parametro, "P4") == 0 ||
        strcmp(parametro, "P5") == 0 || strcmp(parametro, "E1") == 0 ||
        strcmp(parametro, "E2") == 0 || strcmp(parametro, "E3") == 0) {
        
        return get_registro(registros, parametro);
    }
    return (uint32_t) atoi(parametro);
}

/* ============================= Interrupciones ==================================================================================================================== */

// INTERRUPT [jid, nro_rafaga]
void* escuchar_interrupciones(void* args) {
    int socket_interrupcion = *(int*)args;

    while (1) {
        t_paquete* paquete = recibir_paquete(socket_interrupcion);
        if (paquete == NULL) {
            if (!cierre_solicitado())
                log_warning(logger, "Canal de interrupciones desconectado");
            break;
        }
        if (paquete->codigo_operacion != INTERRUPT) {
            log_warning(logger, "Operación inesperada en el canal de interrupciones: %s",
                        op_code_to_string(paquete->codigo_operacion));
            destruir_paquete(paquete);
            continue;
        }

        int jid_recibido = buffer_read_int32(paquete->buffer);
        uint32_t rafaga_recibida = (uint32_t) buffer_read_int32(paquete->buffer);
        destruir_paquete(paquete);

        log_info(logger, "## Interrupción recibida");

        pthread_mutex_lock(&mutex_interrupciones);
        jid_interrumpido = jid_recibido;
        rafaga_interrumpida = rafaga_recibida;
        pthread_mutex_unlock(&mutex_interrupciones);
    }
    return NULL;
}

bool hay_interrupcion(int jid_actual, uint32_t rafaga_actual) {
    bool hay = false;
    pthread_mutex_lock(&mutex_interrupciones);
    if (jid_interrumpido == jid_actual && rafaga_interrumpida == rafaga_actual) {
        hay = true;
        jid_interrumpido = -1;
    }
    pthread_mutex_unlock(&mutex_interrupciones);
    return hay;
}

void liberar_instruccion(t_instruccion* instruccion) {
    free(instruccion->parametro1);
    free(instruccion->parametro2);
    free(instruccion->parametro3);
    free(instruccion->parametro4);
}