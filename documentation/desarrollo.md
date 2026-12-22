# Compilación y pruebas

Ejecuta los comandos desde la raíz del repositorio. El paquete portátil permite usar Vision Interactive y Line OS sin compilar el código del proyecto.

## Compilar Line OS

Instala GNU Make, AVR GCC y binutils AVR. Con `avr-gcc`, `avr-objcopy` y `avr-size` en el PATH, ejecuta:

```bash
make
```

Obtendrás `build/lineos.hex` para programar la placa y `build/lineos.elf` para simavr e inspección. Si usas una instalación en otra carpeta, pasa el prefijo completo de las herramientas, por ejemplo `make AVR_PREFIX=/ruta/bin/avr-`.

## Compilar Vision Interactive

Instala GNU Make y LLVM-MinGW con el destino x86_64-w64-mingw32. Ejecuta:

```bash
make windows
```

El resultado es `build/VisionInteractiveGI.exe`. Para una instalación fuera del PATH, usa `make windows WIN_PREFIX=/ruta/bin/x86_64-w64-mingw32-`. Si quieres habilitar el botón de ejemplo en tu binario, coloca `lineos.hex` en su misma carpeta.

## Validar los componentes

| Comando | Qué comprueba |
| --- | --- |
| `make test` | Planificador y comportamiento de Sport AI con el compilador del equipo. |
| `make train-sport` | Reentrena las dos redes en C y compara las cabeceras generadas con las incluidas. |
| `make test-port-selection` | Lógica de selección del puerto para Vision Interactive. |
| `make test-inspector` | Lectura de las imágenes de firmware ELF y HEX. Requiere las herramientas AVR. |
| `make test-avr` | Integración del firmware AVR en simavr con la UART simulada. Requiere las cabeceras y biblioteca de simavr. |

Para una instalación de simavr en una ruta personalizada, el Makefile acepta `SIMAVR_CFLAGS` y `SIMAVR_LIBS`. La compilación para Windows y el ensayo en simavr no sustituyen una prueba de programación por USB en una unidad física.

## Compilar el clasificador por consola

Si ya tienes Arduino CLI con Arduino AVR Boards instalado, también puedes compilar fuera de Vision Interactive:

```bash
arduino-cli compile --fqbn arduino:avr:uno --output-dir build/clasificador examples/Clasificador
```

## Resultado de la compilación de referencia

Con AVR GCC 7.3.0, Line OS compiló a **13.748 bytes** de programa y **406 bytes** de SRAM estática. El recorrido de integración en simavr observó un pico de pila de **221 bytes** en la prueba ejecutada. Las cifras pueden cambiar al modificar el código o el compilador.
