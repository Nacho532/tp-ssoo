#!/bin/bash

# Uso: ./preparar_escenarios.sh [IP_PLANIFICADOR] [IP_PLACA] [IP_STORAGE] [--limpiar-runtime]
# Ejemplo local (1 PC): ./preparar_escenarios.sh
# Ejemplo distribuido (3 PCs): ./preparar_escenarios.sh 192.168.0.10 192.168.0.11 192.168.0.12 --limpiar-runtime

IP_PLANIF=${1:-"127.0.0.1"}
IP_PLACA=${2:-"127.0.0.1"}
IP_STORAGE=${3:-"127.0.0.1"}
LIMPIAR=$4

ESCENARIOS_DIR="./escenarios"
RUNTIME_DIR="./runtime"

if [ ! -d "$ESCENARIOS_DIR" ]; then
    echo "Error: No se encuentra la carpeta $ESCENARIOS_DIR."
    echo "Asegurate de ejecutar este script parado dentro de entrenados-pruebas/entregas_finales/"
    exit 1
fi

# Función helper para modificar o agregar una clave=valor en un archivo .config
set_config() {
    local file=$1
    local key=$2
    local value=$3
    if grep -q "^${key}=" "$file"; then
        sed -i "s|^${key}=.*|${key}=${value}|" "$file"
    else
        echo "${key}=${value}" >> "$file"
    fi
}

echo "Actualizando configuraciones en $ESCENARIOS_DIR..."
echo " -> IP Planificador: $IP_PLANIF"
echo " -> IP Placa:        $IP_PLACA"
echo " -> IP Storage:      $IP_STORAGE"

# Recorre todos los archivos .config dentro de escenarios/ y sus subcarpetas
find "$ESCENARIOS_DIR" -type f -name "*.config" | while read -r cfg; do
    # 1. Forzar LOG_LEVEL=INFO en todos los módulos
    set_config "$cfg" "LOG_LEVEL" "INFO"

    # 2. Actualizar IPs según las claves que tenga cada archivo
    if grep -q "^IP_PLANIFICADOR=" "$cfg"; then
        set_config "$cfg" "IP_PLANIFICADOR" "$IP_PLANIF"
    fi
    if grep -q "^IP_PLACA=" "$cfg"; then
        set_config "$cfg" "IP_PLACA" "$IP_PLACA"
    fi
    if grep -q "^IP_STORAGE=" "$cfg"; then
        set_config "$cfg" "IP_STORAGE" "$IP_STORAGE"
    fi

    # 3. Agregar claves propias de tu grupo (ej: flags opcionales del Storage)
    # Descomentá y editá las líneas de abajo si tu grupo usa claves extra en algún módulo:
    # if [[ "$cfg" == *"storage"* ]]; then
    #     set_config "$cfg" "FSYNC_VOLUMEN" "0"
    # fi
done

# 4. Limpiar carpeta runtime si se solicita (para arrancar con Storage y Offload limpios)
if [ "$LIMPIAR" == "--limpiar-runtime" ]; then
    echo "Limpiando directorio $RUNTIME_DIR..."
    rm -rf "${RUNTIME_DIR:?}"/*
fi

echo "¡Listo papu! Todos los escenarios están configurados."