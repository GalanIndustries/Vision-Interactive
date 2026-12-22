# Line Graphics y protocolo serial v1

El firmware conserva la escena lógica, foco, ventanas, orden Z, hit testing, geometría, textos, puntuación y estado de aplicaciones. Line Graphics entrega primitivas a un backend. El receptor Windows usa Win32, Direct2D por hardware y DirectWrite. Descodifica, recorta, rasteriza, presenta y retransmite entrada. Puede almacenar píxeles y lotes para presentación atómica. La resolución lógica es 320×180; escalar con conservación de aspecto y convertir la entrada a coordenadas lógicas antes de enviarla. Un backend ST7735 o ILI9341 puede rasterizar por franjas, utilizar la RAM del controlador y ajustar tamaño físico; SSD1306 requiere monocromo, otro tamaño y dibujo paginado. El RP2040 puede recibir el mismo protocolo como dispositivo gráfico externo.

## Transporte

UART 115200 8N1, sin RTS/CTS. En el AVR U2X=1, UBRR=16 da 117.647 bit/s, +2,12 % nominal respecto a 115200. Comprobar con oscilador, puente USB de la unidad y pruebas de errores. 115200/10 = 11.520 bytes/s nominales por sentido; 192 bytes por intervalo de 60 Hz o 384 a 30 Hz. Los presupuestos incluyen delimitadores y verificación de integridad. Un framebuffer RGB565 de 320×180 serían 115.200 B.

Cada trama es `COBS(crudo) + 00`. Crudo: `version:u8=1, tipo:u8, secuencia:u8, longitud:u8, payload[longitud], CRC:u16le`. CRC-16/CCITT-FALSE, polinomio 0x1021, inicio 0xffff, sin reflexión ni XOR final. Cubrir cabecera y payload. Vector ASCII 123456789 → 0x29b1. Payload ≤64 B, crudo ≤70 B y en cable ≤72 B. Rechazar COBS inválido, versión desconocida, longitud distinta, CRC incorrecto, exceso y tipos inválidos. Al exceder límite, drenar hasta el siguiente 00. Secuencias mod 256 por dirección sirven para contar discontinuidades, sin retransmisión automática de tramas.

| Tipo hexadecimal | Dirección | Payload |
|---|---|---|
| 01 HELLO | PC → AVR | Vacío. Solicita nueva sesión de renderizado. |
| 02 HELLO_ACK | AVR → PC | `width:u16le, height:u16le`. Invalida escena previa. |
| 10 DRAW_BATCH | AVR → PC | `frame_id:u16le, index:u8, flags:u8, operaciones...`. Flags bit 0 START, bit 1 END, bit 2 FULL válido solo con START. Otros bits en cero. Index comienza en cero. |
| 11 FRAME_ACK | PC → AVR | `frame_id:u16le`. Enviado después de aceptar la presentación. |
| 12 RESYNC | PC → AVR | Vacío. Solicita escena completa y reinicia crédito. |
| 20 INPUT | PC → AVR | `keys:u16le, buttons:u8, x:u16le, y:u16le`. Estado completo. |
| 30 CONSOLE_IN | PC → AVR | Hasta 64 bytes de entrada UTF-8 validada, con LF como fin de línea. |
| 31 CONSOLE_OUT | AVR → PC | Hasta 64 bytes UTF-8. Puede fragmentar texto entre tramas. |

INPUT bits 0–6 de keys: arriba, abajo, izquierda, derecha, aceptar, atrás y pausa. Buttons bits 0–2: izquierdo, derecho, central. Bits sobrantes a cero. Coordenadas fuera del lienzo se representan con ambos campos en 65535. Repetir estado al cambiar y cada 100 ms. Si faltan entradas válidas durante 500 ms, limpiar estado remoto. El potenciómetro local se procesa incluso sin sesión USB. Un cliente de consola puede intercambiar mensajes 30/31 sin abrir una sesión gráfica.

## Lotes de dibujo

Cada operación es `opcode:u8, length:u8, operands[length]`. Campos ordenados como abajo. Coordenadas y tamaños u16le, colores RGB565 u16le; todo se recorta al lienzo y a la región activa. Rectángulos usan anchura y altura con extremo exclusivo. Las líneas incluyen sus extremos.

| Opcode | Operandos |
|---|---|
| 01 CLEAR | color, cubre todo el clip vigente |
| 02 FILL_RECT | x,y,w,h,color |
| 03 LINE | x1,y1,x2,y2,color |
| 04 CIRCLE | x,y,r,color |
| 05 TEXT | x,y,color, bytes ASCII imprimibles, tipografía monoespaciada 6×8 versionada |
| 06 CLIP | x,y,w,h, reemplaza clip hasta siguiente CLIP o fin del frame |

DRAW_ICON y DRAW_SPRITE quedan para una versión con recursos y capacidades negociadas. Las primitivas de actualización parcial limpian y redibujan la unión de regiones que cambiaron; el backend retiene la imagen anterior. El receptor comienza cada frame completo sobre negro y el parcial sobre copia de la escena aceptada. Acepta índices consecutivos y presenta solo con END y todas las operaciones válidas. Ante pérdida, abandona el staging y envía RESYNC. Los píxeles de escenas parciales se aplican en orden. El framebuffer del host es de presentación.

Un solo frame pendiente, sin cola de snapshots atrasados. Tras HELLO o RESYNC el AVR concede un crédito e inicia un frame completo. ACK coincidente libera el crédito. Ante timeout de 250 ms, suspender salidas gráficas hasta otro HELLO o RESYNC. El receptor reintenta HELLO con demora de 500 ms cuando pierde la sesión, incluso después de un reset asociado a DTR. El AVR sigue ejecutando tareas con independencia del crédito. En Pong reservar ≤176 B por frame agregado (10.560 B/s a 60 Hz); el resto nominal, 960 B/s, puede servir para consola y diagnósticos. Pantallas complejas pueden dividirse en varias presentaciones a menor frecuencia, sin congestionar el juego. Si un backend excede ese límite, bajar la cadencia gráfica sin cambiar la cadencia de física.

## Subconjunto implementado en Line OS Micro

La versión actual implementa HELLO/HELLO_ACK, DRAW_BATCH con escenas completas, FRAME_ACK, RESYNC, botón izquierdo de INPUT y pulsaciones ASCII individuales en CONSOLE_IN. Dibuja CLEAR, FILL_RECT y TEXT con Consolas en el visor. El firmware produce escenas nuevas tras cambios de estado. El visor renueva la sincronización tras cuatro segundos sin escenas, y durante el arranque reintenta cada 750 ms. Descarta un frame incompleto si pasan 350 ms sin recibir lotes. El firmware espera 500 ms por confirmación. El visor no depende de refrescar el estado del ratón cada 100 ms para este subconjunto. El firmware procesa los flancos de pulsación y limpia un clic retenido tras 500 ms. Los demás mensajes, primitivas y reglas de sesión de este documento describen extensiones. [COBS, Cheshire y Baker](https://www.stuartcheshire.org/papers/COBSforToN.pdf)
