string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef suffix)
set(root "${work}/${suffix}")
set(project "${root}/game.starproject")
file(WRITE "${project}" [=[StarFile: Project
Version: 1
Name: NativeFixture
StartupScene: Content/start.scene
AlwaysCook: ["00000000000000000000000000000004"]
]=])
file(WRITE "${root}/Content/start.scene" [=[StarFile: Scene
Version: 1
GameObjects:
  - Guid: "00000000000000000000000000000003"
    Name: Triangle
    Components:
      - Type: star::MeshRenderer
        mesh: "00000000000000000000000000000002"
]=])
file(WRITE "${root}/Content/mesh.obj" "o Triangle\nv -1 -1 0\nv 1 -1 0\nv 0 1 0\nf 1 2 3\n")
file(WRITE "${root}/Content/masked.mat" [=[Type: star::Material
Properties:
  Shader: 6cab949113d24a3db5bb89eadb57769b
  RenderState: {Blend: Masked}
]=])
function(write_meta name id importer)
    file(WRITE "${root}/Content/${name}.meta"
        "StarFile: Meta\nGuid: 0000000000000000000000000000000${id}\nImporter: ${importer}\nImporterVersion: 1\n")
endfunction()
write_meta(start.scene 1 Scene)
write_meta(mesh.obj 2 star::ObjImporter)
write_meta(masked.mat 4 Material)
execute_process(COMMAND "${tool}" cook --project "${project}" --platform windows --config shipping
                COMMAND_ERROR_IS_FATAL ANY)
set(package "${root}/Game")
get_filename_component(bin "${launcher}" DIRECTORY)
file(MAKE_DIRECTORY "${package}/D3D12" "${package}/Content")
file(COPY_FILE "${bin}/D3D12/D3D12Core.dll" "${package}/D3D12/D3D12Core.dll")
file(COPY_FILE "${launcher}" "${package}/game.exe")
file(COPY_FILE "${root}/Build/windows/Cooked/Game.pak" "${package}/Content/Game.pak")
set(ENV{PATH} "${bin};$ENV{PATH}")
set(ENV{LOCALAPPDATA} "${root}/userdata")
execute_process(COMMAND "${package}/game.exe" --verify-render --d3d12 WORKING_DIRECTORY "${root}"
                COMMAND_ERROR_IS_FATAL ANY TIMEOUT 60)
file(READ "${root}/userdata/Star/star-NativeFixture/Logs/game.log" log)
if(NOT log MATCHES "Prewarmed 2 native pipelines")
    message(FATAL_ERROR "Expected the manifest to prewarm both opaque and masked pipelines")
endif()
