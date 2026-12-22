# Line OS en Arduino Uno R3

Line OS organiza las aplicaciones del Uno mediante un planificador cooperativo. Cada tarea devuelve el control después de su paso. El firmware conserva el estado del escritorio y las aplicaciones, prepara escenas y las transmite a Windows como comandos de dibujo. Así no necesita almacenar un framebuffer de 320 × 180 en la SRAM del Uno.

| Ruta | Responsabilidad |
| --- | --- |
| [firmware/main.c](../firmware/main.c) | Inicialización y bucle principal. |
| [kernel/](../kernel/) | Registro y ejecución de tareas periódicas. |
| [hal/avr/uno.c](../hal/avr/uno.c) | Temporización AVR, UART, LED, lectura de A0 y consulta de la firma del microcontrolador. |
| [applications/](../applications/) | Escritorio, calculadora, Line Pong y redes de Sport AI. |
| [graphics/](../graphics/) | Primitivas de dibujo, codificación y validación de paquetes. |
| [host/windows/](../host/windows/) | Cargador, transporte serie, entradas y renderizado de Vision Interactive. |

En **Componentes**, el firmware consulta la firma del microcontrolador. La firma esperada del ATmega328P es `1E 95 0F`. El reloj indicado es el valor nominal del perfil. El administrador de tareas muestra las tareas del propio sistema embebido, con estados y contadores de ejecución.

## Diagnóstico por USB

1. **Comprueba el puerto.** Conecta el cable de datos y revisa **Administrador de dispositivos → Puertos (COM y LPT)**. Actualiza la lista del visor si cambia el COM. Cierra cualquier monitor serie o visor que ya esté usando el puerto.
2. **Distingue carga de conexión gráfica.** El registro de carga de Vision Interactive informa si Arduino CLI pudo programar y verificar la flash. El estado **Esperando un firmware compatible con Line Graphics** significa que el visor aún espera una respuesta a su saludo.
3. **Comprueba qué firmware arrancó.** Si la carga se verificó, confirma que seleccionaste Line OS o un ejemplo con Line Graphics y abriste el mismo COM. Si tu sketch usa texto de diagnóstico, cierra el visor y abre el monitor serie a la velocidad definida en el sketch. En Line Graphics, los mensajes binarios deben enviarse por tramas compatibles. Imprimir texto directamente por la misma UART interfiere con el protocolo.
4. **Reproduce el recorrido en simulación.** `make test-avr` ejecuta el ELF en simavr, intercambia tramas por la UART simulada y verifica el escritorio y el juego. Para localizar problemas del protocolo usa su [especificación](graficos-y-serial.md) y el [banco de integración](../tests/test_desktop_avr.c).

La conexión USB de esta guía permite carga de firmware y diagnóstico serie. Para depuración con puntos de ruptura en el microcontrolador se requiere otra configuración de herramientas y hardware.

### Potenciómetro opcional

Con la placa desconectada, conecta los extremos de un potenciómetro a 5 V y GND y su cursor a A0. Conecta de nuevo la placa y pulsa **P** en Line Pong para usarlo. El teclado y el ratón permiten jugar sin cablear ningún accesorio.
