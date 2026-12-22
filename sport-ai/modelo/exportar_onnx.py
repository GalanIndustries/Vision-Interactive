from argparse import ArgumentParser
import json
from pathlib import Path

import numpy as np
import onnx
from onnx import TensorProto as T, helper as h, numpy_helper


def export(source: Path, target: Path):
    model = json.loads(source.read_text(encoding="utf-8"))
    flight = model["llegada"]
    policy = model["acciones"]
    nodes, initializers = [], []

    def const(name, value, dtype=np.int32):
        initializers.append(numpy_helper.from_array(np.asarray(value, dtype=dtype), name))
        return name

    def op(kind, target, *inputs, **attrs):
        nodes.append(h.make_node(kind, inputs, [target], name=target, **attrs))
        return target

    def matrix(name, x, weights, bias):
        w = const(name + "_pesos_INT8", np.asarray(weights).T, np.int8)
        b = const(name + "_sesgos_INT16", bias, np.int16)
        w32 = op("Cast", name + "_pesos_INT32", w, to=T.INT32)
        b32 = op("Cast", name + "_sesgos_INT32", b, to=T.INT32)
        product = op("MatMul", name + "_productos", x, w32)
        return op("Add", name + "_suma", product, b32)

    def describe(name, width=1, dtype=T.INT32):
        return h.make_tensor_value_info(name, dtype, ["muestras", width])

    inputs = [describe(name) for name in (
        "pelota_y", "velocidad_y", "pasos_restantes", "paleta_IA_y",
        "media_y_del_jugador", "rapidez_IA")]
    inputs.append(describe("pelota_hacia_IA", dtype=T.BOOL))
    y_min, y_max = flight["y_min"], flight["y_max"]
    center = (y_min + y_max) // 2
    low = const("limite_superior_Y", y_min)
    zero = const("cero", 0)
    mid = const("centro_campo", center)
    min_feature = const("min_entrada", -64)
    max_feature = const("max_entrada", 64)
    towards = "pelota_hacia_IA"
    displacement = op("Mul", "delta_vertical", "velocidad_y", "pasos_restantes")
    relative = op("Sub", "altura_relativa", "pelota_y", low)
    free = op("Add", "trayectoria_sin_paredes", relative, displacement)
    sum1 = matrix("llegada_1_a_7", free, [[w] for w in flight["w1_implicito"]], flight["b1"])
    flight_hidden = op("Max", "activaciones_llegada_7", sum1, zero)
    sum2 = matrix("llegada_7_a_1", flight_hidden, flight["W2"], flight["b2"])
    rounded = op("Add", "redondeo_de_altura", sum2, const("media_escala", flight["escala"] // 2))
    height = op("Div", "escala_de_altura", rounded, const("escala_llegada", flight["escala"]))
    limited = op("Clip", "altura_limitada", height, zero, const("alto_campo", y_max - y_min))
    prediction = op("Add", "prediccion_llegada_Y", limited, low)
    target_y = op("Where", "objetivo_Y", towards, prediction, mid)
    human = op("Where", "jugador_o_centro", towards, "media_y_del_jugador", mid)
    vy = op("Where", "velocidad_o_cero", towards, "velocidad_y", zero)
    ticks = op("Where", "pasos_o_cero", towards, "pasos_restantes", zero)
    error = op("Sub", "distancia_a_la_paleta", target_y, "paleta_IA_y")
    error = op("Clip", "distancia_limitada", error, min_feature, max_feature)
    aim = op("Sub", "objetivo_relativo", target_y, mid)
    player = op("Sub", "jugador_relativo", human, mid)
    time = op("Mul", "doble_pasos", ticks, const("dos", 2))
    time = op("Sub", "pasos_relativos", time, const("pasos_max", flight["pasos_max"]))
    time = op("Clip", "pasos_limitados", time, min_feature, max_feature)
    vy = op("Mul", "velocidad_escalada", vy, const("escala_velocidad", 16))
    fast = op("Equal", "rapidez_es_tres", "rapidez_IA", const("rapidez_alta", 3))
    speed = op("Where", "estado_de_rapidez", fast, const("rapido", 32), const("normal", -32))
    features = op("Concat", "entradas_acciones_6", error, aim, player, time, vy, speed, axis=1)
    sum3 = matrix("acciones_6_a_8", features, policy["W1"], policy["b1"])
    relu = op("Max", "relu_acciones", sum3, zero)
    divided = op("Div", "escala_acciones", relu, const("divisor_acciones", policy["divisor"]))
    hidden = op("Cast", "activaciones_acciones_8", divided, to=T.UINT8)
    hidden32 = op("Cast", "activaciones_INT32", hidden, to=T.INT32)
    sum4 = matrix("acciones_8_a_3", hidden32, policy["W2"], policy["b2"])
    scores = op("Identity", "puntuaciones_subir_quieto_bajar", sum4)
    reorder = op("Gather", "prioridad_quieto_subir_bajar", scores,
                 const("orden_para_empates", [1, 0, 2], np.int64), axis=1)
    best = op("ArgMax", "mejor_puntuacion", reorder, axis=1, keepdims=1)
    action = op("Gather", "accion", const("codigos_quieto_subir_bajar", [0, -1, 1]), best, axis=0)

    outputs = [
        describe(prediction), describe(target_y), describe(features, 6),
        describe(flight_hidden, 7), describe(hidden, 8, T.UINT8),
        describe(scores, 3), describe(action),
    ]
    graph = h.make_graph(nodes, "Sport AI | Intercepcion y acciones", inputs, outputs, initializers)
    result = h.make_model(graph, producer_name="Galan Industries",
                          opset_imports=[h.make_opsetid("", 13)], ir_version=8)
    result.doc_string = ("Exportación de Sport AI de Line OS. Pesos INT8 y sesgos INT16 del firmware. "
                         "Entradas en píxeles y pasos. Acción: -1 subir, 0 esperar, 1 bajar. "
                         "Los pesos de entrada de intercepción son unos implícitos en el AVR.")
    h.set_model_props(result, {"revision_fuente": model["revision"],
                               "puntuaciones": "subir, quieto, bajar",
                               "prediccion_llegada_Y": "Proyección hipotética si pelota_hacia_IA es falso"})
    result = onnx.shape_inference.infer_shapes(result, strict_mode=True, check_type=True)
    onnx.checker.check_model(result, full_check=True)
    onnx.save(result, target)


if __name__ == "__main__":
    parser = ArgumentParser(description="Exporta el modelo entero Sport AI a ONNX.")
    parser.add_argument("source", type=Path)
    parser.add_argument("target", type=Path)
    args = parser.parse_args()
    export(args.source, args.target)
