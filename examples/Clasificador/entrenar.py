"""Entrena un perceptrón entero y exporta sus parámetros para Arduino."""
from pathlib import Path


def etiqueta(x, y):
    return int(x + y >= 0)


def predecir(pesos, sesgo, x, y):
    return int(pesos[0] * x + pesos[1] * y + sesgo >= 0)


def main():
    datos = [(x, y, etiqueta(x, y)) for x in range(-4, 5) for y in range(-4, 5)]
    prueba = [(x, y, clase) for x, y, clase in datos if (x - y) % 3 == 0]
    entrenamiento = [(x, y, clase) for x, y, clase in datos if (x - y) % 3 != 0]
    pesos = [0, 0]
    sesgo = 0
    for _ in range(100):
        errores = 0
        for x, y, clase in entrenamiento:
            error = clase - predecir(pesos, sesgo, x, y)
            if error:
                pesos[0] += error * x
                pesos[1] += error * y
                sesgo += error
                errores += 1
        if errores == 0:
            break
    aciertos = sum(predecir(pesos, sesgo, x, y) == clase for x, y, clase in prueba)
    print(f"Validación reservada: {aciertos}/{len(prueba)}. Pesos: {pesos}. Sesgo: {sesgo}.")
    if any(not -32768 <= parametro <= 32767 for parametro in (*pesos, sesgo)):
        raise ValueError("Los parámetros deben caber en int16_t")
    destino = Path(__file__).with_name("modelo.h")
    destino.write_text(
        "#pragma once\n#include <stdint.h>\n\n"
        "// Generado por entrenar.py\n"
        f"constexpr int16_t PESO_X = {pesos[0]};\n"
        f"constexpr int16_t PESO_Y = {pesos[1]};\n"
        f"constexpr int16_t SESGO = {sesgo};\n",
        encoding="utf-8",
    )


if __name__ == "__main__":
    main()
