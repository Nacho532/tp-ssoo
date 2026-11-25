#include "planificador_to_core.h"
#include "loader_service.h"
#include "labeler_service.h"
#include "logger_service.h"
#include "checkpoint.h"
#include "planificador.h"
#include <utils/paquete.h>
#include <utils/conexion.h>
#include <utils/buffer.h>

static void guardar_contexto_job(t_pcb* job, t_registros* regs) {
    job->contexto->pc = regs->PC;

    job->contexto->p0 = regs->P0;
    job->contexto->p1 = regs->P1;
    job->contexto->p2 = regs->P2;
    job->contexto->p3 = regs->P3;
    job->contexto->p4 = regs->P4;
    job->contexto->p5 = regs->P5;

    job->contexto->ax = regs->AX;
    job->contexto->bx = regs->BX;
    job->contexto->cx = regs->CX;
    job->contexto->dx = regs->DX;

    job->contexto->e1 = regs->E1;
    job->contexto->e2 = regs->E2;
    job->contexto->e3 = regs->E3;

    job->pc = regs->PC;
}

static void marcar_cpu_libre(t_cpu* cpu) {
    sem_wait(&mutex_cpu_list);
    cpu->ocupada = false;
    cpu->jid_ejecutando = -1;
    sem_post(&mutex_cpu_list);
    sem_post(&sem_corto_plazo);
}

static const char* nombre_syscall(t_syscall syscall) {
    switch (syscall) {
        case SC_INIT_JOB:          return "INIT_JOB";
        case SC_ALLOC:             return "ALLOC";
        case SC_FREE:              return "FREE";
        case SC_LOAD_BATCH:        return "LOAD_BATCH";
        case SC_LABEL:             return "LABEL";
        case SC_REPORT:            return "REPORT";
        case SC_SAVE_CHECKPOINT:   return "SAVE_CHECKPOINT";
        case SC_LOAD_CHECKPOINT:   return "LOAD_CHECKPOINT";
        case SC_DELETE_CHECKPOINT: return "DELETE_CHECKPOINT";
        default:                   return "DESCONOCIDA";
    }
}

static void registrar_syscall(t_pcb* job, const char* nombre) {
    job->estadisticas->cantidad_syscalls++;
    log_info(logger, "## (%d) - Solicitó syscall: %s", job->JID, nombre);
}

typedef struct {
    t_pcb* job;
    uint32_t pagina;
} t_args_page_fault;

// En un hilo aparte para no frenar la atención del Core mientras la Placa carga la página
static void* atender_page_fault(void* arg) {
    t_args_page_fault* args = arg;
    t_pcb* job = args->job;
    uint32_t pagina = args->pagina;
    free(args);

    if (placa_cargar_pagina(job->JID, pagina)) {
        pasar_a_ready(job);
    } else {
        log_error(logger, "## (%d) La Placa no pudo cargar la página %u", job->JID, pagina);
        pasar_a_exit(job, "ERROR_PAGE_FAULT");
    }
    return NULL;
}

static void* atender_core_dispatch(void* arg) {
    agregar_cpu_dispatch(arg);
    return NULL;
}

static void* atender_core_interrupt(void* arg) {
    agregar_cpu_interrupt(arg);
    return NULL;
}

void* administrar_cpus_dispatch(void* arg) {
    (void)arg;
    while (inicio_modulo) {
        if (cierre_solicitado()) break;
        int32_t* socket_cpu = malloc(sizeof(int32_t));
        if (socket_cpu == NULL) {
            log_error(logger, "No se pudo reservar el argumento para aceptar un Core DISPATCH");
            continue;
        }
        *socket_cpu = esperar_cliente(fd_escucha_dispatch);
        if (*socket_cpu == -1) {
            free(socket_cpu);
            continue;
        }
        if (!inicio_modulo || cierre_solicitado()) {
            liberar_conexion(*socket_cpu);
            free(socket_cpu);
            break;
        }
        if (!registrar_socket_controlado(*socket_cpu)) {
            log_error(logger, "No se pudo registrar el socket DISPATCH del Core");
            liberar_conexion(*socket_cpu);
            free(socket_cpu);
            continue;
        }
        if (!crear_hilo_controlado(atender_core_dispatch, socket_cpu)) {
            log_error(logger, "No se pudo crear el hilo DISPATCH del Core");
            liberar_conexion(*socket_cpu);
            free(socket_cpu);
        }
    }
    return NULL;
}

void agregar_cpu_dispatch(int32_t* socket_ptr) {
    int32_t socket = *socket_ptr;
    free(socket_ptr);

    t_paquete* paquete = recibir_paquete(socket);
    if (paquete == NULL || paquete->codigo_operacion != HANDSHAKE_CORE_DISPATCH) {
        log_error(logger, "Handshake DISPATCH fallido o codigo de operacion incorrecto.");
        if (paquete) destruir_paquete(paquete);
        liberar_conexion(socket);
        return;
    }

    int32_t len = buffer_read_int32(paquete->buffer);
    char* identificador = buffer_read_string(paquete->buffer, &len);
    destruir_paquete(paquete);

    log_info(logger, "## Módulo: Core %s (Canal Dispatch)", identificador);
    sem_wait(&mutex_cpu_list);

    t_cpu* cpu = buscar_cpu_por_id(identificador);
    if (cpu == NULL) {
        cpu = malloc(sizeof(t_cpu));
        cpu->identificador = strdup(identificador);
        cpu->socket_dispatch = socket;
        cpu->socket_interrupt = -1;
        cpu->ocupada = false;
        cpu->jid_ejecutando = -1;
        list_add(cpu_list, cpu);
    } else {
        cpu->socket_dispatch = socket;
        log_warning(logger, "CPU %s ya estaba registrada. Se actualiza socket_dispatch.", identificador);
    }

    // Se responde con el Core ya registrado (el canal de interrupciones se conecta al recibir esto)
    // y con el mutex tomado, para que no le llegue un DISPATCH antes que el handshake
    enviar_handshake(socket, "PLANIFICADOR");

    sem_post(&mutex_cpu_list);

    log_debug(logger, "CPU  registrada: %s (fd=%d)", identificador, socket);

    //hay una nueva CPU, levanto el corrto plazoo
    sem_post(&sem_corto_plazo);
    free(identificador);

    // Bucle para escuchar indefinidamente a esta CPU
    while (1) {
        bool sigue_conectado = atender_respuesta_cpu(cpu);
        if (!sigue_conectado) {
            break; 
        }
    }
    free(cpu->identificador);
    free(cpu);
}

void* administrar_cpus_interrupt(void* arg) {
    (void)arg;
    while (inicio_modulo) {
        if (cierre_solicitado()) break;
        int32_t* socket_cpu = malloc(sizeof(int32_t));
        if (socket_cpu == NULL) {
            log_error(logger, "No se pudo reservar el argumento para aceptar un Core INTERRUPT");
            continue;
        }
        *socket_cpu = esperar_cliente(fd_escucha_interrupt);
        if (*socket_cpu == -1) {
            free(socket_cpu);
            continue;
        }
        if (!inicio_modulo || cierre_solicitado()) {
            liberar_conexion(*socket_cpu);
            free(socket_cpu);
            break;
        }
        if (!registrar_socket_controlado(*socket_cpu)) {
            log_error(logger, "No se pudo registrar el socket INTERRUPT del Core");
            liberar_conexion(*socket_cpu);
            free(socket_cpu);
            continue;
        }
        if (!crear_hilo_controlado(atender_core_interrupt, socket_cpu)) {
            log_error(logger, "No se pudo crear el hilo INTERRUPT del Core");
            liberar_conexion(*socket_cpu);
            free(socket_cpu);
        }
    }
    return NULL;
}

void agregar_cpu_interrupt(int32_t* socket_ptr) {
    int32_t socket = *socket_ptr;
    free(socket_ptr);

    t_paquete* paquete = recibir_paquete(socket);
    if (paquete == NULL || paquete->codigo_operacion != HANDSHAKE_CORE_INTERRUPCION) {
        log_error(logger, "Handshake INTERRUPT fallido o codigo de operacion incorrecto.");
        if (paquete) destruir_paquete(paquete);
        liberar_conexion(socket);
        return;
    }

    int32_t len = buffer_read_int32(paquete->buffer);
    char* identificador = buffer_read_string(paquete->buffer, &len);
    destruir_paquete(paquete);

    log_info(logger, "## Módulo: Core %s (Canal Interrupt)", identificador);

    bool asociado = false;
    sem_wait(&mutex_cpu_list);
    t_cpu* cpu = buscar_cpu_por_id(identificador);
    if (cpu != NULL) {
        cpu->socket_interrupt = socket;
        asociado = true;
        log_debug(logger, "CPU INTERRUPT registrada: %s (fd=%d)", identificador, socket);
    } else {
        log_warning(logger, "Interrupt de %s llegó antes que dispatch.", identificador);
    }
    sem_post(&mutex_cpu_list);

    free(identificador);
    if (!asociado) liberar_conexion(socket);
}

bool atender_respuesta_cpu(t_cpu* cpu) {
    t_paquete* paquete = recibir_paquete(cpu->socket_dispatch);

    if (paquete == NULL) {
        if (inicio_modulo)
            log_warning(logger, "CORE: %s Desconectado.", cpu->identificador);

        // El Core se elimina siempre, aunque estuviera ocioso
        sem_wait(&mutex_cpu_list);
        int32_t jid = cpu->jid_ejecutando;
        cpu->ocupada = false;
        cpu->jid_ejecutando = -1;
        list_remove_element(cpu_list, cpu);
        sem_post(&mutex_cpu_list);

        if (jid != -1 && inicio_modulo) {
            sem_wait(&mutex_exec);
            t_pcb* job = remover_job_de_exec(jid);
            sem_post(&mutex_exec);

            if (job != NULL) {
                if (job->cpu_id != NULL) {
                    free(job->cpu_id);
                    job->cpu_id = NULL;
                }
                if (job->rafaga_actual != NULL) {
                    uint64_t rafaga_real = temporal_gettime(job->rafaga_actual);
                    temporal_stop(job->rafaga_actual);
                    temporal_destroy(job->rafaga_actual);
                    job->rafaga_actual = NULL;
                    actualizar_rafaga_estimada(job, rafaga_real);
                }

                // Libera las páginas que el Core haya dejado lockeadas
                if (placa_deslockear_paginas(jid))
                    log_info(logger, "## (%d) - Deslockeo de páginas", jid);
                pasar_a_ready(job);
            }
        }

        int socket_dispatch = cpu->socket_dispatch;
        int socket_interrupt = cpu->socket_interrupt;
        cpu->socket_dispatch = -1;
        cpu->socket_interrupt = -1;
        if (socket_dispatch != -1) liberar_conexion(socket_dispatch);
        if (socket_interrupt != -1) liberar_conexion(socket_interrupt);

        return false;
    }

    switch(paquete->codigo_operacion){

        case SYSCALL: {
            int32_t jid = buffer_read_int32(paquete->buffer);
            t_syscall syscall = (t_syscall)buffer_read_int32(paquete->buffer);

            sem_wait(&mutex_exec);
            t_pcb* job = buscar_job_en_exec(jid);
            sem_post(&mutex_exec);

            if (job == NULL || cpu->jid_ejecutando != jid) {
                log_error(logger, "SYSCALL recibida para un JID que no está en EXEC: %d", jid);

                t_paquete* respuesta = crear_paquete(ERROR, buffer_create(0));
                enviar_paquete(respuesta, cpu->socket_dispatch);
                break;
            }

            registrar_syscall(job, nombre_syscall(syscall));

            switch (syscall) {
                case SC_INIT_JOB: {
                    int32_t largo_path = buffer_read_int32(paquete->buffer);
                    char* path = buffer_read_string(paquete->buffer, &largo_path);
                    t_pcb* nuevo_job = crear_proceso(path);
                    bool creado = placa_crear_job(nuevo_job->JID, path);

                    if (creado) {
                        pasar_a_new(nuevo_job);
                    } else {
                        log_error(logger, "Placa no pudo crear el JID %d", nuevo_job->JID);
                        destruir_job(nuevo_job);
                    }

                    t_paquete* respuesta_core = crear_paquete(creado ? OK : ERROR, buffer_create(0));
                    enviar_paquete(respuesta_core, cpu->socket_dispatch);

                    free(path);
                    break;
                }

                case SC_ALLOC: {
                    int32_t tamanio = buffer_read_int32(paquete->buffer);
                    t_buffer* buffer_placa = buffer_create(sizeof(int32_t) * 2);
                    buffer_add_int32(buffer_placa, jid);
                    buffer_add_int32(buffer_placa, tamanio);

                    t_paquete* pedido_placa = crear_paquete(CONSULTA_MEMORIA_PROCESO, buffer_placa);

                    sem_wait(&mutex_placa);
                    enviar_paquete(pedido_placa, socket_placa);
                    t_paquete* respuesta_placa = recibir_paquete(socket_placa);
                    sem_post(&mutex_placa);

                    if (respuesta_placa != NULL &&respuesta_placa->codigo_operacion ==  CONSULTA_MEMORIA_PROCESO) {
                        int32_t direccion_logica = buffer_read_int32(respuesta_placa->buffer);
                        destruir_paquete(respuesta_placa);
                        if (direccion_logica >= 0) {
                            registrar_alloc(job, (uint32_t)direccion_logica, (uint32_t)tamanio);
                            t_buffer* buffer_core = buffer_create(sizeof(int32_t));
                            buffer_add_int32(buffer_core, direccion_logica);
                            t_paquete* respuesta_core = crear_paquete(OK, buffer_core);
                            enviar_paquete(respuesta_core, cpu->socket_dispatch);
                        } else {
                            t_paquete* respuesta_core = crear_paquete(ERROR, buffer_create(0));
                            enviar_paquete(respuesta_core, cpu->socket_dispatch);
                        }
                    } else {
                        if (respuesta_placa != NULL) {
                            destruir_paquete(respuesta_placa);
                        }
                        t_paquete* respuesta_core = crear_paquete(ERROR, buffer_create(0));
                        enviar_paquete(respuesta_core, cpu->socket_dispatch);
                    }
                    break;
                }

                case SC_FREE: {
                    uint32_t direccion_logica = (uint32_t)buffer_read_int32(paquete->buffer);
                    bool liberado = placa_liberar_memoria(jid, direccion_logica);
                    if (liberado) registrar_free(job, direccion_logica);

                    t_paquete* respuesta_core = crear_paquete(liberado ? OK : ERROR, buffer_create(0));
                    enviar_paquete(respuesta_core, cpu->socket_dispatch);
                    break;
                }
                default: {
                    log_error(logger, "SYSCALL no bloqueante desconocida: %d", syscall);
                    t_paquete* respuesta_core = crear_paquete(ERROR, buffer_create(0));
                    enviar_paquete(respuesta_core, cpu->socket_dispatch);
                    break;
                }
            }
            break;
        }
        case ACTUALIZAR_CONTEXTO: {
            int32_t jid = buffer_read_int32(paquete->buffer);
            t_motivo_devolucion motivo = (t_motivo_devolucion)buffer_read_int32(paquete->buffer);

            t_registros* regs = desempaquetar_registros(paquete->buffer);

            sem_wait(&mutex_exec);
            t_pcb* job = remover_job_de_exec(jid);
            sem_post(&mutex_exec);

            if (job == NULL) {
                log_error(logger, "Contexto recibido para un JID que no está en EXEC: %d", jid);
                free(regs);
                break;
            }
            guardar_contexto_job(job, regs);
            free(regs);

            if (job->cpu_id != NULL) {
                free(job->cpu_id);
                job->cpu_id = NULL;
            }

            if (job->rafaga_actual != NULL) {
                uint64_t rafaga_real = temporal_gettime(job->rafaga_actual);
                temporal_stop(job->rafaga_actual);
                actualizar_rafaga_estimada(job, rafaga_real);
            }

            switch (motivo) {
                case INTERRUPCION:
                    log_info(logger, "## (%d) - Desalojado por fin de quantum", jid);
                    pasar_a_ready(job);
                    break;

                case FIN_QUANTUM:
                    pasar_a_ready(job);
                    break;

                case PAGE_FAULT: {
                    t_args_page_fault* args = malloc(sizeof(t_args_page_fault));
                    if (args == NULL) {
                        pasar_a_exit(job, "ERROR_PAGE_FAULT");
                        break;
                    }
                    args->job = job;
                    args->pagina = (uint32_t)buffer_read_int32(paquete->buffer);
                    job->estadisticas->cantidad_page_faults++;
                    pasar_a_blocked(job);

                    if (!crear_hilo_controlado(atender_page_fault, args)) {
                        log_error(logger, "No se pudo iniciar el hilo para cargar la página");
                        free(args);
                        pasar_a_exit(job, "ERROR_PAGE_FAULT");
                    }
                    break;
                }

                case SYSCALL_BLOQUEANTE: {
                    t_syscall syscall = (t_syscall)buffer_read_int32(paquete->buffer);
                    registrar_syscall(job, nombre_syscall(syscall));
                    pasar_a_blocked(job);

                    // Una vez encolado el pedido, el Job pasa a ser responsabilidad de ese hilo
                    switch (syscall) {
                        case SC_LOAD_BATCH:
                            loader_encolar(jid, paquete->buffer);
                            break;

                        case SC_LABEL:
                            labeler_encolar(jid, paquete->buffer);
                            break;

                        case SC_REPORT:
                            logger_encolar(jid, paquete->buffer);
                            break;

                        case SC_SAVE_CHECKPOINT:
                        case SC_LOAD_CHECKPOINT:
                        case SC_DELETE_CHECKPOINT:
                            checkpoint_encolar(jid, syscall, paquete->buffer);
                            break;

                        default:
                            log_error(logger,"Syscall bloqueante desconocida: %d",syscall);
                            pasar_a_exit(job, "ERROR_SYSCALL");
                            break;
                    }

                    break;
                }

                case FIN_JOB: {
                    t_motivo_fin motivo_fin = (t_motivo_fin)buffer_read_int32(paquete->buffer);
                    if (motivo_fin == FIN_POR_EXIT) registrar_syscall(job, "EXIT");
                    pasar_a_exit(job, motivo_fin_to_string(motivo_fin));
                    break;
                }

                default:
                    log_error(logger, "Motivo de devolución desconocido: %d", motivo);
                    pasar_a_exit(job, "MOTIVO_DESCONOCIDO");
                    break;
            }

            // Recién ahora que el Job cambió de estado se libera el Core y se replanifica
            marcar_cpu_libre(cpu);
            break;
        }
        default:
            log_warning(logger,"Opcode no manejado desde Core: %s",op_code_to_string(paquete->codigo_operacion));
            break;
    }

    destruir_paquete(paquete);
    return true;
}
