#ifndef CONEXION_H
#define CONEXION_H
#include <stdio.h>
#include <stdlib.h>
#include <commons/txt.h>
#include<commons/log.h>
#include<commons/string.h>
#include<commons/error.h>
#include<signal.h>
#include<unistd.h>
#include<sys/socket.h>
#include<netdb.h>
#include<string.h>
#include <errno.h>
#include <pthread.h>
#include <stdbool.h>

//Crea un socket y lo conecta a partir de una ip y un puerto
int32_t crear_socket_cliente(char *ip, char* port);

//Libera la conexion asociada a un socket
void liberar_conexion(int32_t socket_cliente);

typedef void* (*t_rutina_hilo)(void*);

bool instalar_manejador_cierre(void);
bool cierre_solicitado(void);
bool crear_hilo_controlado(t_rutina_hilo rutina, void* argumento);
void esperar_hilos_controlados(void);
bool registrar_socket_controlado(int socket_fd);
void interrumpir_sockets_controlados(void);
void desregistrar_socket_controlado(int socket_fd);
void finalizar_control_hilos(void);

//Espera y acepta una nueva conexion de un cliente desde un socket
int32_t esperar_cliente(int32_t socket_servidor);

//Recibe el codigo de operación a partir de un socket
uint8_t recibir_operacion(int32_t socket_cliente);

//Inicia un servidor en el puerto especificado
int32_t iniciar_servidor(char* puerto);

//itera para asegurar de enviar todos los bytes
int enviar_todo(int socket, void* buffer, int tamanio);

//itera para asegurar de recibir todos los bytes
int recibir_todo(int socket, void* buffer, int tamanio);

#endif