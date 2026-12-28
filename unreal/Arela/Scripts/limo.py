"""Brings the real ground into /Game/Generated: textures, M_Cliff and M_Terrain, and the Nanite tiles
of O Limo in /Game/Generated/Limo.

Run by scripts/ue-build through the editor's Python commandlet, after tools/rock/finish.py. Every
asset is made again only when what it comes from has changed (Limo/.made.json).
"""

import hashlib
import json
import os
import struct
from pathlib import Path

import unreal

DIR = "/Game/Generated"
TILES = f"{DIR}/Limo"
# ARELA_DERIVED: another folder, to try new data without touching what the game uses.
DERIVED = Path(os.environ.get("ARELA_DERIVED") or Path.home() / ".cache/arela/derived")
READY = DERIVED / "limo_ready"
STAMP = Path(unreal.Paths.project_content_dir()) / "Generated/Limo/.made.json"
SETS = {
    "TRock": "rock_dark",
    "TOchre": "rock_ochre",
    "TScree": "scree",
    "THeath": "heath",
    "TScrub": "scrub",
    "TSand": "sand_wet",
}
# Pictures seen from above: what the texture is called, its file and whether it is a colour.
PHOTOS = {
    "TColour": ("strip_colour", DERIVED / "strip/colour.png", True),
    "TCover": ("strip_cover", DERIVED / "strip/cover.png", False),
    "OCoast": ("coast_16m", DERIVED / "coast_16m_ortho.png", True),
}
# The lines of the roads: numbers, not a picture. The shader reads them pixel by pixel.
LINES = {"TWays": ("strip_ways", DERIVED / "strip/ways.png")}
# What the weather does to the ground; ArelaCliff.cpp sets them.
WEATHER = {"RAIN": 0.0, "SWELL": 2.0}
IMPORT_VERSION = "2"  # change it when the settings below change

lib = unreal.MaterialEditingLibrary
assets = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
made = json.loads(STAMP.read_text()) if STAMP.exists() else {}


def once(path, sources, make):
    """Runs make() unless the asset exists and was made from the same sources."""
    key = hashlib.sha256(IMPORT_VERSION.encode())
    for source in sources:
        key.update(source.read_bytes() if isinstance(source, Path) else source.encode())
    key = key.hexdigest()
    if made.get(path) == key and assets.does_asset_exist(path):
        return
    unreal.log(f"arela: making {path}")
    make()
    if not assets.does_asset_exist(path) or not assets.save_asset(path, False):
        raise RuntimeError(f"{path} was not made")
    made[path] = key
    STAMP.parent.mkdir(parents=True, exist_ok=True)
    STAMP.write_text(json.dumps(made, indent=1))


def bring(source, path, options=None):
    task = unreal.AssetImportTask()
    task.filename = str(source)
    task.destination_path, task.destination_name = path.rsplit("/", 1)
    task.automated = task.replace_existing = True
    task.save = False
    task.options = options
    tools.import_asset_tasks([task])
    asset = assets.load_asset(path)
    if asset is None:
        raise RuntimeError(f"{source} was not imported as {path}")
    return asset


# --- Textures -----------------------------------------------------------------


def texture(source, path, srgb, compression, clamp=False, exact=False):
    def make():
        asset = bring(source, path)
        asset.set_editor_property("compression_settings", compression)
        asset.set_editor_property("srgb", srgb)
        # The shader picks the level itself, which the streamer cannot see.
        asset.set_editor_property("never_stream", True)
        if exact:
            asset.set_editor_property(
                "mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS
            )
        if clamp:
            asset.set_editor_property("address_x", unreal.TextureAddress.TA_CLAMP)
            asset.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)

    once(path, [source], make)


# --- Materials ----------------------------------------------------------------


def box(path):
    """West, north, width and height of a raster, which are those of its photograph."""
    meta = json.loads(path.read_text())
    cell = meta["cell_m"]
    west, north = meta["east0_m"] - cell / 2, meta["north0_m"] + cell / 2
    return f"float4({west}, {north}, {meta['width'] * cell}, {meta['height'] * cell})"


def weather():
    path = f"{DIR}/MPC_Ground"

    def make():
        if not assets.does_asset_exist(path):
            tools.create_asset(
                "MPC_Ground",
                DIR,
                unreal.MaterialParameterCollection,
                unreal.MaterialParameterCollectionFactoryNew(),
            )
        items = []
        for name, value in WEATHER.items():
            item = unreal.CollectionScalarParameter()
            item.set_editor_property("parameter_name", name)
            item.set_editor_property("default_value", value)
            items.append(item)
        assets.load_asset(path).set_editor_property("scalar_parameters", items)

    once(path, [json.dumps(WEATHER)], make)


def ground(path, kind):
    code = Path(__file__).with_name("ground.hlsl").read_text()
    code = code.replace("BOX_STRIP", box(DERIVED / "strip/height.json"))
    code = code.replace("BOX_COAST", box(DERIVED / "coast_16m.json"))
    for name in ("RELIEF", "GRASS"):
        code = f"#define {name} {int(name == kind)}\n" + code

    def make():
        if assets.does_asset_exist(path):
            mat = assets.load_asset(path)
            lib.delete_all_material_expressions(mat)
        else:
            folder, name = path.rsplit("/", 1)
            mat = tools.create_asset(
                name, folder, unreal.Material, unreal.MaterialFactoryNew()
            )
        node = lib.create_material_expression(mat, unreal.MaterialExpressionCustom)
        node.set_editor_property("code", code)
        node.set_editor_property(
            "output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3
        )
        extra = []
        for name, size in (("N", "CMOT_FLOAT3"), ("R", "CMOT_FLOAT1")):
            item = unreal.CustomOutput()
            item.set_editor_property("output_name", name)
            item.set_editor_property(
                "output_type", getattr(unreal.CustomMaterialOutputType, size)
            )
            extra.append(item)
        node.set_editor_property("additional_outputs", extra)

        colour = lib.create_material_expression(
            mat, unreal.MaterialExpressionVertexColor
        )
        plain = {
            "P": unreal.MaterialExpressionWorldPosition,
            "W": unreal.MaterialExpressionVertexNormalWS,
            "C": unreal.MaterialExpressionCameraVectorWS,
            "D": unreal.MaterialExpressionPixelDepth,
        }
        sources = {
            pin: (lib.create_material_expression(mat, cls), "")
            for pin, cls in plain.items()
        }
        sources |= {"V": (colour, ""), "A": (colour, "A")}
        for name in WEATHER:
            item = lib.create_material_expression(
                mat, unreal.MaterialExpressionCollectionParameter
            )
            item.set_editor_property(
                "collection", assets.load_asset(f"{DIR}/MPC_Ground")
            )
            item.set_editor_property("parameter_name", name)
            sources[name] = (item, "")
        textures = SETS | {pin: item[0] for pin, item in (PHOTOS | LINES).items()}
        for pin, name in textures.items():
            item = lib.create_material_expression(
                mat, unreal.MaterialExpressionTextureObject
            )
            item.set_editor_property("texture", assets.load_asset(f"{DIR}/T_{name}"))
            colourful = pin in PHOTOS and PHOTOS[pin][2]
            kind = "COLOR" if colourful else "LINEAR_COLOR"
            item.set_editor_property(
                "sampler_type",
                getattr(unreal.MaterialSamplerType, f"SAMPLERTYPE_{kind}"),
            )
            sources[pin] = (item, "")
        pins = []
        for pin in sources:
            item = unreal.CustomInput()
            item.set_editor_property("input_name", pin)
            pins.append(item)
        node.set_editor_property("inputs", pins)
        for pin, (source, output) in sources.items():
            if not lib.connect_material_expressions(source, output, node, pin):
                raise RuntimeError(f"{path}: {pin} not connected")
        mat.set_editor_property("tangent_space_normal", False)
        mat.set_editor_property("used_with_nanite", True)
        mat.set_editor_property("used_with_instanced_static_meshes", True)
        mat.set_editor_property("two_sided", path.endswith("M_Grass"))
        properties = unreal.MaterialProperty
        for output, prop in (
            ("return", properties.MP_BASE_COLOR),
            ("N", properties.MP_NORMAL),
            ("R", properties.MP_ROUGHNESS),
        ):
            if not lib.connect_material_property(node, output, prop):
                raise RuntimeError(f"{path}: {output} not connected")
        specular = lib.create_material_expression(
            mat, unreal.MaterialExpressionConstant
        )
        specular.set_editor_property("r", 0.35)
        lib.connect_material_property(specular, "", properties.MP_SPECULAR)
        errors = lib.recompile_material(mat)
        if errors:
            raise RuntimeError(f"{path}: {errors}")

    once(path, [code, Path(__file__).read_text().split("# --- Tiles")[0]], make)


# --- Tiles --------------------------------------------------------------------


def pipeline():
    pipe = unreal.InterchangeGenericAssetsPipeline()
    common = pipe.common_meshes_properties
    common.recompute_normals = False
    common.recompute_tangents = False
    common.vertex_color_import_option = (
        unreal.InterchangeVertexColorImportOption.IVCIO_REPLACE
    )
    mesh = pipe.mesh_pipeline
    mesh.build_nanite = True
    mesh.generate_lightmap_u_vs = False
    mesh.collision = False
    mesh.import_skeletal_meshes = False
    pipe.material_pipeline.import_materials = False
    pipe.material_pipeline.texture_pipeline.import_textures = False
    return pipe


def check(source, mesh):
    """The box of the tile, to the centimetre, says whether axes, units and origin are right."""
    raw = source.read_bytes()
    size = struct.unpack("<I", raw[12:16])[0]
    limits = json.loads(raw[20 : 20 + size])["accessors"][0]
    box = mesh.get_bounding_box()
    for corner, name in ((box.min, "min"), (box.max, "max")):
        north, up, east = (100 * value for value in limits[name])
        if (corner - unreal.Vector(north, east, up)).length() > 2:
            raise RuntimeError(f"{source.name}: {name} is {corner}, not {limits[name]}")


def tile(source, path, material="M_Cliff", version=None, area=False, fallback=0.03):
    """version: what changes when the file does, if reading it whole is too slow."""

    def make():
        options = unreal.InterchangePipelineStackOverride()
        options.add_pipeline(pipeline())
        mesh = bring(source, path, options)
        nanite = mesh.get_editor_property("nanite_settings")
        nanite.enabled = True
        # The fallback only feeds the distance fields of Lumen.
        nanite.fallback_target = unreal.NaniteFallbackTarget.PERCENT_TRIANGLES
        nanite.fallback_percent_triangles = fallback
        if area:
            nanite.shape_preservation = unreal.NaniteShapePreservation.PRESERVE_AREA
        mesh.set_editor_property("nanite_settings", nanite)
        mesh.set_material(0, assets.load_asset(f"{DIR}/{material}"))
        check(source, mesh)

    once(path, [version or source, str(area)], make)
    unreal.SystemLibrary.collect_garbage()


def main():
    for name in SETS.values():
        texture(
            READY / f"T_{name}.png",
            f"{DIR}/T_{name}",
            False,
            unreal.TextureCompressionSettings.TC_BC7,
        )
    compressions = unreal.TextureCompressionSettings
    for name, source, colourful in PHOTOS.values():
        kind = compressions.TC_DEFAULT if colourful else compressions.TC_BC7
        texture(source, f"{DIR}/T_{name}", colourful, kind, True)
    for name, source in LINES.values():
        kind = compressions.TC_VECTOR_DISPLACEMENTMAP
        texture(source, f"{DIR}/T_{name}", False, kind, True, exact=True)
    weather()
    ground(f"{DIR}/M_Terrain", "RELIEF")
    ground(f"{DIR}/M_Cliff", "CLIFF")
    ground(f"{DIR}/M_Grass", "GRASS")
    tile(READY / "tuft.glb", f"{TILES}/tuft", "M_Grass", area=True)
    index = json.loads((DERIVED / "limo_mesh/tiles.json").read_text())
    for entry in index:
        name = Path(entry["file"]).stem
        tile(READY / entry["file"], f"{TILES}/{name}")
    unreal.log("arela: limo ready")


if __name__ == "__main__":
    main()
