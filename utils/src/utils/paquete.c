#include "paquete.h"
#include "conexion.h"
extern t_log *logger;

t_paquete *crear_paquete(u_int8_t operacion, t_buffer *buffer) {
    t_paquete *paquete = malloc(sizeof(t_paquete));
    paquete->codigo_operacion = operacion;
    paquete->buffer = buffer;
    return paquete;
}

void destruir_paquete(t_paquete *paquete) {
    buffer_destroy(paquete->buffer);
    free(paquete);
}

void enviar_paquete(t_paquete *paquete, int32_t socket) {
    int32_t err;
    void* a_enviar = malloc(paquete->buffer->size + sizeof(uint8_t) + sizeof(int32_t));
    int offset = 0;

    memcpy((char*)a_enviar + offset, &(paquete->codigo_operacion), sizeof(uint8_t));
    offset += sizeof(uint8_t);
    memcpy((char*)a_enviar + offset, &(paquete->buffer->size), sizeof(int32_t));
    offset += sizeof(int32_t);
    if(paquete->buffer->size > 0) {
        memcpy((char*)a_enviar + offset, paquete->buffer->stream, paquete->buffer->size);
    }

    err = enviar_todo(socket,a_enviar,paquete->buffer->size + sizeof(uint8_t) + sizeof(int32_t));

    if(err == -1) {
        log_error(logger, "Error al enviar el paquete: %s", strerror(errno));
    }

    free(a_enviar);
    destruir_paquete(paquete);
}

t_paquete *recibir_paquete(int32_t socket) {
    int32_t err;
    t_paquete* paquete = malloc(sizeof(t_paquete));
    paquete->buffer = malloc(sizeof(t_buffer));
    paquete->buffer->stream=NULL;
    paquete->buffer->offset = 0;
    paquete->buffer->size=0;

    // Primero recibimos el codigo de operacion
    paquete->codigo_operacion = recibir_operacion(socket);

    if(paquete->codigo_operacion == (uint8_t)-1){
        destruir_paquete(paquete);
        return NULL;
    }

    // Después ya podemos recibir el buffer. Primero su tamaño seguido del contenido
    err = recibir_todo(socket,&(paquete->buffer->size),sizeof(int32_t));

    if(err <0) {
        log_error(logger, "Error al recibir tamaño de buffer: %s", strerror(errno));
        destruir_paquete(paquete);
        return NULL;
    }else if (err==0){
        log_debug(logger, "Conexion cerrada por el cliente al recibir tamaño de buffer.");
        destruir_paquete(paquete);
        return NULL;
    }
    
    
    //contempla que el tam sea erroneo o 0, que 0 es en los casos de mensaje de ERROR y OK
    if(paquete->buffer->size<0){
        destruir_paquete(paquete);
        return NULL;
    }else if (paquete->buffer->size==0)
    {
        return paquete;
    }
    

    paquete->buffer->stream = malloc(paquete->buffer->size);
    err = recibir_todo(socket,paquete->buffer->stream,paquete->buffer->size); 

    if(err <0) {
        log_error(logger, "Error al recibir buffer: %s", strerror(errno));
        destruir_paquete(paquete);
        return NULL;
    }else if (err==0)
    {
        log_debug(logger, "Conexion cerrada por el cliente al recibir contenido de buffer.");
        destruir_paquete(paquete);
        return NULL;
    }

    return paquete;
}

char* recibir_handshake(int32_t fd_conexion) {
    t_paquete *handshake = recibir_paquete(fd_conexion);

    //corrijo que ahora las respuestas de recv paquete pueden ser null,
    //entonces no estaria bien leer cod operacion para comparar 

    if (handshake == NULL) {
        log_error(logger, "No se pudo recibir el handshake");
        return NULL;
    }

    if (handshake->codigo_operacion != HANDSHAKE) {
        log_error(logger, "Codigo operación incorrecto para Handshake");
        destruir_paquete(handshake);
        return NULL;
    }

    int32_t length = buffer_read_int32(handshake->buffer);
    char* identificador = buffer_read_string(handshake->buffer, &length);

    // if (numero_recibido != 1) {
    //     log_error(logger, "Handshake recibido es distinto de 1.");
    //     abort();
    // }

    destruir_paquete(handshake);

    return identificador;
}


void enviar_handshake(int32_t fd_conexion, char* p_identificador) {
    t_handshake* handshake = malloc(sizeof(t_handshake));
    handshake->identificador = p_identificador;
    handshake->id_length = string_length(p_identificador) + 1;

    t_buffer *inicio = buffer_create(sizeof(int32_t) + handshake->id_length);

    buffer_add_int32(inicio, handshake->id_length);

    buffer_add_string(inicio, handshake->id_length, handshake->identificador);

    t_paquete *handshake_retorno = crear_paquete(HANDSHAKE, inicio);

    enviar_paquete(handshake_retorno, fd_conexion);

    free(handshake);

    return;
}

const char* op_code_to_string(t_operacion op_code) {
    switch (op_code) {
        case HANDSHAKE: return "HANDSHAKE";
        case DISPATCH: return "DISPATCH";
        case SAVE_INSTRUCTIONS: return "SAVE_INSTRUCTIONS";
        case SYSCALL: return "SYSCALL";
        case INTERRUPT: return "INTERRUPT";
        case FETCH: return "FETCH";
        case CONSULTA_MEMORIA_PROCESO: return "CONSULTA_MEMORIA_PROCESO";
        case READ_MEMORIA: return "READ_MEMORIA";
        case WRITE_MEMORIA: return "WRITE_MEMORIA";
        case CONSULTA_MARCO: return "CONSULTA_MARCO";
        case LEER_PAGINA_COMPLETA: return "LEER_PAGINA_COMPLETA";
        case ACTUALIZAR_PAGINA_COMPLETA: return "ACTUALIZAR_PAGINA_COMPLETA";
        case HANDSHAKE_CORE: return "HANDSHAKE_CORE";
        case PEDIR_CONTEXTO: return "PEDIR_CONTEXTO";
        case ACTUALIZAR_CONTEXTO: return "ACTUALIZAR_CONTEXTO";
        case CONTEXTO_ENVIADO: return "CONTEXTO_ENVIADO";
        case CREAR_JOB: return "CREAR_JOB";
        case TERMINAR_JOB: return "TERMINAR_JOB";
        case OK: return "OK";
        case ERROR: return "ERROR";
        case BSOD: return "BSOD";
        case COOP_EXIT: return "COOP_EXIT";
        case COOP_SYSCALL: return "COOP_SYSCALL";
        case COOP_INTERRUPCION: return "COOP_INTERRUPCION";
        case PEDIR_TAM_PAGINA: return "PEDIR_TAM_PAGINA";
        case DESLOCKEAR_PAGINAS: return "DESLOCKEAR_PAGINAS";
        case LIBERAR_MEMORIA_PROCESO: return "LIBERAR_MEMORIA_PROCESO";
        case GUARDAR_CHECKPOINT: return "GUARDAR_CHECKPOINT";
        case CARGAR_CHECKPOINT: return "CARGAR_CHECKPOINT";
        case ELIMINAR_CHECKPOINT: return "ELIMINAR_CHECKPOINT";
        default: return "UNKNOWN_OP_CODE";
    }
}
