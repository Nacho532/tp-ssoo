#include "core.h"

pthread_mutex_t mutex_interrupciones = PTHREAD_MUTEX_INITIALIZER;
int jid_interrumpido = -1;

int main(int argc, char* argv[]) {
    // 1. Validar parámetros de entrada: [Archivo Config] [Identificador]
    if (argc < 3) {
        printf("Uso: ./bin/core [Archivo Config] [Identificador]\n");
        return EXIT_FAILURE;
    }

    char* path_config = argv[1];
    char* identificador = argv[2];

    // 2. Inicializar Logger y Configuración
    iniciar_logger_config(path_config, identificador);
    log_info(logger, "Iniciando Core con ID: %s", identificador);

    // 3. Conectar a Planificador por los canales y Placa
    socket_planificador = conectar_con_planificador();
    if (socket_planificador == -1) {
        log_error(logger, "No se pudo conectar al Planificador. Abortando...");
        finalizar_core();
        return EXIT_FAILURE;
    }
    ///esto es para que manden las interrupciones aca asi las lee el hilo encargado de eso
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

    pthread_t hilo_interrupciones;
    pthread_create(&hilo_interrupciones, NULL, escuchar_interrupciones, &socket_interrupcion);
    pthread_detach(hilo_interrupciones);

    /*
    // 4. Validar Serialización / Handshake (Prueba de Checkpoint 1)
    if (!probar_comunicacion_planificador(socket_planificador)) {
        log_warning(logger, "Fallo el test de envío/recepción con Planificador");
    }

    if (!probar_comunicacion_placa(socket_placa)) {
        log_warning(logger, "Fallo el test de envío/recepción con Placa");
    }

    log_info(logger, "Checkpoint 1 completado exitosamente para Core %s. Manteniendo proceso activo...", identificador);
    */

    // Mantener el proceso vivo para que el evaluador verifique los sockets abiertos

    while (1) {
        log_info(logger, "ESPERANDO DISPATCH");
        t_paquete* paquete_planificador = recibir_paquete(socket_planificador);
        if (paquete_planificador == NULL) {
            log_error(logger, "El Planificador se desconecto. Finalizando Core");
            if (paquete_planificador != NULL)
                destruir_paquete(paquete_planificador);
            break;
        }
        if (paquete_planificador->codigo_operacion != DISPATCH) {
            log_error(logger, "Operación inesperada del Planificador: %d", paquete_planificador->codigo_operacion);
            destruir_paquete(paquete_planificador);
            break;
        }

        int jid_actual= buffer_read_int32(paquete_planificador->buffer);
        t_registros* registros = desempaquetar_registros(paquete_planificador->buffer);
        destruir_paquete(paquete_planificador);
        
        log_info(logger, "## JID: %d - Comienza ejecución", jid_actual);

        bool en_ejecucion = true;
        t_motivo_devolucion motivo = SIN_MOTIVO;

        while (en_ejecucion) {
        log_info(logger, "EJECUTANDO en Core %s", identificador);
            char* instruccion_txt = fetch(socket_placa, jid_actual, registros->PC);

            t_instruccion instruccion = decode(instruccion_txt);
            free(instruccion_txt);

            t_resultado_execute resultado = execute(&instruccion, registros, jid_actual);
            en_ejecucion = resultado.sigue_ejecutando;
            motivo = resultado.motivo;
            liberar_instruccion(&instruccion);  

            if (en_ejecucion && !resultado.modifico_pc) {
                registros->PC++;
            }

            if (en_ejecucion && hay_interrupcion(jid_actual)) {
                log_info(logger, "## Interrupcion recibida");
                motivo = INTERRUPCION;
                en_ejecucion = false;
            }
        }

        if (motivo == FIN_JOB) {
            log_info(logger, "Avisando al Planificador el EXIT del JID %d", jid_actual);
            
            uint32_t exit = string_length("EXIT") + 1;
            t_buffer* buffer_syscall = buffer_create(sizeof(int32_t) + sizeof(uint32_t) + exit);
            
            buffer_add_int32(buffer_syscall, jid_actual);
            buffer_add_int32(buffer_syscall, exit);
            buffer_add(buffer_syscall, "EXIT", exit);
            t_paquete* paquete_syscall = crear_paquete(COOP_SYSCALL, buffer_syscall);
            enviar_paquete(paquete_syscall, socket_planificador);
        } else {
            // Para interrupciones o fin de quantum
            enviar_devolucion_contexto(socket_planificador, jid_actual, registros, motivo);
        }
        
        free(registros);
    }

    pthread_mutex_destroy(&mutex_interrupciones);
    liberar_conexion(socket_planificador);
    liberar_conexion(socket_interrupcion);
    liberar_conexion(socket_placa);
    finalizar_core();
    return EXIT_SUCCESS;

}

t_instruccion decode(char* instruccion_cruda) {
    t_instruccion instruccion;
    instruccion.parametro1 = NULL;
    instruccion.parametro2 = NULL;
    instruccion.parametro3 = NULL;
    instruccion.parametro4 = NULL;
    instruccion.operacion = OP_DESCONOCIDA;

    string_trim_right(&instruccion_cruda);
    char** partes = string_split(instruccion_cruda, " ");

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
    } else if (strcmp(partes[0], "EXIT") == 0) {
        instruccion.operacion = OP_EXIT;
    } else if (strcmp(partes[0], "INIT_JOB") == 0) {
        instruccion.operacion = OP_INIT_JOB;
        instruccion.parametro1 = strdup(partes[1]);
    } else {
        instruccion.operacion = OP_POR_IMPLEMENTAR;
    }

    string_array_destroy(partes);
    return instruccion;
}

t_resultado_execute execute(t_instruccion* instruccion, t_registros* registros, int jid) {
        t_resultado_execute resultado = { .sigue_ejecutando = true, .modifico_pc = false, .motivo = SIN_MOTIVO };

    switch (instruccion->operacion) {
        case OP_NOOP:
            log_info(logger, "## JID: %d - Ejecutando: NOOP", jid);
            break;

        case OP_SET: {
            log_info(logger, "## JID: %d - Ejecutando: SET - %s %s", jid, instruccion->parametro1, instruccion->parametro2);
            uint32_t valor = resolver_valor(registros, instruccion->parametro2);
            set_registro(registros, instruccion->parametro1, valor);
            if (strcmp(instruccion->parametro1, "PC") == 0) resultado.modifico_pc = true;
            break;
        }

        case OP_SUM: {
            log_info(logger, "## JID: %d - Ejecutando: SUM - %s %s", jid, instruccion->parametro1, instruccion->parametro2);
            uint32_t a = get_registro(registros, instruccion->parametro1);
            uint32_t b = resolver_valor(registros, instruccion->parametro2);
            set_registro(registros, instruccion->parametro1, a + b);
            break;
        }

        case OP_SUB: {
            log_info(logger, "## JID: %d - Ejecutando: SUB - %s %s", jid, instruccion->parametro1, instruccion->parametro2);
            uint32_t a = get_registro(registros, instruccion->parametro1);
            uint32_t b = resolver_valor(registros, instruccion->parametro2);
            set_registro(registros, instruccion->parametro1, a - b);
            break;
        }

        case OP_JNZ: {
            log_info(logger, "## JID: %d - Ejecutando: JNZ - %s %s", jid, instruccion->parametro1, instruccion->parametro2);
            uint32_t valor = get_registro(registros, instruccion->parametro1);
            if (valor != 0) {
                registros->PC = atoi(instruccion->parametro2);
                resultado.modifico_pc = true;
            }
            break;
        }
        case OP_EXIT: {
            log_info(logger, "## JID: %d - Ejecutando: EXIT", jid);
            resultado.sigue_ejecutando = false;
            resultado.motivo = FIN_JOB;
            break;
        }
         case OP_INIT_JOB: {
            log_info(logger, "## JID: %d - Ejecutando: INIT_JOB - %s", jid, instruccion->parametro1);
            
            uint32_t largo_syscall = string_length("INIT_JOB") + 1;
            uint32_t largo_parametro = string_length(instruccion->parametro1) + 1;
            uint32_t size_total = sizeof(int32_t) + sizeof(uint32_t) + largo_syscall + sizeof(uint32_t) + largo_parametro;
            t_buffer* buffer_syscall = buffer_create(size_total);
            buffer_add_int32(buffer_syscall, jid);

            buffer_add_int32(buffer_syscall, largo_syscall);
            buffer_add(buffer_syscall, "INIT_JOB", largo_syscall);
            
            buffer_add_int32(buffer_syscall, largo_parametro);
            buffer_add(buffer_syscall, instruccion->parametro1, largo_parametro);

            
            t_paquete* paquete_syscall = crear_paquete(COOP_SYSCALL, buffer_syscall);
            enviar_paquete(paquete_syscall, socket_planificador);
            
            t_paquete* paquete_respuesta = recibir_paquete(socket_planificador);
            if (paquete_respuesta != NULL) {
                destruir_paquete(paquete_respuesta);
            } else {
                log_error(logger, "Fallo al recibir confirmación de INIT_JOB del Planificador");
                resultado.sigue_ejecutando = false;
                break;
            }
            resultado.sigue_ejecutando = true;
            break;
        }

        default:
            log_warning(logger, "## JID: %d - Instrucción todavía no implementada", jid);
            resultado.sigue_ejecutando = false;
            resultado.motivo = FIN_JOB;
            break;
    }

    return resultado;
}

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

void liberar_instruccion(t_instruccion* instruccion) {
    free(instruccion->parametro1);
    free(instruccion->parametro2);
    free(instruccion->parametro3);
    free(instruccion->parametro4);
}
void* escuchar_interrupciones(void* args) {
    int socket_interrupcion = *(int*)args;
    
    while (1) {
        t_paquete* paquete = recibir_paquete(socket_interrupcion);
        if (paquete == NULL) {
            log_warning(logger, "Canal de interrupciones desconectado");
            break;
        }
        
        int jid_recibido = buffer_read_int32(paquete->buffer);
        
        pthread_mutex_lock(&mutex_interrupciones);
        jid_interrumpido = jid_recibido;
        pthread_mutex_unlock(&mutex_interrupciones);
        
        destruir_paquete(paquete);
    }
    return NULL;
}

bool hay_interrupcion(int jid_actual) {
    bool hay = false;
    pthread_mutex_lock(&mutex_interrupciones);
    
    if (jid_interrumpido == jid_actual) {
        hay = true;
        jid_interrumpido = -1;
    }
    
    pthread_mutex_unlock(&mutex_interrupciones);
    return hay;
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