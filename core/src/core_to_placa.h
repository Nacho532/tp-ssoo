#ifndef CORE_TO_PLACA_H_
#define CORE_TO_PLACA_H_

#include <stdbool.h>
#include <stdint.h>

int conectar_con_placa(void);
bool probar_comunicacion_placa(int socket_fd);

char* fetch(int socket, int jid, uint32_t pc);


// MMU / memoria
uint32_t placa_pedir_tam_pagina(int socket);                                   
typedef enum { MARCO_OK, MARCO_PAGE_FAULT, MARCO_ERROR } t_resultado_marco;
t_resultado_marco placa_obtener_marco(int socket, int jid, uint32_t pagina, uint32_t* marco);
// Devuelven false si la Placa respondió ERROR o se cortó la conexión
bool placa_leer(int socket, int jid, uint32_t dir_fisica, uint32_t tamanio, void* destino);
bool placa_escribir(int socket, int jid, uint32_t dir_fisica, uint32_t tamanio, void* origen);
bool placa_deslockear(int socket, int jid);
 
#endif /* CORE_TO_PLACA_H_ */