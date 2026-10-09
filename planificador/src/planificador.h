#ifndef PLANIFICADOR_H_
#define PLANIFICADOR_H_

#include "planificador_global.h"
#include "planificador_to_placa.h"
#include "planificador_to_storage.h"
#include "planificador_to_core.h"
#include <utils/conexion.h>
#include <utils/estructuras.h>
#include <utils/paquete.h>
#include <utils/buffer.h>
#include <utils/config.h>
#include <utils/log.h>
typedef enum {
    NEW = 0,
    READY,
    EXEC,
    BLOCKED,
    EXIT
} t_estado;

char* estado_to_string(t_estado estado);
typedef struct {
    struct timespec ts_inicio; //para tiempo total
    struct timespec ts_fin;

    t_temporal* tiempo_en_ready; //acumulado en READY
    t_temporal* tiempo_en_new; //acumulado en NEW

    uint32_t memoria_dinamica_maxima;
    uint32_t memoria_dinamica_actual;

    uint32_t cantidad_syscalls_solicitadas;
    uint32_t cantidad_page_faults_generados;
    uint32_t cantidad_transiciones_ready_exec;
} t_estadisticas;

typedef struct {
    int32_t JID;
    char* path;
    t_contexto* contexto;
    uint32_t pc;
    t_estado estado_actual;
    t_estadisticas* estadisticas;
    double rafaga_estimada; //HRRN
    t_temporal* rafaga_actual; // ms de la corrida actual en EXEC
    struct timespec ts_entrada_ready; // para calcular espera actual (HRRN)
    bool fue_desalojado_por_quantum; // para el round robin
    char* cpu_id;
} t_job;

typedef struct {
    char* identificador;
    int32_t socket_dispatch;
    int32_t socket_interrupt;
    bool ocupada;
    int32_t jid_ejecutando;
} t_cpu;

void* largo_plazo(void* arg);
void planificar_largo_plazo(void);
bool puede_ingresar_nuevo_job(void); //para el grado de mp
t_job* crear_proceso(char* path);

void* corto_plazo(void* arg);
void planificar_fifo_corto_plazo(void);
void planificar_rr_corto_plazo(void);
void planificar_hrrn_corto_plazo(void);
void crear_y_encolar_job_inicial(char* path);
void iniciar_modulo(char* path);

void pasar_a_new(t_job* job);
void pasar_a_ready(t_job* job);
void pasar_a_exec(t_job* job);
void pasar_a_blocked(t_job* job);
void pasar_a_exit(t_job* job);

t_cpu* buscar_cpu_libre(void);
t_cpu* buscar_cpu_por_id(char* id);
t_cpu* buscar_cpu_por_socket_dispatch(int32_t socket);
t_job* buscar_job_en_exec(int32_t jid);
t_job* remover_job_de_exec(int32_t jid);

void enviar_dispatch(t_cpu* cpu, t_job* job);
void enviar_interrupt(t_cpu* cpu, t_job* job);
typedef struct {
    t_job* job;
    t_cpu* cpu;
    int32_t quantum_ms;
} t_args_quantum;

void* controlar_quantum(void* arg);

double calcular_hrrn(t_job* job);
bool hrrn_mayor_prioridad(void* a, void* b);
void actualizar_rafaga_estimada(t_job* job, uint64_t rafaga_real);

void despachar_job(t_cpu* cpu);

void atender_respuesta_cpu(t_cpu* cpu);

#endif