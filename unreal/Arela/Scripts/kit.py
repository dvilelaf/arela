"""What gannet.py and life.py share to import files and to write materials."""

import os

import unreal

DIR = "/Game/Generated"
lib = unreal.MaterialEditingLibrary
assets = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
Prop = unreal.MaterialProperty


def fresh(name):
    path = f"{DIR}/{name}"
    if assets.does_asset_exist(path):
        assets.delete_asset(path)
    return path


def load_file(filename, name, options=None):
    fresh(name)
    task = unreal.AssetImportTask()
    task.filename = os.path.abspath(filename)
    task.destination_path = DIR
    task.destination_name = name
    task.automated = task.replace_existing = task.save = True
    task.options = options
    tools.import_asset_tasks([task])
    asset = assets.load_asset(f"{DIR}/{name}")
    if asset is None:
        raise RuntimeError(f"not imported: {filename}")
    return asset


def texture(filename, name, compression=None, srgb=True, **more):
    asset = load_file(filename, name)
    asset.set_editor_property("srgb", srgb)
    if compression:
        asset.set_editor_property("compression_settings", compression)
    for key, value in more.items():
        asset.set_editor_property(key, value)
    assets.save_loaded_asset(asset)
    return asset


def new_material(name):
    fresh(name)
    return tools.create_asset(name, DIR, unreal.Material, unreal.MaterialFactoryNew())


def node(mat, cls, **values):
    made = lib.create_material_expression(mat, cls, 0, 0)
    for key, value in values.items():
        made.set_editor_property(key, value)
    return made


def custom(mat, code, size, inputs):
    kinds = unreal.CustomMaterialOutputType
    kind = {1: kinds.CMOT_FLOAT1, 2: kinds.CMOT_FLOAT2, 3: kinds.CMOT_FLOAT3}[size]
    pins = []
    for name in inputs:
        pin = unreal.CustomInput()
        pin.set_editor_property("input_name", name)
        pins.append(pin)
    made = node(
        mat, unreal.MaterialExpressionCustom, code=code, output_type=kind, inputs=pins
    )
    for name, source in inputs.items():
        source, output = source if isinstance(source, tuple) else (source, "")
        lib.connect_material_expressions(source, output, made, name)
    return made


def scalar(mat, name, value):
    return node(
        mat,
        unreal.MaterialExpressionScalarParameter,
        parameter_name=name,
        default_value=value,
    )


def vector(mat, name, *rgba):
    return node(
        mat,
        unreal.MaterialExpressionVectorParameter,
        parameter_name=name,
        default_value=unreal.LinearColor(*rgba),
    )


def finish(mat):
    lib.recompile_material(mat)
    assets.save_loaded_asset(mat)
