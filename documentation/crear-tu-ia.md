# Crea tu propia IA para Arduino y muéstrala en Vision Interactive

Esta guía parte de un problema sencillo. Dadas dos mediciones, un modelo aprende a elegir entre dos categorías. Usaremos datos de prueba generados en Python para que puedas repetir todo el proceso sin conectar sensores. Una vez que hayas comprobado el flujo, puedes sustituir esas entradas por lecturas de tu propio proyecto.

## Herramientas

| Herramienta | Para qué se usa |
| --- | --- |
| Python 3 | Preparar los datos, entrenar el modelo, evaluarlo y exportar sus parámetros |
| Un editor de código | Modificar el script de Python y el sketch de Arduino |
| C++ para Arduino | Leer las entradas y ejecutar la predicción en el ATmega328P |
| Vision Interactive en Windows | Compilar el sketch, cargar el firmware y ver el resultado por USB |
| Arduino Uno R3 y cable USB de datos | Ejecutar el programa en la placa |

El entrenamiento de este ejemplo utiliza la biblioteca estándar de Python y funciona en el ordenador. Puedes preparar los archivos sin una cuenta, un servicio de IA ni paquetes adicionales de Python. Vision Interactive prepara Arduino CLI y Arduino AVR Boards durante la primera compilación o carga.

## 1. Define qué quieres predecir

Elige una tarea con entradas y resultados fáciles de comprobar. En el ejemplo, las entradas son dos números enteros, `x` e `y`, de −4 a 4. Cada pareja recibe la etiqueta **1** si su suma es cero o positiva y **0** en el resto de los casos.

Para un proyecto con sensores, registra tus propias mediciones y sus etiquetas. Define cómo vas a transformar cada lectura y aplica esa misma transformación en Python y en el Arduino. Reserva ejemplos que el entrenamiento no use. Si recoges varias lecturas en la misma sesión, conviene reservar sesiones completas para evaluar con datos realmente nuevos.

## 2. Entrena el modelo en Python

Desde la carpeta que contiene el README, ejecuta:

```powershell
python examples/Clasificador/entrenar.py
```

El [script de entrenamiento](../examples/Clasificador/entrenar.py) construye los datos y separa 27 ejemplos para evaluación. Usa un **perceptrón**, que aprende dos pesos y un sesgo. En cada predicción multiplica cada entrada por su peso, suma ambos productos y añade el sesgo.

```text
puntuación = peso_x × x + peso_y × y + sesgo
clase = 1 si puntuación ≥ 0, y 0 si puntuación < 0
```

Cuando la clase calculada difiere de la etiqueta, el entrenamiento corrige los pesos según el error y las entradas del ejemplo. Con los datos incluidos, el script obtiene **27 aciertos de 27 ejemplos reservados** y genera [modelo.h](../examples/Clasificador/modelo.h) con los pesos 7 y 7 y el sesgo 2. Esa cifra describe la prueba con datos sintéticos. Para un problema real, comprueba el resultado con datos de tu aplicación.

## 3. Ejecuta la predicción en el Arduino

El [sketch](../examples/Clasificador/Clasificador.ino) incluye `modelo.h` y repite la suma ponderada en C++. Los parámetros se guardan como enteros de 16 bits y la puntuación se acumula en 32 bits. Para la pareja `x = -3`, `y = 3`, la puntuación es `7 × (-3) + 7 × 3 + 2 = 2`, de modo que el modelo devuelve la clase **1**.

Puedes empezar con el `modelo.h` incluido. Si vuelves a entrenar el modelo, recompila el sketch para incorporar los nuevos parámetros. Vision Interactive carga el firmware compilado que contiene el modelo y su código de inferencia. Si entrenas con otra herramienta, por ejemplo scikit-learn, tendrás que exportar los parámetros que necesite el modelo e implementar en C++ las operaciones correspondientes. Un archivo ONNX o Python por sí solo no se puede cargar como firmware del Uno.

## 4. Carga el sketch y abre el visor

1. Conecta el Uno R3 y selecciona su puerto en Vision Interactive.
2. Elige la carpeta `examples/Clasificador` o su archivo principal `Clasificador.ino`. Mantén juntos el sketch, `modelo.h`, `protocol.c` y `protocol.h`.
3. Pulsa **Compilar y cargar firmware**. Si tienes abierto el monitor serie, ciérralo para liberar el puerto.
4. Pulsa **Abrir visor**. El ejemplo cambia de muestra cada dos segundos y dibuja las entradas, la clase y la puntuación.

| Entrada de ejemplo | Puntuación | Clase esperada |
| --- | ---: | ---: |
| x = −4, y = 1 | −19 | 0 |
| x = −3, y = 3 | 2 | 1 |
| x = 3, y = 1 | 30 | 1 |
| x = 0, y = −2 | −12 | 0 |

La carpeta del ejemplo incluye una copia del codificador [Line Graphics](graficos-y-serial.md) del repositorio para que Arduino CLI pueda compilar el sketch directamente. El Arduino responde al saludo del visor y envía un cuadro de 320 × 180 por el puerto serie a 115200 baudios. Vision Interactive dibuja el cuadro en Windows. Si el visor queda esperando, comprueba que la carga se haya verificado, que el puerto sea el correcto y que ningún otro programa lo esté usando. Para tus extensiones, envía los mensajes de depuración por otra vía o en tramas compatibles. El protocolo comparte la conexión serie y espera datos binarios.

## 5. Adáptalo a tu proyecto

1. Sustituye la tabla `muestras` del sketch por las entradas de tu proyecto, como un potenciómetro o un sensor de luz. Define su rango y conviértelas a la misma escala usada al entrenar.
2. Entrena con tus datos etiquetados y evalúa con ejemplos reservados. Si la tarea es lineal, prueba primero un perceptrón similar. Si exige una red con capa oculta, exporta también esos pesos y reproduce su función de activación en C++.
3. Compara las salidas de Python y del Arduino con las mismas entradas, especialmente en los límites y cerca de la decisión. Al pasar de decimales a enteros, conserva las escalas y el redondeo. Usa acumuladores adecuados para evitar desbordamientos.
4. Revisa el uso de memoria al compilar. El Uno R3 tiene 2 KB de SRAM y, con el perfil usado aquí, hasta 32.256 bytes para el programa. Puedes guardar tablas grandes de pesos en la memoria flash y leerlas con `PROGMEM` cuando corresponda.
5. Modifica lo que dibuja el sketch para mostrar tus propios resultados. Para estudiar una implementación con dos redes pequeñas, revisa cómo [Sport AI calcula la predicción y decide un movimiento](../applications/sport.c) dentro de Line OS.
