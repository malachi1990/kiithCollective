exe_tools_migrate_assets = executable(
    'migrate_assets',
    sources: [
        files('migrate_assets.c'),
        files('../../src/Game/LevelDoc.c'),
    ],
    c_args: c_args,
    include_directories: inc_src,
    link_with: [lib_crc, lib_lzss],
    dependencies: [dep_sdl, meson.get_compiler('c').find_library('m', required: false)],
)

exe_tools += exe_tools_migrate_assets
