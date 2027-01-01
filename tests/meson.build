test_stubs = files('test_stubs.c')
test_regsupport = files('test_regsupport.c')
dep_math = meson.get_compiler('c').find_library('m', required: false)

exe_test_crc_lzss = executable(
    'test_crc_lzss',
    sources: files('test_crc_lzss.c'),
    c_args: c_args,
    include_directories: inc_src,
    link_with: [lib_crc, lib_lzss],
    dependencies: dep_sdl,
)
test('crc_lzss', exe_test_crc_lzss)

exe_test_objtypes = executable(
    'test_objtypes',
    sources: [
        files('test_objtypes.c'),
        test_stubs,
        test_regsupport,
        files('../src/Game/ObjTypes.c'),
        files('../src/Game/Faction.c'),
        files('../src/Game/ModManager.c'),
    ],
    c_args: c_args,
    include_directories: inc_src,
    link_with: [lib_crc],
    dependencies: dep_sdl,
)
test('objtypes', exe_test_objtypes)

exe_test_data_structures = executable(
    'test_data_structures',
    sources: [
        files('test_data_structures.c'),
        test_stubs,
        files('../src/Game/LinkedList.c'),
        files('../src/Game/Hash.c'),
        files('../src/Game/Vector.c'),
    ],
    c_args: c_args,
    include_directories: inc_src,
    dependencies: [dep_sdl, dep_math],
)
test('data_structures', exe_test_data_structures)

exe_test_bigfile = executable(
    'test_bigfile',
    sources: [files('test_bigfile.c'), files('../src/Game/BigFile.c')],
    c_args: c_base_args,
    include_directories: inc_src,
    link_with: [lib_crc, lib_lzss],
    dependencies: dep_sdl,
)
test('bigfile', exe_test_bigfile)

exe_test_vfs_mods = executable(
    'test_vfs_mods',
    sources: [
        files('test_vfs_mods.c'),
        test_stubs,
        test_regsupport,
        files('../src/Game/ModManager.c'),
    ],
    c_args: c_args,
    include_directories: inc_src,
    dependencies: dep_sdl,
)
test('vfs_mods', exe_test_vfs_mods)

exe_test_factions = executable(
    'test_factions',
    sources: [
        files('test_factions.c'),
        test_stubs,
        test_regsupport,
        files('../src/Game/ObjTypes.c'),
        files('../src/Game/Faction.c'),
        files('../src/Game/ModManager.c'),
    ],
    c_args: c_args,
    include_directories: inc_src,
    link_with: [lib_crc],
    dependencies: dep_sdl,
)
test('factions', exe_test_factions)

exe_test_campaign_script = executable(
    'test_campaign_script',
    sources: [
        files('test_campaign_script.c'),
        test_stubs,
        test_regsupport,
        files('../src/Game/ObjTypes.c'),
        files('../src/Game/Faction.c'),
        files('../src/Game/ModManager.c'),
        files('../src/Game/Campaign.c'),
        files('../src/Game/MissionScript.c'),
    ],
    c_args: c_args,
    include_directories: inc_src,
    link_with: [lib_crc],
    dependencies: dep_sdl,
)
test('campaign_script', exe_test_campaign_script)

exe_test_leveldoc_editor = executable(
    'test_leveldoc_editor',
    sources: [
        files('test_leveldoc_editor.c'),
        test_stubs,
        test_regsupport,
        files('../src/Game/ObjTypes.c'),
        files('../src/Game/Faction.c'),
        files('../src/Game/ModManager.c'),
        files('../src/Game/Campaign.c'),
        files('../src/Game/MissionScript.c'),
        files('../src/Game/LevelDoc.c'),
        files('../src/Game/MapBundle.c'),
        files('../src/Game/EngineAPI.c'),
        files('../src/Game/Editor.c'),
    ],
    c_args: c_args,
    include_directories: inc_src,
    link_with: [lib_crc],
    dependencies: [dep_sdl, dep_math],
)
test('leveldoc_editor', exe_test_leveldoc_editor)

exe_test_migrated_assets = executable(
    'test_migrated_assets',
    sources: [
        files('test_migrated_assets.c'),
        test_stubs,
        test_regsupport,
        files('../src/Game/ObjTypes.c'),
        files('../src/Game/Faction.c'),
        files('../src/Game/ModManager.c'),
        files('../src/Game/Campaign.c'),
        files('../src/Game/MissionScript.c'),
        files('../src/Game/LevelDoc.c'),
    ],
    c_args: c_args,
    include_directories: inc_src,
    link_with: [lib_crc],
    dependencies: [dep_sdl, dep_math],
)
test('migrated_assets', exe_test_migrated_assets)

exe_test_shipdoc_editor = executable(
    'test_shipdoc_editor',
    sources: [
        files('test_shipdoc_editor.c'),
        files('../src/Game/ShipDoc.c'),
        files('../src/Game/ShipEditor.c'),
    ],
    c_args: c_args,
    include_directories: inc_src,
    dependencies: [dep_sdl, dep_math],
)
test('shipdoc_editor', exe_test_shipdoc_editor)

exe_test_mission_settings = executable(
    'test_mission_settings',
    sources: [
        files('test_mission_settings.c'),
        test_stubs,
        test_regsupport,
        files('../src/Game/ObjTypes.c'),
        files('../src/Game/Faction.c'),
        files('../src/Game/ModManager.c'),
        files('../src/Game/Campaign.c'),
        files('../src/Game/MissionScript.c'),
        files('../src/Game/MissionSettings.c'),
    ],
    c_args: c_args,
    include_directories: inc_src,
    link_with: [lib_crc],
    dependencies: [dep_sdl, dep_math],
)
test('mission_settings', exe_test_mission_settings)

exe_test_map_bundle = executable(
    'test_map_bundle',
    sources: [
        files('test_map_bundle.c'),
        test_stubs,
        test_regsupport,
        files('../src/Game/ModManager.c'),
        files('../src/Game/LevelDoc.c'),
        files('../src/Game/MapBundle.c'),
    ],
    c_args: c_args,
    include_directories: inc_src,
    dependencies: dep_sdl,
)
test('map_bundle', exe_test_map_bundle)

exe_test_mem_strncpy = executable(
    'test_mem_strncpy',
    sources: [files('test_mem_strncpy.c')],
    c_args: c_args,
    include_directories: inc_src,
    dependencies: dep_sdl,
)
test('mem_strncpy', exe_test_mem_strncpy)

exe_test_scenpick_selection = executable(
    'test_scenpick_selection',
    sources: [files('test_scenpick_selection.c')],
    c_args: c_args,
    include_directories: inc_src,
    dependencies: dep_sdl,
)
test('scenpick_selection', exe_test_scenpick_selection)

exe_test_trademgr_tech_image = executable(
    'test_trademgr_tech_image',
    sources: [files('test_trademgr_tech_image.c')],
    c_args: c_args,
    include_directories: inc_src,
    dependencies: dep_sdl,
)
test('trademgr_tech_image', exe_test_trademgr_tech_image)

exe_test_feflow_osd_backdrop = executable(
    'test_feflow_osd_backdrop',
    sources: [files('test_feflow_osd_backdrop.c')],
    c_args: c_args,
    include_directories: inc_src,
    dependencies: dep_sdl,
)
test('feflow_osd_backdrop', exe_test_feflow_osd_backdrop)

exe_test_faction_selection = executable(
    'test_faction_selection',
    sources: [
        files('test_faction_selection.c'),
        test_stubs,
        test_regsupport,
        files('../src/Game/ObjTypes.c'),
        files('../src/Game/Faction.c'),
        files('../src/Game/ModManager.c'),
    ],
    c_args: c_args,
    include_directories: inc_src,
    link_with: [lib_crc],
    dependencies: [dep_sdl, dep_math],
)
test('faction_selection', exe_test_faction_selection)

exe_test_research_tree = executable(
    'test_research_tree',
    sources: [
        files('test_research_tree.c'),
        test_stubs,
        test_regsupport,
        files('../src/Game/ObjTypes.c'),
        files('../src/Game/Faction.c'),
        files('../src/Game/ModManager.c'),
        files('../src/Game/ResearchTree.c'),
    ],
    c_args: c_args,
    include_directories: inc_src,
    link_with: [lib_crc],
    dependencies: [dep_sdl, dep_math],
)
test('research_tree', exe_test_research_tree)

exe_test_blobs = executable(
    'test_blobs',
    sources: [
        files('test_blobs.c'),
        test_stubs,
        files('../src/Game/Blobs.c'),
        files('../src/Game/LinkedList.c'),
    ],
    c_args: c_args,
    include_directories: inc_src,
    dependencies: [dep_sdl, dep_math],
)
test('blobs', exe_test_blobs)
