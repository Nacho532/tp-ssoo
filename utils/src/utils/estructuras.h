#ifndef ESTRUCTURAS_H_
#define ESTRUCTURAS_H_

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <commons/string.h>
#include "buffer.h"

typedef struct {
    uint32_t PC;
    uint8_t AX;
    uint8_t BX;
    uint8_t CX;
    uint8_t DX;
    uint32_t EAX;
    uint32_t EBX;
    uint32_t ECX;
    uint32_t EDX;
    uint32_t SI;
    uint32_t DI;
} t_registros;

typedef enum {
    SYSCALL_MUTEX_CREATE,
    SYSCALL_MUTEX_LOCK,
    SYSCALL_MUTEX_UNLOCK,
    SYSCALL_MEM_ALLOC,
    SYSCALL_MEM_FREE,
    SYSCALL_SLEEP,
    SYSCALL_STDOUT,
    SYSCALL_STDIN,
    SYSCALL_INIT_PROC,
} t_syscall_tipo;

uint32_t get_registro(t_registros* regs, char* nombre);

t_buffer* empaquetar_registros(t_registros* regs);

t_registros* desempaquetar_registros(t_buffer* buffer);

void set_registro(t_registros* regs, char* nombre, uint32_t valor);

typedef enum{
    MUTEX_CREATE,
    MUTEX_LOCK,
    MUTEX_UNLOCK,
    MEM_ALLOC,
    MEM_FREE,
    SLEEP,
    STDOUT,
    STDIN,
    INIT_PROC
}t_motivo_syscalls;

// ─── Tipos de solicitud IO ───────────────────────────────────────────────────

typedef enum {
    IO_STDIN,
    IO_STDOUT,
    IO_SLEEP
} tipo_io;

typedef struct {
    uint32_t pid;
    uint32_t cantidad_bytes;
} io_stdin_request;

typedef struct {
    uint32_t pid;
    uint32_t longitud;
    char*    contenido;
} io_stdout_request;

typedef struct {
    uint32_t pid;
    uint32_t tiempo_ms;
} io_sleep_request;

typedef struct {
    uint32_t longitud;
    char*    contenido;
} io_stdin_response;

typedef struct {
    uint8_t ok;
} io_ack;

// ─── Funciones de empaquetar/desempaquetar solicitudes IO ────────────────────

t_buffer* empaquetar_io_stdin_request(io_stdin_request* req);
io_stdin_request desempaquetar_io_stdin_request(t_buffer* buffer);

t_buffer* empaquetar_io_stdout_request(io_stdout_request* req);
io_stdout_request desempaquetar_io_stdout_request(t_buffer* buffer);

t_buffer* empaquetar_io_sleep_request(io_sleep_request* req);
io_sleep_request desempaquetar_io_sleep_request(t_buffer* buffer);

t_buffer* empaquetar_io_stdin_response(io_stdin_response* resp);
io_stdin_response desempaquetar_io_stdin_response(t_buffer* buffer);

t_buffer* empaquetar_io_ack(io_ack* ack);
io_ack desempaquetar_io_ack(t_buffer* buffer);

#endif