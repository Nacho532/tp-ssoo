#include "estructuras.h"
#include <commons/collections/list.h>

t_buffer* empaquetar_registros(t_registros* regs) {
    t_buffer* buffer = buffer_create(sizeof(uint32_t) * 14);
    buffer_add_int32(buffer, regs->PC);
    buffer_add_int32(buffer, regs->P0);
    buffer_add_int32(buffer, regs->P1);
    buffer_add_int32(buffer, regs->P2);
    buffer_add_int32(buffer, regs->P3);
    buffer_add_int32(buffer, regs->P4);
    buffer_add_int32(buffer, regs->P5);
    buffer_add_int32(buffer, regs->AX);
    buffer_add_int32(buffer, regs->BX);
    buffer_add_int32(buffer, regs->CX);
    buffer_add_int32(buffer, regs->DX);
    buffer_add_int32(buffer, regs->E1);
    buffer_add_int32(buffer, regs->E2);
    buffer_add_int32(buffer, regs->E3);
    return buffer;
}

t_registros* desempaquetar_registros(t_buffer* buffer) {
    t_registros* regs = malloc(sizeof(t_registros));
    regs->PC = buffer_read_int32(buffer);
    regs->P0 = buffer_read_int32(buffer);
    regs->P1 = buffer_read_int32(buffer);
    regs->P2 = buffer_read_int32(buffer);
    regs->P3 = buffer_read_int32(buffer);
    regs->P4 = buffer_read_int32(buffer);
    regs->P5 = buffer_read_int32(buffer);
    regs->AX = buffer_read_int32(buffer);
    regs->BX = buffer_read_int32(buffer);
    regs->CX = buffer_read_int32(buffer);
    regs->DX = buffer_read_int32(buffer);
    regs->E1 = buffer_read_int32(buffer);
    regs->E2 = buffer_read_int32(buffer);
    regs->E3 = buffer_read_int32(buffer);
    return regs;
}
// ─── Funciones de empaquetar/desempaquetar solicitudes IO ────────────────────
/*ESTO ES NO VA TENGO ENTENDIDO 
t_buffer* empaquetar_io_stdin_request(io_stdin_request* req) {
    t_buffer* buffer = buffer_create(sizeof(uint32_t) * 2);
    buffer_add_int32(buffer, req->pid);
    buffer_add_int32(buffer, req->cantidad_bytes);
    return buffer;
}

io_stdin_request desempaquetar_io_stdin_request(t_buffer* buffer) {
    io_stdin_request req;
    req.pid = buffer_read_int32(buffer);
    req.cantidad_bytes = buffer_read_int32(buffer);
    return req;
}

t_buffer* empaquetar_io_stdout_request(io_stdout_request* req) {
    t_buffer* buffer = buffer_create(sizeof(uint32_t) * 2 + req->longitud);
    buffer_add_int32(buffer, req->pid);
    buffer_add_int32(buffer, req->longitud);
    buffer_add(buffer, req->contenido, req->longitud);
    return buffer;
}

io_stdout_request desempaquetar_io_stdout_request(t_buffer* buffer) {
    io_stdout_request req;
    req.pid = buffer_read_int32(buffer);
    req.longitud = buffer_read_int32(buffer);
    req.contenido = malloc(req.longitud);
    buffer_read(buffer, req.contenido, req.longitud);
    return req;
}

t_buffer* empaquetar_io_sleep_request(io_sleep_request* req) {
    t_buffer* buffer = buffer_create(sizeof(uint32_t) * 2);
    buffer_add_int32(buffer, req->pid);
    buffer_add_int32(buffer, req->tiempo_ms);
    return buffer;
}

io_sleep_request desempaquetar_io_sleep_request(t_buffer* buffer) {
    io_sleep_request req;
    req.pid = buffer_read_int32(buffer);
    req.tiempo_ms = buffer_read_int32(buffer);
    return req;
}

t_buffer* empaquetar_io_stdin_response(io_stdin_response* resp) {
    t_buffer* buffer = buffer_create(sizeof(uint32_t) + resp->longitud);
    buffer_add_int32(buffer, resp->longitud);
    buffer_add(buffer, resp->contenido, resp->longitud);
    return buffer;
}

io_stdin_response desempaquetar_io_stdin_response(t_buffer* buffer) {
    io_stdin_response resp;
    resp.longitud = buffer_read_int32(buffer);
    resp.contenido = malloc(resp.longitud);
    buffer_read(buffer, resp.contenido, resp.longitud);
    return resp;
}

t_buffer* empaquetar_io_ack(io_ack* ack) {
    t_buffer* buffer = buffer_create(sizeof(uint8_t));
    buffer_add_uint8(buffer, ack->ok);
    return buffer;
}

io_ack desempaquetar_io_ack(t_buffer* buffer) {
    io_ack ack;
    ack.ok = buffer_read_uint8(buffer);
    return ack;
}
*/    
/* Empaque desempaque Core*/
t_buffer* empaquetar_contexto(t_contexto* contexto) {
    t_buffer* buffer = buffer_create(sizeof(uint32_t) * 14);

    buffer_add_int32(buffer, contexto->pc);

    buffer_add_int32(buffer, contexto->p0);
    buffer_add_int32(buffer, contexto->p1);
    buffer_add_int32(buffer, contexto->p2);
    buffer_add_int32(buffer, contexto->p3);
    buffer_add_int32(buffer, contexto->p4);
    buffer_add_int32(buffer, contexto->p5);

    buffer_add_int32(buffer, contexto->ax);
    buffer_add_int32(buffer, contexto->bx);
    buffer_add_int32(buffer, contexto->cx);
    buffer_add_int32(buffer, contexto->dx);

    buffer_add_int32(buffer, contexto->e1);
    buffer_add_int32(buffer, contexto->e2);
    buffer_add_int32(buffer, contexto->e3);

    return buffer;
}

t_contexto desempaquetar_contexto(t_buffer* buffer) {
    t_contexto contexto;

    contexto.pc = buffer_read_int32(buffer);

    contexto.p0 = buffer_read_int32(buffer);
    contexto.p1 = buffer_read_int32(buffer);
    contexto.p2 = buffer_read_int32(buffer);
    contexto.p3 = buffer_read_int32(buffer);
    contexto.p4 = buffer_read_int32(buffer);
    contexto.p5 = buffer_read_int32(buffer);

    contexto.ax = buffer_read_int32(buffer);
    contexto.bx = buffer_read_int32(buffer);
    contexto.cx = buffer_read_int32(buffer);
    contexto.dx = buffer_read_int32(buffer);

    contexto.e1 = buffer_read_int32(buffer);
    contexto.e2 = buffer_read_int32(buffer);
    contexto.e3 = buffer_read_int32(buffer);

    return contexto;
}


const char* motivo_fin_to_string(t_motivo_fin motivo) {
    switch (motivo) {
        case FIN_POR_EXIT:                 return "SUCCESS";
        case FIN_POR_OUT_OF_MEMORY:        return "OUT_OF_MEMORY";
        case FIN_POR_ERROR_SYSCALL:        return "ERROR_SYSCALL";
        case FIN_POR_ERROR_MEMORIA:        return "ERROR_MEMORIA";
        case FIN_POR_INSTRUCCION_INVALIDA: return "INSTRUCCION_INVALIDA";
        default:                           return "DESCONOCIDO";
    }
}

const char* resultado_storage_to_string(t_resultado_storage resultado) {
    switch (resultado) {
        case STORAGE_OK:               return "OK";
        case STORAGE_SIN_ESPACIO:      return "SIN_ESPACIO";
        case STORAGE_DIRECTORIO_LLENO: return "DIRECTORIO_LLENO";
        case STORAGE_NO_EXISTE:        return "NO_EXISTE";
        case STORAGE_NOMBRE_INVALIDO:  return "NOMBRE_INVALIDO";
        case STORAGE_ERROR_INTERNO:    return "ERROR_INTERNO";
        default:                       return "DESCONOCIDO";
    }
}
