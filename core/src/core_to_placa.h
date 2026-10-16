#ifndef CORE_TO_PLACA_H_
#define CORE_TO_PLACA_H_

#include <stdbool.h>
#include <stdint.h>

int conectar_con_placa(void);
bool probar_comunicacion_placa(int socket_fd);

char* fetch(int socket, int jid, uint32_t pc);


// MMU / memoria
uint32_t placa_pedir_tam_pagina(int socket);                                   
bool placa_obtener_marco(int socket, int jid, uint32_t pagina, uint32_t* marco);
void placa_leer(int socket, int jid, uint32_t dir_fisica, uint32_t tamanio, void* destino);
void placa_escribir(int socket, int jid, uint32_t dir_fisica, uint32_t tamanio, void* origen);
void placa_deslockear(int socket, int jid);
 
#endif /* CORE_TO_PLACA_H_ */