#ifndef PAQUETE_H
#define PAQUETE_H
#include<stdio.h>
#include<stdlib.h>
#include<string.h>
#include<stdint.h>
#include<signal.h>
#include<unistd.h>
#include<sys/socket.h>
#include<netdb.h>
#include <errno.h>
#include<commons/log.h>
#include<commons/string.h>
#include "buffer.h"
#include "conexion.h"

typedef enum {
    HANDSHAKE,
    EJECUTAR,
    SAVE_INSTRUCTIONS,
    SYSCALL,
    INTERRUPT,
    DISPATCH,
    FETCH,
    CONSULTA_MEMORIA_PROCESO,
    READ_MEMORIA,
    WRITE_MEMORIA,
    CONSULTA_MARCO,
    LEER_PAGINA_COMPLETA,
    ACTUALIZAR_PAGINA_COMPLETA,
    HANDSHAKE_CORE,
    PEDIR_CONTEXTO,
    ACTUALIZAR_CONTEXTO,
    HANDSHAKE_CORE_DISPATCH,
    HANDSHAKE_CORE_INTERRUPCION, 
    CONTEXTO_ENVIADO,
    CREAR_JOB,
    TERMINAR_JOB,
    OK,
    ERROR,
    BSOD,
    COOP_EXIT,
    COOP_SYSCALL,
    COOP_INTERRUPCION,
    PEDIR_TAM_PAGINA,
    DESLOCKEAR_PAGINAS,
    LIBERAR_MEMORIA_PROCESO,
    // Planificador <-> Storage (agregados al final para no correr los valores anteriores)
    GUARDAR_CHECKPOINT,   // [len, nombre, tamanio, bytes]  -> OK | ERROR [t_resultado_storage]
    CARGAR_CHECKPOINT,    // [len, nombre]                   -> OK [tamanio, bytes] | ERROR [t_resultado_storage]
    ELIMINAR_CHECKPOINT,  // [len, nombre]                   -> OK | ERROR [t_resultado_storage]
} t_operacion;



typedef struct {
    t_operacion codigo_operacion;
    t_buffer* buffer;
} t_paquete;

typedef struct {
    char* identificador;
    int32_t id_length;
} t_handshake;

//Crea un paquete a partir de un codigo de operacion y un t_buffer
t_paquete *crear_paquete(u_int8_t operacion, t_buffer *buffer);

//Envia un t_paquete a partir de un socket 
void enviar_paquete(t_paquete *paquete, int32_t socket);

//Recibe un t_paquete y lo devuelve a partir de un socket
t_paquete *recibir_paquete(int32_t socket);

//Libera la memoria asociada a un paquete
void destruir_paquete(t_paquete *paquete);

char* recibir_handshake(int32_t fd_conexion);


void enviar_handshake(int32_t fd_conexion, char* p_identificador);

//Constante que devuelve el string correspondiente a un codigo de operacion
const char* op_code_to_string(t_operacion op_code);

#endif