#include "core_to_planificador.h"
#include "core_global.h"
#include <utils/conexion.h>
#include <utils/paquete.h>
#include <utils/buffer.h>

int conectar_con_planificador(void) {
    char* ip = config_get_string_value(config, "IP_PLANIFICADOR");
    char* puerto = config_get_string_value(config, "PUERTO_PLANIFICADOR");

    log_info(logger, "Intentando conectar con Planificador en %s:%s", ip, puerto);
    int socket_fd = crear_socket_cliente(ip, puerto);

    if (socket_fd != -1) {
        
        enviar_handshake_core(socket_fd, id_core,HANDSHAKE_CORE_DISPATCH);
        char* respuesta_handshake = recibir_handshake(socket_fd);
        if (respuesta_handshake != NULL) {
            log_info(logger, "## Conectado a Planificador exitosamente");
            free(respuesta_handshake);
        } else {
            log_error(logger, "Error al recibir respuesta de handshake del Planificador");
            liberar_conexion(socket_fd);
            return -1;
        }
    } else {
        log_error(logger, "Fallo al conectar con el Planificador");
    }

    return socket_fd;
}
int conectar_con_planificador_interrupciones(void) {
    char* ip = config_get_string_value(config, "IP_PLANIFICADOR");
    char* puerto_interrupciones = config_get_string_value(config, "PUERTO_INTERRUPCIONES");

    log_info(logger, "Intentando conectar canal de interrupciones en %s:%s", ip, puerto_interrupciones);
    int socket_fd = crear_socket_cliente(ip, puerto_interrupciones);

    if (socket_fd != -1) {    
        enviar_handshake_core(socket_fd, id_core,HANDSHAKE_CORE_INTERRUPCION);
        log_info(logger, "Canal de interrupciones conectado con éxito");
    }
    return socket_fd;
}

void enviar_devolucion_contexto(int socket, int jid, t_registros* registros, t_motivo_devolucion motivo, t_buffer* datos_extra) {
    
    t_buffer* buffer_regs = empaquetar_registros(registros);
    uint32_t tam_extra = (datos_extra != NULL) ? datos_extra->offset : 0;
    
    t_buffer* buffer = buffer_create(sizeof(int32_t) * 2 + buffer_regs->size + tam_extra);
    buffer_add_int32(buffer, jid);
    buffer_add_int32(buffer, motivo);
    
    memcpy(buffer->stream + buffer->offset, buffer_regs->stream, buffer_regs->size);
    buffer->offset += buffer_regs->size;

    if (datos_extra != NULL) {
        memcpy(buffer->stream + buffer->offset, datos_extra->stream, tam_extra);
        buffer->offset += tam_extra;
        free(datos_extra->stream);
        free(datos_extra);
    }

    t_paquete* paquete = crear_paquete(ACTUALIZAR_CONTEXTO, buffer);
    enviar_paquete(paquete, socket);
    free(buffer_regs->stream);
    free(buffer_regs);
}


void enviar_handshake_core(int32_t fd_conexion, char* p_identificador, int codigo_operacion) {
    t_handshake* handshake = malloc(sizeof(t_handshake));
    handshake->identificador = p_identificador;
    handshake->id_length = string_length(p_identificador) + 1;

    t_buffer *inicio = buffer_create(sizeof(int32_t) + handshake->id_length);
    buffer_add_int32(inicio, handshake->id_length);
    buffer_add_string(inicio, handshake->id_length, handshake->identificador);

    // Acá usamos el parámetro en lugar del "HANDSHAKE" hardcodeado
    t_paquete *handshake_retorno = crear_paquete(codigo_operacion, inicio);

    enviar_paquete(handshake_retorno, fd_conexion);
    free(handshake);
    return;
}


/* ---------- Syscalls no bloqueantes: SYSCALL [jid, codigo, params...] ---------- */
 
// Envía el pedido y espera OK; si respuesta != NULL, deja ahí el paquete para leerle datos
static bool enviar_syscall_y_esperar(int socket, t_buffer* buffer, t_paquete** respuesta) {
    t_paquete* paquete = crear_paquete(SYSCALL, buffer);
    enviar_paquete(paquete, socket);
    
 
    t_paquete* recibido = recibir_paquete(socket);
    if (recibido == NULL || recibido->codigo_operacion != OK) {
        if (!cierre_solicitado())
            log_error(logger, "El Planificador rechazó la syscall");
        if (recibido != NULL) destruir_paquete(recibido);
        return false;
    }
    if (respuesta != NULL) *respuesta = recibido;
    else destruir_paquete(recibido);
    return true;
}
 
// SYSCALL [jid, SC_INIT_JOB, len, archivo] -> OK
bool planificador_syscall_init_job(int socket, int jid, char* archivo) {
    int32_t len = strlen(archivo) + 1;
    t_buffer* buffer = buffer_create(sizeof(int32_t) * 3 + len);
    buffer_add_int32(buffer, jid);
    buffer_add_int32(buffer, SC_INIT_JOB);
    buffer_add_int32(buffer, len);
    buffer_add_string(buffer, len, archivo);
    return enviar_syscall_y_esperar(socket, buffer, NULL);
}
 
// SYSCALL [jid, SC_ALLOC, tamanio] -> OK [dir_logica]
bool planificador_syscall_alloc(int socket, int jid, uint32_t tamanio, uint32_t* dir_logica) {
    t_buffer* buffer = buffer_create(sizeof(int32_t) * 3);
    buffer_add_int32(buffer, jid);
    buffer_add_int32(buffer, SC_ALLOC);
    buffer_add_int32(buffer, (int32_t) tamanio);
 
    t_paquete* respuesta;
    if (!enviar_syscall_y_esperar(socket, buffer, &respuesta)) return false;
    *dir_logica = (uint32_t) buffer_read_int32(respuesta->buffer);
    destruir_paquete(respuesta);
    return true;
}
 
// SYSCALL [jid, SC_FREE, dir_logica] -> OK
bool planificador_syscall_free(int socket, int jid, uint32_t dir_logica) {
    t_buffer* buffer = buffer_create(sizeof(int32_t) * 3);
    buffer_add_int32(buffer, jid);
    buffer_add_int32(buffer, SC_FREE);
    buffer_add_int32(buffer, (int32_t) dir_logica);
    return enviar_syscall_y_esperar(socket, buffer, NULL);
}
 
/* ---------- Datos extra para la devolución de contexto ---------- */
 
// [pagina]
t_buffer* armar_page_fault(uint32_t pagina) {
    t_buffer* buffer = buffer_create(sizeof(int32_t));
    buffer_add_int32(buffer, (int32_t) pagina);
    return buffer;
}
 
// [motivo_fin]
t_buffer* armar_fin_job(t_motivo_fin motivo) {
    t_buffer* buffer = buffer_create(sizeof(int32_t));
    buffer_add_int32(buffer, (int32_t) motivo);
    return buffer;
}

// [codigo, (len, nombre) si nombre != NULL, tamanio_total, cant_segmentos, (df, tam) x cant]
// LABEL y REPORT van sin nombre; LOAD_BATCH, SAVE_CHECKPOINT y LOAD_CHECKPOINT con nombre.
t_buffer* armar_syscall_memoria(t_syscall codigo, char* nombre, uint32_t tamanio, t_list* segmentos) {
    int32_t len = (nombre != NULL) ? strlen(nombre) + 1 : 0;
    int cantidad = list_size(segmentos);
    uint32_t tam_total = sizeof(int32_t) * 3 + (nombre != NULL ? sizeof(int32_t) + len : 0)
                       + sizeof(int32_t) * 2 * cantidad;
 
    t_buffer* buffer = buffer_create(tam_total);
    buffer_add_int32(buffer, codigo);
    if (nombre != NULL) {
        buffer_add_int32(buffer, len);
        buffer_add_string(buffer, len, nombre);
    }
    buffer_add_int32(buffer, (int32_t) tamanio);
    buffer_add_int32(buffer, cantidad);
    for (int i = 0; i < cantidad; i++) {
        t_segmento_fisico* s = list_get(segmentos, i);
        buffer_add_int32(buffer, (int32_t) s->direccion_fisica);
        buffer_add_int32(buffer, (int32_t) s->tamanio);
    }
    return buffer;
}
 
// [SC_DELETE_CHECKPOINT, len, nombre]
t_buffer* armar_syscall_delete_checkpoint(char* nombre) {
    int32_t len = strlen(nombre) + 1;
    t_buffer* buffer = buffer_create(sizeof(int32_t) * 2 + len);
    buffer_add_int32(buffer, SC_DELETE_CHECKPOINT);
    buffer_add_int32(buffer, len);
    buffer_add_string(buffer, len, nombre);
    return buffer;
}