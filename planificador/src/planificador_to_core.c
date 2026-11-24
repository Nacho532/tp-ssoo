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

static void quitar_cpu_de_lista(t_cpu* cpu) {
    sem_wait(&mutex_cpu_list);
    list_remove_element(cpu_list, cpu);
    sem_post(&mutex_cpu_list);
}

void* administrar_cpus_dispatch(void* arg) {
    while (inicio_modulo) {
        int32_t* socket_cpu = malloc(sizeof(int32_t));
        *socket_cpu = esperar_cliente(fd_escucha_dispatch);
        if (*socket_cpu == -1) {
            free(socket_cpu);
            continue;
        }
        pthread_t th;
        pthread_create(&th, NULL, (void*)agregar_cpu_dispatch, socket_cpu);
        pthread_detach(th);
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

    log_info(logger, "##Módulo: Core %s (Canal Dispatch)", identificador);
    enviar_handshake(socket, "PLANIFICADOR");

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

}

void* administrar_cpus_interrupt(void* arg) {
    while (inicio_modulo) {
        int32_t* socket_cpu = malloc(sizeof(int32_t));
        *socket_cpu = esperar_cliente(fd_escucha_interrupt);
        if (*socket_cpu == -1) {
            free(socket_cpu);
            continue;
        }
        pthread_t th;
        pthread_create(&th, NULL, (void*)agregar_cpu_interrupt, socket_cpu);
        pthread_detach(th);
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

    sem_wait(&mutex_cpu_list);
    t_cpu* cpu = buscar_cpu_por_id(identificador);
    if (cpu != NULL) {
        cpu->socket_interrupt = socket;
        log_debug(logger, "CPU INTERRUPT registrada: %s (fd=%d)", identificador, socket);
    } else {
        log_warning(logger, "Interrupt de %s llegó antes que dispatch.", identificador);
    }
    sem_post(&mutex_cpu_list);

    free(identificador);
}

bool atender_respuesta_cpu(t_cpu* cpu) {
    t_paquete* paquete = recibir_paquete(cpu->socket_dispatch);

    if (paquete == NULL) {
        log_warning(logger, "CORE: %s Desconectado.", cpu->identificador);

        int32_t jid = cpu->jid_ejecutando;

        if (jid != -1) {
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

                //si el core se desconectó, libero paginas que haya dejado lockeadas.
                //TODO: implementar esta funcion
                placa_deslockear_paginas(jid);
                pasar_a_ready(job);
            }

            cpu->ocupada = false;
            cpu->jid_ejecutando = -1;
        }

        // El Core se elimina siempre, aunque estuviera ocioso.
        quitar_cpu_de_lista(cpu);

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

            job->estadisticas->cantidad_syscalls++;

            switch (syscall) {
                case SC_INIT_JOB: {
                    int32_t largo_path = buffer_read_int32(paquete->buffer);
                    char* path = buffer_read_string(paquete->buffer, &largo_path);
                    t_pcb* nuevo_job = crear_proceso(path);
                    t_buffer* buffer_placa = buffer_create(sizeof(int32_t) * 2 + largo_path);
                    buffer_add_int32(buffer_placa, nuevo_job->JID);
                    buffer_add_int32(buffer_placa, largo_path);
                    buffer_add_string(buffer_placa, largo_path, path);

                    t_paquete* pedido_placa = crear_paquete(CREAR_JOB, buffer_placa);

                    sem_wait(&mutex_placa);
                    enviar_paquete(pedido_placa, socket_placa);
                    t_paquete* respuesta_placa = recibir_paquete(socket_placa);
                    sem_post(&mutex_placa);

                    if (respuesta_placa != NULL && respuesta_placa->codigo_operacion == OK) {
                        pasar_a_new(nuevo_job);

                        t_paquete* respuesta_core = crear_paquete(OK, buffer_create(0));
                        enviar_paquete(respuesta_core, cpu->socket_dispatch);
                    } else {
                        log_error(logger, "Placa no pudo crear el JID %d", nuevo_job->JID);

                        t_paquete* respuesta_core = crear_paquete(ERROR, buffer_create(0));
                        enviar_paquete(respuesta_core, cpu->socket_dispatch);

                        free(nuevo_job->path);
                        free(nuevo_job->contexto);
                        free(nuevo_job->estadisticas);
                        free(nuevo_job);
                    }

                    if (respuesta_placa != NULL) {
                        destruir_paquete(respuesta_placa);
                    }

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

            cpu->ocupada = false;
            cpu->jid_ejecutando = -1;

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
                    uint32_t numero_pagina =  (uint32_t)buffer_read_int32(paquete->buffer);
                    job->estadisticas->cantidad_page_faults++;
                    pasar_a_blocked(job);

                    t_buffer* buffer_placa = buffer_create(sizeof(int32_t) * 2);
                    buffer_add_int32(buffer_placa, jid);
                    buffer_add_int32(buffer_placa, numero_pagina);

                    t_paquete* pedido_placa = crear_paquete(LEER_PAGINA_COMPLETA, buffer_placa);

                    sem_wait(&mutex_placa);
                    enviar_paquete(pedido_placa, socket_placa);
                    t_paquete* respuesta_placa = recibir_paquete(socket_placa);
                    sem_post(&mutex_placa);

                    // La Placa responde LEER_PAGINA_COMPLETA con un bool (éxito de la carga).
                    bool pagina_cargada = false;
                    if (respuesta_placa != NULL) {
                        if (respuesta_placa->codigo_operacion == LEER_PAGINA_COMPLETA &&
                            respuesta_placa->buffer->size >= (int32_t)sizeof(bool)) {
                            pagina_cargada = buffer_read_bool(respuesta_placa->buffer);
                        }
                        destruir_paquete(respuesta_placa);
                    }

                    if (pagina_cargada) {
                        pasar_a_ready(job);
                    } else {
                        log_error(logger, "## (%d) La Placa no pudo cargar la página %u", jid, numero_pagina);
                        pasar_a_exit(job);
                        sem_post(&sem_corto_plazo);
                    }
                    break;
                }

                case SYSCALL_BLOQUEANTE: {
                    t_syscall syscall = (t_syscall)buffer_read_int32(paquete->buffer);
                    job->estadisticas->cantidad_syscalls++;
                    pasar_a_blocked(job);

                    switch (syscall) {
                        case SC_LOAD_BATCH:
                            loader_encolar(jid, paquete->buffer);
                            sem_post(&sem_corto_plazo);
                            break;

                        case SC_LABEL:
                            labeler_encolar(jid, paquete->buffer);
                            sem_post(&sem_corto_plazo);
                            break;

                        case SC_REPORT:
                            logger_encolar(jid, paquete->buffer);
                            sem_post(&sem_corto_plazo);
                            break;

                        case SC_SAVE_CHECKPOINT:
                            log_info(logger,"## (<JID: %d>) - Solicitó syscall: <SAVE_CHECKPOINT>",jid);
                            /*dejo comentado porque falta la implementacion del lado del storage y sino
                            va a romper todo, despues solo hay que descomentarla y sacar deslockear y 
                            pasar a ready, ya que lo hace el hilo mismo de la solicitud*/
                            //solicitud_checkpoint_encolar(jid,paquete->buffer);
                            placa_deslockear_paginas(jid);
                            pasar_a_ready(job);
                            break;

                        case SC_LOAD_CHECKPOINT:
                            log_info(logger,"## (<JID: %d>) - Solicitó syscall: <LOAD_CHECKPOINT>",jid);
                            //solicitud_checkpoint_encolar(jid,paquete->buffer);
                            placa_deslockear_paginas(jid);
                            pasar_a_ready(job);
                            break;

                        case SC_DELETE_CHECKPOINT:
                            log_info(logger,"## (<JID: %d>) - Solicitó syscall: <DELETE_CHECKPOINT>",jid);
                            //solicitud_checkpoint_encolar(jid,paquete->buffer);
                            pasar_a_ready(job);
                            break;

                        default:
                            log_error(logger,"Syscall bloqueante desconocida: %d",syscall);
                            pasar_a_exit(job);
                            sem_post(&sem_corto_plazo);
                            break;
                    }

                    break;
                }

                case FIN_JOB:
                    pasar_a_exit(job);
                    sem_post(&sem_corto_plazo);
                    break;
                default:
                    log_error(logger, "Motivo de devolución desconocido: %d", motivo);
                    pasar_a_exit(job);
                    sem_post(&sem_corto_plazo);
                    break;
            }
            break;
        }
        default:
            log_warning(logger,"Opcode no manejado desde Core: %s",op_code_to_string(paquete->codigo_operacion));
            break;
    }

    destruir_paquete(paquete);
    return true;
}


