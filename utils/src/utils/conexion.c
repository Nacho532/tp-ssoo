#include "conexion.h"
#include <poll.h>
extern t_log *logger;

typedef struct t_socket_controlado {
    int fd;
    struct t_socket_controlado* siguiente;
} t_socket_controlado;

typedef struct {
    t_rutina_hilo rutina;
    void* argumento;
} t_argumento_hilo;

static volatile sig_atomic_t cierre_pedido = 0;
static pthread_mutex_t mutex_control = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t condicion_hilos = PTHREAD_COND_INITIALIZER;
static t_socket_controlado* sockets_controlados = NULL;
static size_t hilos_activos = 0;

static void capturar_senal_cierre(int senal) {
    (void)senal;
    cierre_pedido = 1;
}

bool instalar_manejador_cierre(void) {
    struct sigaction accion = {0};
    accion.sa_handler = capturar_senal_cierre;
    sigemptyset(&accion.sa_mask);
    return sigaction(SIGINT, &accion, NULL) == 0 &&
           sigaction(SIGTERM, &accion, NULL) == 0;
}

bool cierre_solicitado(void) {
    return cierre_pedido != 0;
}

static void* ejecutar_hilo_controlado(void* argumento) {
    t_argumento_hilo* args = argumento;
    t_rutina_hilo rutina = args->rutina;
    void* rutina_argumento = args->argumento;
    free(args);

    void* resultado = rutina(rutina_argumento);

    pthread_mutex_lock(&mutex_control);
    hilos_activos--;
    pthread_cond_broadcast(&condicion_hilos);
    pthread_mutex_unlock(&mutex_control);
    return resultado;
}

bool crear_hilo_controlado(t_rutina_hilo rutina, void* argumento) {
    if (rutina == NULL) return false;
    t_argumento_hilo* args = malloc(sizeof(t_argumento_hilo));
    if (args == NULL) return false;
    args->rutina = rutina;
    args->argumento = argumento;

    sigset_t senales_cierre;
    sigset_t mascara_anterior;
    sigemptyset(&senales_cierre);
    sigaddset(&senales_cierre, SIGINT);
    sigaddset(&senales_cierre, SIGTERM);
    if (pthread_sigmask(SIG_BLOCK, &senales_cierre, &mascara_anterior) != 0) {
        free(args);
        return false;
    }

    pthread_attr_t atributos;
    int error = pthread_attr_init(&atributos);
    if (error != 0) {
        pthread_sigmask(SIG_SETMASK, &mascara_anterior, NULL);
        free(args);
        return false;
    }
    error = pthread_attr_setdetachstate(&atributos, PTHREAD_CREATE_DETACHED);
    if (error != 0) {
        pthread_attr_destroy(&atributos);
        pthread_sigmask(SIG_SETMASK, &mascara_anterior, NULL);
        free(args);
        return false;
    }

    pthread_mutex_lock(&mutex_control);
    hilos_activos++;
    pthread_mutex_unlock(&mutex_control);
    pthread_t hilo;
    error = pthread_create(&hilo, &atributos, ejecutar_hilo_controlado, args);
    pthread_attr_destroy(&atributos);
    if (error != 0) {
        pthread_mutex_lock(&mutex_control);
        hilos_activos--;
        pthread_cond_broadcast(&condicion_hilos);
        pthread_mutex_unlock(&mutex_control);
        free(args);
    }
    pthread_sigmask(SIG_SETMASK, &mascara_anterior, NULL);
    return error == 0;
}

void esperar_hilos_controlados(void) {
    pthread_mutex_lock(&mutex_control);
    while (hilos_activos != 0)
        pthread_cond_wait(&condicion_hilos, &mutex_control);
    pthread_mutex_unlock(&mutex_control);
}

bool registrar_socket_controlado(int socket_fd) {
    if (socket_fd < 0) return false;
    t_socket_controlado* nodo = malloc(sizeof(t_socket_controlado));
    if (nodo == NULL) return false;
    nodo->fd = socket_fd;
    pthread_mutex_lock(&mutex_control);
    nodo->siguiente = sockets_controlados;
    sockets_controlados = nodo;
    pthread_mutex_unlock(&mutex_control);
    return true;
}

void desregistrar_socket_controlado(int socket_fd) {
    pthread_mutex_lock(&mutex_control);
    t_socket_controlado** actual = &sockets_controlados;
    while (*actual != NULL) {
        if ((*actual)->fd == socket_fd) {
            t_socket_controlado* removido = *actual;
            *actual = removido->siguiente;
            free(removido);
            break;
        }
        actual = &(*actual)->siguiente;
    }
    pthread_mutex_unlock(&mutex_control);
}

void interrumpir_sockets_controlados(void) {
    pthread_mutex_lock(&mutex_control);
    for (t_socket_controlado* socket = sockets_controlados;
         socket != NULL; socket = socket->siguiente)
        shutdown(socket->fd, SHUT_RDWR);
    pthread_mutex_unlock(&mutex_control);
}

void finalizar_control_hilos(void) {
    esperar_hilos_controlados();
    pthread_mutex_lock(&mutex_control);
    while (sockets_controlados != NULL) {
        t_socket_controlado* socket = sockets_controlados;
        sockets_controlados = socket->siguiente;
        shutdown(socket->fd, SHUT_RDWR);
        close(socket->fd);
        free(socket);
    }
    pthread_mutex_unlock(&mutex_control);
}


int enviar_todo(int socket, void* buffer, int tamanio) {
    int enviados = 0;
    int resultado;

    while(enviados < tamanio) {
        resultado = send(socket, (char*)buffer + enviados, tamanio - enviados, MSG_NOSIGNAL);

        if(resultado <= 0) {
            return -1;
        }

        enviados += resultado;
    }
    return enviados;
}

int recibir_todo(int socket, void* buffer, int tamanio) {
    int recibidos = 0;
    int resultado;

    while(recibidos < tamanio) {
        resultado = recv(socket, (char*)buffer + recibidos, tamanio - recibidos, 0);

        if(resultado == 0) {
        return 0;
        }           

        if(resultado == -1) {
        return -1;
        }

        recibidos += resultado;
    }

    return recibidos;
}

int32_t crear_socket_cliente(char *ip, char* port) {
    int32_t err;
    struct addrinfo hints, *server_info;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    err = getaddrinfo(ip, port, &hints, &server_info);
    if(err != 0) {
        log_error(logger, "Error al conseguir información de la dirección, codigo de error: %s", gai_strerror(err));
        abort();
    }
    int fd_conexion = socket(server_info->ai_family,
                            server_info->ai_socktype,
                            server_info->ai_protocol);

    if(fd_conexion == -1) {
        log_error(logger, "Error al crear el socket: %s", strerror(errno));
        abort();
    }

	err = connect(fd_conexion, server_info->ai_addr, server_info->ai_addrlen);

    if (err == -1) {
        log_error(logger, "Error al crear la conexion: %s", strerror(errno));
        abort();
    } 
    log_debug(logger, "Conexion creada con exito.");
    freeaddrinfo(server_info);
	return fd_conexion;
}

int32_t iniciar_servidor(char* puerto) {
    int socket_servidor;
    int err;
    struct addrinfo hints, *servinfo;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;

    err = getaddrinfo(NULL, puerto, &hints, &servinfo);
    if(err != 0) {
        log_error(logger, "Error al conseguir información de la dirección, codigo de error: %s", gai_strerror(err));
        abort();
    }

    // Creamos el socket de escucha del servidor
    socket_servidor = socket(servinfo->ai_family,
                            servinfo->ai_socktype,
                            servinfo->ai_protocol);
    if(socket_servidor == -1) {
        log_error(logger, "Error al crear el socket: %s", strerror(errno));
        abort();
    }
    // Asociamos el socket a un puerto
    err = setsockopt(socket_servidor, SOL_SOCKET, SO_REUSEPORT, &(int){1}, sizeof(int));
    if (err == -1) {
        log_error(logger, "Error al liberar el puerto: %s", strerror(errno));
        abort();
    } 
    // Escuchamos las conexiones entrantes
    err = bind(socket_servidor, servinfo->ai_addr, servinfo->ai_addrlen);
    if (err == -1) {
        log_error(logger, "Error al bindear el puerto al socket: %s", strerror(errno));
        abort();
    } 

    err = listen(socket_servidor, SOMAXCONN);
    freeaddrinfo(servinfo);
    log_trace(logger, "Listo para escuchar a mi cliente");

    return socket_servidor;
}

int32_t esperar_cliente(int32_t socket_servidor)
{
    struct pollfd descriptor = { .fd = socket_servidor, .events = POLLIN };
    int listo = poll(&descriptor, 1, 250);
    if (listo == 0 || (listo < 0 && errno == EINTR) || cierre_solicitado())
        return -1;
    if (listo < 0) {
        log_warning(logger, "Error al esperar un cliente: %s", strerror(errno));
        return -1;
    }

    int32_t socket_cliente = accept(socket_servidor, NULL, NULL);
    if (socket_cliente == -1) {
        if (errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK)
            log_warning(logger, "Error al aceptar a un cliente: %s", strerror(errno));
        return -1;
    }
    log_debug(logger, "Se conecto un cliente.");
    log_debug(logger, "SOCKET CLIENTE: %d", socket_cliente);
    return socket_cliente;
}

uint8_t recibir_operacion(int32_t socket_cliente)
{
    uint8_t cod_op = (uint8_t)-1;
    int32_t err;
    err = recibir_todo(socket_cliente,&cod_op,sizeof(uint8_t));
    if (err == 0) {
        log_debug(logger, "Conexion cerrada por el cliente al recibir codigo de operacion.");
        return (uint8_t)-1;
    }
    if (err == -1) {
        if (cierre_solicitado() && errno == EINTR)
            return (uint8_t)-1;
        log_error(logger, "Error al recibir codigo de operación: %s", strerror(errno));
        return (uint8_t)-1;
    }
    return cod_op;
}

void liberar_conexion(int32_t socket_cliente)
{
    desregistrar_socket_controlado(socket_cliente);
    close(socket_cliente);
}