cmake_minimum_required(VERSION 3.28)
if(NOT IS_ABSOLUTE "${output_dir}" OR NOT IS_DIRECTORY "${output_dir}")
    message(FATAL_ERROR "Provide an absolute sample package directory")
endif()

set(files star-platformer.zip star-push-boxes.zip)
set(manifest "{}")
foreach(file IN LISTS files)
    file(SHA256 "${output_dir}/${file}" digest)
    string(JSON manifest SET "${manifest}" "${file}" "\"${digest}\"")
endforeach()
file(WRITE "${output_dir}/sample-hashes.json" "${manifest}\n")
file(COPY_FILE "${CMAKE_CURRENT_LIST_DIR}/../tests/verify_windows_samples.ps1"
    "${output_dir}/verify_windows_samples.ps1")
