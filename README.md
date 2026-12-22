# Vision Interactive

Vision Interactive es una aplicación de Windows desarrollada por Galan INDS para cargar sistemas operativos embebidos y firmware en el Arduino Uno R3. Cualquier persona puede crear y cargar su propio proyecto. Line OS y Sport AI se incluyen como ejemplo de lo que se puede construir.

## Cargar tu proyecto

1. Abre `VisionInteractiveGI.exe` y conecta el Arduino Uno R3 por USB. Selecciona el puerto de la placa.
2. Selecciona una imagen Intel HEX compilada para el ATmega328P. También puedes elegir un sketch `.ino` o su carpeta. El archivo principal de un sketch de Arduino lleva el mismo nombre que su carpeta.
3. Pulsa **Cargar sistema operativo o firmware** si seleccionaste un `.hex`. Con código fuente, pulsa **Compilar y cargar firmware**. **Solo compilar** genera la imagen y la deja seleccionada para cargarla después.
4. Consulta el resultado de la escritura y la verificación en la ventana. La carga reemplaza el programa que está en la placa.

La primera compilación o carga requiere Internet para preparar Arduino CLI 1.6.0 y Arduino AVR Boards 1.8.6. La versión actual usa el perfil `arduino:avr:uno` y el bootloader USB-serie del Uno R3 clásico. El programa tiene que caber en la memoria disponible para la aplicación.

## Prueba con un proyecto propio

Selecciona [Parpadeo.ino](examples/Parpadeo/Parpadeo.ino), compílalo y cárgalo. El LED integrado debe encenderse y apagarse cada medio segundo. La carpeta del ejemplo también se puede seleccionar desde la interfaz.

## Crea tu propia IA para Arduino

Sigue la [guía de entrenamiento e integración](documentation/crear-tu-ia.md). Aprenderás a entrenar un modelo pequeño en Python, exportar sus parámetros a C++ y cargar el programa con Vision Interactive. El Arduino calcula las predicciones y el visor muestra los resultados por USB.

El [clasificador de ejemplo](examples/Clasificador/Clasificador.ino) incluye los datos generados por el script, el código de entrenamiento y una interfaz Line Graphics. Puedes compilarlo con los parámetros incluidos o volver a entrenarlo en tu ordenador.

## Dibuja la interfaz de tu sistema

**Abrir visor** conecta con un firmware que implemente el [protocolo Line Graphics](documentation/graficos-y-serial.md). El visor actual espera una superficie lógica de 320 × 180 y una conexión serie a 115200 baudios. La placa genera órdenes de dibujo y el visor las presenta en Windows. Un firmware sin interfaz gráfica puede usar el cargador y ejecutarse de forma independiente.

Para ver un ejemplo completo, selecciona **Ejemplo: Line OS**, carga su imagen y abre el visor. El botón está disponible cuando `lineos.hex` está junto al ejecutable. El firmware de referencia está en `firmware/`, `kernel/`, `graphics/`, `hal/` y `applications/`.

## Compilar desde el código fuente

Con GNU Make y LLVM-MinGW x64 en el PATH, usa `make windows` para generar `build/VisionInteractiveGI.exe`. Si el compilador está en otro directorio, pasa `WIN_PREFIX=/ruta/bin/x86_64-w64-mingw32-`. Con AVR GCC en el PATH, usa `make` para generar `build/lineos.hex`.

El código del proyecto se distribuye bajo la [licencia MIT](LICENSE). Arduino CLI y las herramientas de Arduino AVR se descargan de sus distribuidores y conservan sus propias licencias. El paquete con el ejecutable incluye el aviso de LLVM.
