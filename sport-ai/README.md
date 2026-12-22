# Sport AI

Sport AI es la IA local desarrollada por **Galan INDS** para controlar la paleta rival de Line Pong. El modelo de intercepción **1 → 7 → 1** estima la altura de llegada después de los rebotes. El modelo de acción **6 → 8 → 3** toma la predicción y el estado de la partida para puntuar subir, esperar y bajar.

En el Uno, cada capa combina pesos y sesgos con aritmética entera, aplica ReLU y ajusta la escala. El firmware compara las tres puntuaciones para elegir un movimiento. Los pesos de 8 bits y sesgos de 16 bits están en la memoria flash. El entrenamiento se ejecuta fuera del Arduino y la inferencia ocurre en el ATmega328P.

## Reproduce y estudia el modelo

| Recurso | Contenido |
| --- | --- |
| [Inferencia en C](../applications/sport.c) y [preparación de entradas](../applications/sport_policy.h) | Implementación ejecutada por Line OS. |
| [Integración con Line Pong](../applications/pong.c) | Física, predicción de intercepción y movimiento de la paleta. |
| [Entrenador de intercepción](../tools/train_sport.c) y [entrenador de acciones](../tools/train_sport_policy.c) | Ajuste por mínimos cuadrados y aprendizaje supervisado por descenso de gradiente. |
| [Parámetros en JSON](modelo/SportAI.json) y [CSV de pesos](modelo/pesos_y_sesgos.csv) | Valores de las dos redes y sus escalas. |
| [Datos de entrenamiento](datos/) | CSV sintéticos generados para reproducir el ajuste. Consulta la [procedencia y descripción de columnas](datos/LEEME.txt). |
| [Modelo ONNX](modelo/Sport-AI.onnx) | Grafo de cómputo para inspeccionar en Netron. |
| [Grafo Gephi](grafos/Sport-AI-Gephi-Claro.gexf) y [captura completa](grafos/Gephi-ventana-completa.png) | 26 nodos y 75 conexiones representadas. |
| [Infografía matemática](grafos/Matematicas-de-Sport-AI.png) | Ecuaciones de inferencia, elección de acción y entrenamiento. |

Desde la raíz, `make train-sport` vuelve a generar las cabeceras de ambas redes. Si quieres volver a exportar el ONNX en un entorno de Python con `numpy` y `onnx` instalados:

```bash
python sport-ai/modelo/exportar_onnx.py sport-ai/modelo/SportAI.json sport-ai/modelo/Sport-AI.onnx
```

El modelo que ejecuta el Uno está implementado en C e integrado en el HEX de Line OS. El ONNX, el GEXF y los CSV se distribuyen para inspección y reproducción.

## Resultados reproducibles

`make test-sport` compara la predicción con la física del juego en **46.851 trayectorias discretas**. El error máximo observado en esa prueba es **0 píxeles**. En otro ensayo de 3.325 llegadas controladas, Sport AI devolvió **3.299** y el seguimiento directo **2.627**, con las mismas trayectorias, cadencia y velocidad. Las cifras corresponden al banco de pruebas del proyecto.
