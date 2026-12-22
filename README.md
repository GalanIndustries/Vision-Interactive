<div align="center">

<sub><strong>GALAN INDS &nbsp; / &nbsp; EMBEDDED SYSTEMS</strong></sub>

# Vision Interactive

### Una plataforma abierta para desarrollar, ejecutar y visualizar software embebido.

**Vision Interactive · Line OS · Sport AI**

Windows x64 &nbsp; · &nbsp; Arduino Uno R3 &nbsp; · &nbsp; ATmega328P &nbsp; · &nbsp; Open Source

[![Version](https://img.shields.io/badge/Versi%C3%B3n-0.8.0-2865A8?style=flat-square)](descargas/)
[![License](https://img.shields.io/badge/Licencia-MIT-167D61?style=flat-square)](LICENSE)
[![Platform](https://img.shields.io/badge/Plataforma-Windows%20x64-242F3D?style=flat-square)](documentation/vision-interactive.md)
[![Hardware](https://img.shields.io/badge/Hardware-Arduino%20Uno%20R3-00878F?style=flat-square)](documentation/line-os.md)
[![Language](https://img.shields.io/badge/C%20%2F%20C%2B%2B-AVR%20%26%20Win32-445A72?style=flat-square)](documentation/desarrollo.md)

**[Descargar para Windows](descargas/Vision-Interactive-0.8.0-Windows-x64.zip)** &nbsp; · &nbsp; [Documentación](#documentación) &nbsp; · &nbsp; [Arquitectura](#arquitectura) &nbsp; · &nbsp; [Sport AI](#sport-ai)

</div>

---

## Una plataforma, tres proyectos

Galan INDS reúne en un mismo repositorio el entorno de desarrollo para Windows, un sistema operativo embebido y dos redes neuronales de inferencia local. Toda la implementación está disponible para estudiar, reproducir, modificar y ampliar bajo licencia MIT.

| Tecnología | Función | Código y documentación |
| :--- | :--- | :--- |
| **Vision Interactive** | Aplicación nativa para Windows. Compila, carga e inspecciona firmware Arduino y presenta interfaces gráficas por USB. | [Guía de uso](documentation/vision-interactive.md) · [Código C++](host/windows/) |
| **Line OS** | Sistema operativo embebido con planificador cooperativo, escritorio, calculadora, administrador de tareas, identificación de hardware y Line Pong. | [Arquitectura del sistema](documentation/line-os.md) · [Firmware](firmware/) |
| **Sport AI** | Dos redes neuronales cuantizadas que predicen la trayectoria de la pelota y deciden el movimiento de la paleta rival en Line Pong. | [Modelo, entrenamiento y datos](sport-ai/) · [Inferencia en C](applications/sport.c) |

<table>
  <tr>
    <td align="center" width="25%"><strong>8 bits</strong><br><sub>Arquitectura AVR</sub></td>
    <td align="center" width="25%"><strong>2 KiB</strong><br><sub>SRAM del ATmega328P</sub></td>
    <td align="center" width="25%"><strong>320 × 180</strong><br><sub>Superficie gráfica lógica</sub></td>
    <td align="center" width="25%"><strong>115200</strong><br><sub>Baudios de Line Graphics</sub></td>
  </tr>
</table>

## Descarga e inicio rápido

| Distribución | Descripción | Descargar |
| :--- | :--- | :--- |
| **Vision Interactive 0.8.0** | Paquete portátil Windows x64 con ejecutable, Line OS y ejemplos. | [ZIP portátil](descargas/Vision-Interactive-0.8.0-Windows-x64.zip) |
| **Line OS** | Firmware Intel HEX listo para el Arduino Uno R3 clásico. | [lineos.hex](descargas/lineos.hex) |
| **Código fuente completo** | Sistema operativo, visor, redes, herramientas, documentación y ejemplos. | [Explorar repositorio](./) |

1. Descarga y extrae el ZIP portátil. Abre `VisionInteractiveGI.exe`.
2. Conecta un Arduino Uno R3 clásico por USB con un cable de datos y selecciona su puerto COM.
3. Pulsa **Ejemplo: Line OS** y luego **Cargar sistema operativo o firmware**. La primera preparación de Arduino CLI y el núcleo AVR requiere Internet.
4. Cuando termine la verificación, pulsa **Abrir visor** para acceder a la interfaz de Line OS.

> La carga de firmware reemplaza el programa actual de la placa. Conserva una copia de los proyectos que quieras recuperar.

En **Line Pong**, usa **W/S** o el ratón para mover la paleta y **Espacio** para sacar o pausar. El potenciómetro opcional conectado a A0 se activa con **P**.

También puedes cargar tu propio archivo Intel HEX compatible con el ATmega328P o compilar un sketch con el perfil `arduino:avr:uno`.

## Arquitectura

Line OS ejecuta el planificador, mantiene el estado de las aplicaciones, calcula la física de Line Pong y realiza la inferencia neuronal en el microcontrolador. Vision Interactive recibe las operaciones de dibujo y presenta la interfaz en Windows mediante Direct2D y Direct3D 11.

```mermaid
flowchart LR
    subgraph PC["PC · Windows x64"]
        direction TB
        V["Vision Interactive"]
        U["Arduino CLI / AVRDUDE"]
        R["Direct2D / Direct3D 11"]
        V --> U
        V --> R
    end
    subgraph MCU["Arduino Uno R3 · ATmega328P"]
        direction TB
        B["Bootloader USB-serie"]
        K["Line OS · Planificador"]
        A["Escritorio · Calculadora · Line Pong"]
        S["Sport AI · Inferencia entera"]
        G["Line Graphics"]
        B --> K
        K --> A
        A <--> S
        A --> G
    end
    U -->|"Programación y verificación"| B
    G -->|"Órdenes de dibujo · UART"| V
    V -->|"Entradas de teclado y ratón"| K
```

El protocolo [Line Graphics](documentation/graficos-y-serial.md) transmite comandos a **115200 baudios, 8N1**, con una resolución lógica de **320 × 180**. Así, el Uno puede presentar una interfaz gráfica sin reservar en SRAM un framebuffer completo.

### Line OS

El sistema está organizado en módulos de firmware, planificador, abstracción de hardware, gráficos y aplicaciones.

- Planificación cooperativa de tareas periódicas y contadores de ejecución.
- Escritorio con calculadora, administrador de tareas e información del microcontrolador.
- Line Pong con física, entradas de teclado o ratón y soporte para potenciómetro.
- Protocolo binario de gráficos y comunicación bidireccional por UART.
- Integración de Sport AI en el mismo firmware AVR.

[Explorar la arquitectura de Line OS →](documentation/line-os.md)

### Vision Interactive

La aplicación de Windows ofrece selección de puertos, carga de imágenes Intel HEX, compilación de sketches Arduino, inspección de firmware ELF/HEX y un visor compatible con Line Graphics. Puedes utilizar cualquiera de los ejemplos incluidos o desarrollar tu propia aplicación.

[Explorar Vision Interactive →](documentation/vision-interactive.md)

## Sport AI

Sport AI es el motor neuronal local desarrollado por Galan INDS para controlar la paleta rival de Line Pong. Su diseño adapta dos redes pequeñas a los recursos del ATmega328P.

<table>
  <tr>
    <td width="50%">
      <strong>Red de predicción de intercepción</strong>
      <br><br>
      <strong>1 → 7 → 1</strong>
      <br>Estima la coordenada vertical de llegada de la pelota después de los rebotes.
    </td>
    <td width="50%">
      <strong>Red de selección de acciones</strong>
      <br><br>
      <strong>6 → 8 → 3</strong>
      <br>Puntúa tres movimientos: subir, permanecer en posición o bajar.
    </td>
  </tr>
</table>

Ambas redes se entrenan en el ordenador. Los parámetros cuantizados se integran en el firmware con pesos de 8 bits, sesgos de 16 bits, acumuladores de 32 bits y activación ReLU.

<div align="center">
  <a href="sport-ai/grafos/Gephi-ventana-completa.png">
    <img src="sport-ai/grafos/Gephi-ventana-completa.png" alt="Visualización original de las dos redes neuronales de Sport AI en Gephi" width="900">
  </a>
  <br>
  <sub>Topología de las dos redes en Gephi · 26 nodos · 75 conexiones</sub>
</div>

### Resultados del banco de pruebas

| Ensayo | Resultado de referencia |
| :--- | :--- |
| Predicción de intercepción | **46.851 trayectorias** discretas evaluadas. Error máximo observado de **0 píxeles**. |
| Red de acciones | **280.000** ejemplos de entrenamiento sintéticos y **12.000** filas de evaluación generadas con otra semilla. |
| Partidas controladas | **3.299 / 3.325** devoluciones con Sport AI, frente a 2.627 / 3.325 mediante seguimiento directo en las mismas condiciones. |

Las cifras corresponden a los ensayos documentados del proyecto. Los datos son sintéticos, con su generación y parámetros registrados para reproducirlos.

| Recursos de investigación | |
| :--- | :--- |
| Modelo e inferencia | [ONNX](sport-ai/modelo/Sport-AI.onnx) · [JSON de parámetros](sport-ai/modelo/SportAI.json) · [Código C](applications/sport.c) |
| Entrenamiento | [Datos y procedencia](sport-ai/datos/) · [Entrenador de intercepción](tools/train_sport.c) · [Entrenador de acciones](tools/train_sport_policy.c) |
| Visualización | [Grafo GEXF](sport-ai/grafos/Sport-AI-Gephi-Claro.gexf) · [Captura de Gephi](sport-ai/grafos/Gephi-ventana-completa.png) |
| Matemáticas | [Infografía completa de Sport AI](sport-ai/grafos/Matematicas-de-Sport-AI.png) · [Pesos y sesgos CSV](sport-ai/modelo/pesos_y_sesgos.csv) |

<details>
<summary><strong>Ver la infografía técnica de Sport AI</strong></summary>
<br>
<div align="center">
  <a href="sport-ai/grafos/Matematicas-de-Sport-AI.png"><img src="sport-ai/grafos/Matematicas-de-Sport-AI.png" alt="Matemáticas, arquitectura, inferencia y entrenamiento de Sport AI" width="720"></a>
</div>
</details>

[Documentación y reproducción de Sport AI →](sport-ai/README.md)

## Hardware y requisitos

| Componente | Especificación de referencia |
| :--- | :--- |
| Microcontrolador | ATmega328P, AVR de 8 bits |
| Frecuencia y lógica | 16 MHz, 5 V |
| Flash | 32 KiB totales, 32.256 bytes disponibles para la aplicación con el bootloader del perfil Uno |
| Memoria | 2 KiB SRAM y 1 KiB EEPROM |
| Entradas/salidas | 14 pines digitales, 6 PWM y 6 entradas analógicas |
| Conexión | USB de datos a UART mediante el puente de la placa |
| Sistema anfitrión | Windows x64, Direct2D y Direct3D 11 |

Consulta las [especificaciones de Arduino Uno R3](https://docs.arduino.cc/hardware/uno-rev3/) y el [diagnóstico por USB](documentation/line-os.md#diagnóstico-por-usb).

## Desarrollo

Desde la raíz del proyecto, usa GNU Make con AVR GCC y LLVM-MinGW disponibles en el PATH.

```bash
git clone https://github.com/GalanIndustries/Vision-Interactive.git
cd Vision-Interactive

make                  # Genera build/lineos.hex y build/lineos.elf
make windows          # Genera build/VisionInteractiveGI.exe
make test             # Planificador y Sport AI
make train-sport      # Reentrenamiento de ambas redes
```

| Área | Herramientas |
| :--- | :--- |
| Firmware | C11, AVR GCC, binutils AVR, GNU Make |
| Escritorio | C++17, Win32, LLVM-MinGW, Direct2D, DirectWrite, Direct3D 11 y DXGI |
| Programación | Arduino CLI 1.6.0, Arduino AVR Boards 1.8.6 y AVRDUDE |
| Validación | Compiladores C/C++, simavr, pruebas de protocolo y herramientas de inspección |
| Modelos | C, Python 3, NumPy, ONNX, Gephi y Netron |

Consulta la [guía de compilación y pruebas](documentation/desarrollo.md) para preparar las dependencias y ejecutar `make test-avr`, `make test-inspector` y `make test-port-selection`.

## Crea tu propio proyecto

| Ejemplo | Qué puedes aprender |
| :--- | :--- |
| [Parpadeo](examples/Parpadeo/) | Compilar y programar el Arduino Uno con un sketch básico. |
| [Clasificador](examples/Clasificador/) | Entrenar un modelo en Python, exportar parámetros a C++ y visualizar resultados de inferencia. |
| [Line Graphics](documentation/graficos-y-serial.md) | Construir interfaces propias y comunicarlas con el visor por USB. |

Comienza con la [guía para crear tu propia IA](documentation/crear-tu-ia.md), que explica el flujo de entrenamiento, exportación, compilación e integración.

## Documentación

| Documento | Contenido |
| :--- | :--- |
| [Vision Interactive](documentation/vision-interactive.md) | Instalación, carga de firmware y uso del visor. |
| [Line OS](documentation/line-os.md) | Arquitectura, hardware, componentes y diagnóstico USB. |
| [Line Graphics](documentation/graficos-y-serial.md) | Especificación del protocolo de gráficos y comunicación serie. |
| [Sport AI](sport-ai/README.md) | Arquitectura neuronal, entrenamiento y resultados. |
| [Crea tu propia IA](documentation/crear-tu-ia.md) | Tutorial de aprendizaje automático en Arduino. |
| [Desarrollo](documentation/desarrollo.md) | Compilación, herramientas y bancos de pruebas. |

## Estructura del repositorio

```text
Vision-Interactive/
├── applications/         Aplicaciones de Line OS e inferencia de Sport AI
├── kernel/               Planificador cooperativo
├── firmware/             Punto de entrada del sistema embebido
├── hal/                  Abstracción del hardware AVR
├── graphics/             Line Graphics
├── host/windows/         Aplicación Vision Interactive
├── sport-ai/
│   ├── datos/            Datos sintéticos y métricas de entrenamiento
│   ├── modelo/           ONNX, JSON, pesos y exportador
│   └── grafos/           Gephi e infografía matemática
├── examples/             Parpadeo y clasificador
├── tools/                Entrenadores de Sport AI
├── tests/                Bancos de pruebas
├── documentation/        Guías técnicas
├── descargas/            Firmware y distribución portátil
├── Makefile              Compilación y validación
└── LICENSE               Licencia MIT
```

## Código abierto y contribuciones

Vision Interactive, Line OS y Sport AI son proyectos de código abierto de **Galan INDS**. Puedes estudiar, utilizar, modificar y redistribuir el código, incluso comercialmente, conservando el aviso de copyright y el texto de la licencia MIT.

Las contribuciones, informes de errores y propuestas técnicas son bienvenidas. Si abres un cambio, incluye el hardware objetivo, los pasos de compilación, el comportamiento esperado y las pruebas realizadas.

[Licencia MIT](LICENSE) · [GitHub Issues](https://github.com/GalanIndustries/Vision-Interactive/issues)

---

<div align="center">

<strong>GALAN INDS</strong>

Vision Interactive · Line OS · Sport AI

<sub>Copyright © 2026 Galan INDS · MIT License</sub>

</div>
