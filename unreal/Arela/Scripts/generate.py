"""Creates /Game/Generated: the bird's material, a dense Nanite rock and, through sea.py, the sea.
The ground is made before by limo.py.

Run by scripts/ue-build through the editor's Python commandlet.
"""

import os
import runpy

import unreal

DIR = "/Game/Generated"
lib = unreal.MaterialEditingLibrary
assets = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()


def material(name, build):
    path = f"{DIR}/{name}"
    if assets.does_asset_exist(path):
        assets.delete_asset(path)
    mat = tools.create_asset(name, DIR, unreal.Material, unreal.MaterialFactoryNew())
    build(mat)
    lib.recompile_material(mat)
    assets.save_asset(path)


def constant(mat, value, prop):
    node = lib.create_material_expression(
        mat, unreal.MaterialExpressionConstant, -300, 200
    )
    node.set_editor_property("r", value)
    lib.connect_material_property(node, "", prop)


def bird(mat):
    node = lib.create_material_expression(
        mat, unreal.MaterialExpressionVectorParameter, -300, 0
    )
    node.set_editor_property("parameter_name", "Color")
    node.set_editor_property("default_value", unreal.LinearColor(0.8, 0.8, 0.78, 1))
    lib.connect_material_property(node, "", unreal.MaterialProperty.MP_BASE_COLOR)
    constant(mat, 0.7, unreal.MaterialProperty.MP_ROUGHNESS)


def rock():
    path = f"{DIR}/SM_Rock"
    if assets.does_asset_exist(path):
        assets.delete_asset(path)
    mesh = unreal.DynamicMesh()
    unreal.GeometryScript_Primitives.append_sphere_lat_long(
        mesh,
        unreal.GeometryScriptPrimitiveOptions(),
        unreal.Transform(),
        radius=500,
        steps_phi=400,
        steps_theta=600,
    )
    noise = unreal.GeometryScriptPerlinNoiseOptions()
    noise.base_layer = unreal.GeometryScriptPerlinNoiseLayerOptions(
        magnitude=220, frequency=0.004
    )
    unreal.GeometryScript_MeshDeformers.apply_perlin_noise_to_mesh2(
        mesh, unreal.GeometryScriptMeshSelection(), noise
    )
    unreal.GeometryScript_Normals.recompute_normals(
        mesh, unreal.GeometryScriptCalculateNormalsOptions()
    )
    options = unreal.GeometryScriptCreateNewStaticMeshAssetOptions()
    result = unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(
        mesh, path, options
    )
    asset = assets.load_asset(path)
    if asset is None:
        raise RuntimeError(f"rock not created: {result}")
    settings = asset.get_editor_property("nanite_settings")
    settings.set_editor_property("enabled", True)
    asset.set_editor_property("nanite_settings", settings)
    asset.set_material(0, assets.load_asset(f"{DIR}/M_Terrain"))
    assets.save_asset(path)


material("M_Bird", bird)
rock()
runpy.run_path(os.path.join(os.path.dirname(__file__), "sea.py"))
