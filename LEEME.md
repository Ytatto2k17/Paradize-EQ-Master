# Paradize EQ Master v3.0 (fase 1)

## Compilar
**Sin instalar nada:** sube esta carpeta (incluida `.github`) a un repositorio de GitHub,
abre Actions > "VST3 Windows x64" y descarga el artefacto `ParadizeEQ-VST3`.

**En tu PC:** instala Visual Studio (Desarrollo de escritorio con C++), CMake y Git, y ejecuta:

    cmake -B build -A x64
    cmake --build build --config Release

Copia `Paradize EQ Master.vst3` a `C:\Program Files\Common Files\VST3\` y en FL Studio
usa Options > Manage plugins > Find installed plugins.

## Estado
Probado (pruebas automáticas del motor DSP): respuesta de filtros de 44.1 a 192 kHz,
EQ dinámico, Mid/Side y estabilidad con cambios aleatorios.

Escrito pero SIN compilar ni probar: plugin JUCE, interfaz, analizador, guardado de estado.

Incluido: 24 bandas; Bell, shelves, cortes 12-48 dB/oct con resonancia, Notch, Band Pass,
Tilt; dinámica Peak/RMS; Stereo/L/R/Mid/Side; analizador de salida 2D. Fase mínima, latencia cero.

Pendiente: fase lineal y natural, oversampling, Flat Tilt, solo/audición, A/B, Undo/Redo,
presets, ganancia automática, True Peak/RMS/LUFS, analizador pre-EQ, M/S, peak hold y 3D,
EQ Match, dinámica espectral, asistente, multicanal, MIDI, instalador, manual y pruebas en FL Studio.

Limitaciones: cambiar tipo, pendiente o ruteo reinicia el filtro (puede oírse un salto).
JUCE se distribuye bajo AGPLv3 o licencia comercial: revisa esto antes de vender o distribuir.
