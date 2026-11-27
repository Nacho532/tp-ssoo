
# Uso: ./preparar_escenarios.sh [IP_PLANIFICADOR] [IP_PLACA] [IP_STORAGE] [--limpiar]
# Ejemplo local (1 PC): ./preparar_escenarios.sh
# Ejemplo distribuido (3 PCs): ./preparar_escenarios.sh 192.168.0.10 192.168.0.11 192.168.0.12 --limpiar

IP_PLANIF=${1:-"127.0.0.1"}
IP_PLACA=${2:-"127.0.0.1"}
IP_STORAGE=${3:-"127.0.0.1"}
LIMPIAR=$4

DIR_PRUEBAS="$HOME/entrenados-pruebas/entregas_finales"
ESCENARIOS_DIR="$DIR_PRUEBAS/escenarios"
RUNTIME_DIR="$DIR_PRUEBAS/runtime"

if [ ! -d "$ESCENARIOS_DIR" ]; then
    echo "Error: No se encuentra la carpeta $ESCENARIOS_DIR."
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

find "$ESCENARIOS_DIR" -type f -name "*.config" | while read -r cfg; do
    set_config "$cfg" "LOG_LEVEL" "INFO"

    grep -q "^IP_PLANIFICADOR=" "$cfg" && set_config "$cfg" "IP_PLANIFICADOR" "$IP_PLANIF"
    grep -q "^IP_PLACA=" "$cfg"        && set_config "$cfg" "IP_PLACA" "$IP_PLACA"
    grep -q "^IP_STORAGE=" "$cfg"      && set_config "$cfg" "IP_STORAGE" "$IP_STORAGE"
    
for f in $(find escenarios -name 'planificador.config'); do
    grep -q '^PUERTO_ESCUCHA_INTERRUPT=' "$f" \vert{}\vert{} printf '\nPUERTO_ESCUCHA_INTERRUPT=8083\n' >> "$f"
done

for f in $(find escenarios -name 'core*.config'); do
    grep -q '^PUERTO_INTERRUPCIONES=' "$f" \vert{}\vert{} printf '\nPUERTO_INTERRUPCIONES=8083\n' >> "$f"
done

done

if [ "$LIMPIAR" == "--limpiar" ]; then
    echo "Limpiando directorio $RUNTIME_DIR..."
    rm -rf "${RUNTIME_DIR:?}"/*
fi

echo "¡Listo papu! Todos los escenarios están configurados."
