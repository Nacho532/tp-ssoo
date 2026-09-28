#ifndef ESTRUCTURAS_H_
#define ESTRUCTURAS_H_

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <commons/string.h>
#include "buffer.h"


typedef struct {
    uint32_t PC;
    uint32_t P0, P1, P2, P3, P4, P5;
    uint32_t AX, BX, CX, DX;
    uint32_t E1, E2, E3;
} t_registros;

t_buffer* empaquetar_registros(t_registros* regs);

t_registros* desempaquetar_registros(t_buffer* buffer);



typedef enum {
    SIN_MOTIVO,
    PAGE_FAULT,
    INTERRUPCION,
    SYSCALL_BLOQUEANTE,
    FIN_QUANTUM,
    FIN_JOB
} t_motivo_devolucion;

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

t_buffer* empaquetar_contexto(t_contexto* contexto);
t_contexto desempaquetar_contexto(t_buffer* buffer);

#endif