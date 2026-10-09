#include "planificador_to_core.h"
#include "planificador.h"
#include <utils/paquete.h>
#include <utils/conexion.h>
#include <utils/buffer.h>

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
        log_error(logger, "Handshake DISPATCH fallido o OP_CODE incorrecto.");
        if (paquete) destruir_paquete(paquete);
        liberar_conexion(socket);
        return;
    }

    int32_t len = buffer_read_int32(paquete->buffer);
    char* identificador = buffer_read_string(paquete->buffer, &len);
    destruir_paquete(paquete);

    log_info(logger, "## Módulo: Core %s (Canal Dispatch)", identificador);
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
    if (paquete == NULL || paquete->codigo_operacion == HANDSHAKE_CORE_INTERRUPCION) {
        log_error(logger, "Handshake INTERRUPT fallido o OP_CODE incorrecto.");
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

    if (paquete == NULL || paquete->codigo_operacion == HANDSHAKE_CORE_INTERRUPCION) {
        log_warning(logger, "Core %s desconectado. Recuperando Job huérfano.", cpu->identificador);

        int32_t jid_huerfano = cpu->jid_ejecutando;
        if (jid_huerfano != -1) {
            sem_wait(&mutex_exec);
            t_pcb* job = remover_job_de_exec(jid_huerfano);
            sem_post(&mutex_exec);

            if (job != NULL) {
                if (job->cpu_id) { free(job->cpu_id); job->cpu_id = NULL; }
                pasar_a_ready(job);
                log_info(logger, "## (%d) Devuelto a READY por desconexión del Core", jid_huerfano);
            }
        }

        cpu->ocupada = false;
        cpu->jid_ejecutando = -1;

        sem_wait(&mutex_cpu_list);
        list_remove_element(cpu_list, cpu);
        sem_post(&mutex_cpu_list);

        sem_post(&sem_corto_plazo);

        if (paquete) destruir_paquete(paquete);
        return false;
    }

    switch (paquete->codigo_operacion) {

        case COOP_INTERRUPCION: {
            int32_t jid = buffer_read_int32(paquete->buffer);
            t_contexto* ctx = malloc(sizeof(t_contexto));
            buffer_read(paquete->buffer, ctx, sizeof(t_contexto));

            sem_wait(&mutex_exec);
            t_pcb* job = remover_job_de_exec(jid);
            sem_post(&mutex_exec);

            if (job != NULL) {
                //HRRN: actualizar rafaga estimada
                if (job->rafaga_actual) {
                    uint64_t rafaga_real = temporal_gettime(job->rafaga_actual);
                    temporal_stop(job->rafaga_actual);
                    actualizar_rafaga_estimada(job, rafaga_real);
                }

                memcpy(job->contexto, ctx, sizeof(t_contexto));
                job->pc = ctx->pc;

                cpu->ocupada = false;
                cpu->jid_ejecutando = -1;
                if (job->cpu_id) { free(job->cpu_id); job->cpu_id = NULL; }

                pasar_a_ready(job);
            }
            free(ctx);
            break;
        }

        case COOP_SYSCALL: {
            int32_t jid = buffer_read_int32(paquete->buffer);
            int32_t nombre_len = buffer_read_int32(paquete->buffer);
            char* nombre = buffer_read_string(paquete->buffer, &nombre_len);

            log_info(logger, "## (%d) - Solicitó syscall: %s", jid, nombre);

            sem_wait(&mutex_exec);
            t_pcb* job = buscar_job_en_exec(jid);
            sem_post(&mutex_exec);

            if (job == NULL) {
                log_error(logger, "Syscall de JID %d que no está en EXEC.", jid);
                free(nombre);
                break;
            }

            job->estadisticas->cantidad_syscalls++;

            if (string_equals_ignore_case(nombre, "INIT_JOB")) {
                
                int32_t path_len = buffer_read_int32(paquete->buffer);
                char* path = buffer_read_string(paquete->buffer, &path_len);

                t_pcb* nuevo = crear_proceso(path);
                enviar_crear_job_a_placa(nuevo->JID, path);
                pasar_a_new(nuevo);

                // Responder OK al Core
                t_buffer* buf = buffer_create(sizeof(bool));
                buffer_add_bool(buf, true);
                t_paquete* resp = crear_paquete(OK, buf);
                enviar_paquete(resp, cpu->socket_dispatch);

                // No bloqueante: el Job sigue en EXEC, la CPU sigue ocupada.
                // Relanzar atender_respuesta_cpu para seguir escuchando.
                pthread_t th;
                pthread_create(&th, NULL, (void*)atender_respuesta_cpu, cpu);
                pthread_detach(th);

                free(path);
            }
            else if (string_equals_ignore_case(nombre, "EXIT")) {
                sem_wait(&mutex_exec);
                list_remove_element(cola_exec, job);
                sem_post(&mutex_exec);
                cpu->ocupada = false;
                cpu->jid_ejecutando = -1;
                if (job->cpu_id) { free(job->cpu_id); job->cpu_id = NULL; }

                pasar_a_exit(job);

                // Liberar job
                free(job->path);
                free(job->contexto);
                free(job->estadisticas);
                free(job);

                sem_post(&sem_corto_plazo);
            }
            else {
                //syscall bloqueante (LOAD_BATCH, LABEL, REPORT, etc.)
                sem_wait(&mutex_exec);
                list_remove_element(cola_exec, job);
                sem_post(&mutex_exec);
                cpu->ocupada = false;
                cpu->jid_ejecutando = -1;
                if (job->cpu_id) { free(job->cpu_id); job->cpu_id = NULL; }

                //HRRN: actualizar ráfaga estimada
                if (job->rafaga_actual) {
                    uint64_t rafaga_real = temporal_gettime(job->rafaga_actual);
                    temporal_stop(job->rafaga_actual);
                    actualizar_rafaga_estimada(job, rafaga_real);
                }

                pasar_a_blocked(job);
                sem_post(&sem_corto_plazo);
            }

            free(nombre);
            break;
        }

        case ACTUALIZAR_CONTEXTO: {
            int32_t jid = buffer_read_int32(paquete->buffer);

            sem_wait(&mutex_exec);
            t_pcb* job = remover_job_de_exec(jid);
            sem_post(&mutex_exec);

            if (job != NULL) {
                job->estadisticas->cantidad_page_faults++;

                cpu->ocupada = false;
                cpu->jid_ejecutando = -1;
                if (job->cpu_id) { free(job->cpu_id); job->cpu_id = NULL; }

                // HRRN
                if (job->rafaga_actual) {
                    uint64_t rafaga_real = temporal_gettime(job->rafaga_actual);
                    temporal_stop(job->rafaga_actual);
                    actualizar_rafaga_estimada(job, rafaga_real);
                }

                pasar_a_blocked(job);

                //TODO: hay que hacer la parte donde la placa pide la carga de la pagina,
                //cuando la placa responda con eso, el JOB vuuelve a READY.

                sem_post(&sem_corto_plazo);
            }
            break;
        }

        default:
            log_warning(logger, "OP_CODE no manejado: %s", op_code_to_string(paquete->codigo_operacion));
            break;
    }

    destruir_paquete(paquete);
    return true;
}