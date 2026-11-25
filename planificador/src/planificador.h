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


char* estado_to_string(STATE estado);

typedef struct {
    int32_t JID;
    char* path;
    t_contexto* contexto;
    uint32_t pc;
    STATE estado_actual;
    t_estadisticas* estadisticas;
    double rafaga_estimada; //HRRN
    t_temporal* rafaga_actual; // ms de la corrida actual en EXEC
    struct timespec ts_entrada_ready; // para calcular espera actual (HRRN)
    bool fue_desalojado_por_quantum; // para el round robin
    char* cpu_id;
    uint32_t nro_rafaga; // se incrementa en cada DISPATCH; viaja en DISPATCH e INTERRUPT
    struct timespec ts_creacion; // para tiempo total y tiempo en NEW
    t_list* reservas; // t_reserva_job: ALLOC vigentes, para la estadística de memoria
} t_pcb;

typedef struct {
    uint32_t direccion_logica;
    uint32_t tamanio;
} t_reserva_job;

typedef struct {
    char* identificador;
    int32_t socket_dispatch;
    int32_t socket_interrupt;
    bool ocupada;
    int32_t jid_ejecutando;
} t_cpu;

void* administrar_cpus_dispatch(void* arg);
void agregar_cpu_dispatch(int32_t* socket_ptr);
void* administrar_cpus_interrupt(void* arg);
void agregar_cpu_interrupt(int32_t* socket_ptr);

void* largo_plazo(void* arg);
void planificar_largo_plazo(void);
bool puede_ingresar_nuevo_job(void); //para el grado de mp
t_pcb* crear_proceso(char* path);

void* corto_plazo(void* arg);
void planificar_fifo_corto_plazo(void);
void planificar_rr_corto_plazo(void);
void planificar_hrrn_corto_plazo(void);
void crear_y_encolar_job_inicial(char* path);
void iniciar_modulo(char* path);

void pasar_a_new(t_pcb* job);
void pasar_a_ready(t_pcb* job);
void pasar_a_exec(t_pcb* job);
void pasar_a_blocked(t_pcb* job);
void pasar_a_exit(t_pcb* job, const char* motivo);
void destruir_job(t_pcb* job);

// Cierra un servicio o checkpoint de un Job en BLOCKED: deslockea (si usó memoria) y lo pasa a READY o EXIT
void finalizar_pedido_bloqueante(int32_t jid, const char* operacion, bool exito,
                                 const char* motivo_error, bool deslockear);

void registrar_alloc(t_pcb* job, uint32_t direccion_logica, uint32_t tamanio);
void registrar_free(t_pcb* job, uint32_t direccion_logica);

t_cpu* buscar_cpu_libre(void);
t_cpu* buscar_cpu_por_id(char* id);
t_cpu* buscar_cpu_por_socket_dispatch(int32_t socket);
t_pcb* buscar_job_en_exec(int32_t jid);
t_pcb* remover_job_de_exec(int32_t jid);

void enviar_dispatch(t_cpu* cpu, t_pcb* job);
void enviar_interrupt(t_cpu* cpu, int32_t jid, uint32_t nro_rafaga);
typedef struct {
    int32_t jid;
    uint32_t nro_rafaga;   // ráfaga a la que pertenece este quantum
    t_cpu* cpu;
    int32_t quantum_ms;
} t_args_quantum;

void* controlar_quantum(void* arg);
double calcular_hrrn(t_pcb* job);
bool hrrn_mayor_prioridad(void* a, void* b);
void actualizar_rafaga_estimada(t_pcb* job, uint64_t rafaga_real);
void despachar_job(t_cpu* cpu);
bool atender_respuesta_cpu(t_cpu* cpu);

#endif