/* #include "estructuras.h"

uint32_t get_registro(t_registros* regs, char* nombre) {
    if (strcmp(nombre, "PC")  == 0) return regs->PC;
    if (strcmp(nombre, "AX")  == 0) return regs->AX;
    if (strcmp(nombre, "BX")  == 0) return regs->BX;
    if (strcmp(nombre, "CX")  == 0) return regs->CX;
    if (strcmp(nombre, "DX")  == 0) return regs->DX;
    if (strcmp(nombre, "EAX") == 0) return regs->EAX;
    if (strcmp(nombre, "EBX") == 0) return regs->EBX;
    if (strcmp(nombre, "ECX") == 0) return regs->ECX;
    if (strcmp(nombre, "EDX") == 0) return regs->EDX;
    if (strcmp(nombre, "SI")  == 0) return regs->SI;
    if (strcmp(nombre, "DI")  == 0) return regs->DI;
    return 0;
}

void set_registro(t_registros* regs, char* nombre, uint32_t valor) {
    if (strcmp(nombre, "PC")  == 0) { regs->PC  = valor; return; }
    if (strcmp(nombre, "AX")  == 0) { regs->AX  = (uint8_t)valor;  return; }
    if (strcmp(nombre, "BX")  == 0) { regs->BX  = (uint8_t)valor;  return; }
    if (strcmp(nombre, "CX")  == 0) { regs->CX  = (uint8_t)valor;  return; }
    if (strcmp(nombre, "DX")  == 0) { regs->DX  = (uint8_t)valor;  return; }
    if (strcmp(nombre, "EAX") == 0) { regs->EAX = valor; return; }
    if (strcmp(nombre, "EBX") == 0) { regs->EBX = valor; return; }
    if (strcmp(nombre, "ECX") == 0) { regs->ECX = valor; return; }
    if (strcmp(nombre, "EDX") == 0) { regs->EDX = valor; return; }
    if (strcmp(nombre, "SI")  == 0) { regs->SI  = valor; return; }
    if (strcmp(nombre, "DI")  == 0) { regs->DI  = valor; return; }
}


t_buffer* empaquetar_registros(t_registros* regs) {
    
    t_buffer* buffer = buffer_create(sizeof(uint32_t) * 7 + sizeof(uint8_t) * 4);
    
    buffer_add_int32(buffer, regs->PC);
    buffer_add_uint8(buffer, regs->AX);
    buffer_add_uint8(buffer, regs->BX);
    buffer_add_uint8(buffer, regs->CX);
    buffer_add_uint8(buffer, regs->DX);
    buffer_add_int32(buffer, regs->EAX);
    buffer_add_int32(buffer, regs->EBX);
    buffer_add_int32(buffer, regs->ECX);
    buffer_add_int32(buffer, regs->EDX);
    buffer_add_int32(buffer, regs->SI);
    buffer_add_int32(buffer, regs->DI);
    
    return buffer;
}

t_registros* desempaquetar_registros(t_buffer* buffer) {
    t_registros* regs = malloc(sizeof(t_registros));
    
    regs->PC = buffer_read_int32(buffer);
    regs->AX = buffer_read_uint8(buffer);
    regs->BX = buffer_read_uint8(buffer);
    regs->CX = buffer_read_uint8(buffer);
    regs->DX = buffer_read_uint8(buffer);
    regs->EAX = buffer_read_int32(buffer);
    regs->EBX = buffer_read_int32(buffer);
    regs->ECX = buffer_read_int32(buffer);
    regs->EDX = buffer_read_int32(buffer);
    regs->SI = buffer_read_int32(buffer);
    regs->DI = buffer_read_int32(buffer);
    
    return regs;
}

// ─── Funciones de empaquetar/desempaquetar solicitudes IO ────────────────────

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