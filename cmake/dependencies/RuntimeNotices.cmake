# The WinLibs release used for local acceptance has no installed notice directory.
function(starMinGWNotices directory)
    set(gcc "gcc-mirror/gcc/releases/gcc-16.2.0")
    set(mingw "mingw-w64/mingw-w64/v14.0.0")
    file(MAKE_DIRECTORY "${directory}")
    file(LOCK "${directory}/notices.lock" GUARD FUNCTION TIMEOUT 120)
    foreach(entry IN ITEMS
        "gcc-gpl3|${gcc}/COPYING3|8ceb4b9ee5adedde47b31e975c1d90c73ad27b6b165a1dcd80c7c545eb65b903"
        "gcc-runtime|${gcc}/COPYING.RUNTIME|9d6b43ce4d8de0c878bf16b54d8e7a10d9bd42b75178153e3af6a815bdc90f74"
        "winpthreads|${mingw}/mingw-w64-libraries/winpthreads/COPYING|63263614cdd29f2f93cba85e992f041b31f9fc7b4033692f31269489a8a1b177"
        "mingw-w64|${mingw}/COPYING|99a69660981156c21336fdb5661f89341b013c94e4bf9e1c7467b4745718397f")
        string(REPLACE "|" ";" fields "${entry}")
        list(GET fields 0 id)
        list(GET fields 1 source)
        list(GET fields 2 hash)
        set(file "${directory}/${id}.txt")
        if(NOT EXISTS "${file}")
            if(STAR_OFFLINE)
                message(FATAL_ERROR "Missing cached notice: ${file}")
            endif()
            file(DOWNLOAD "https://raw.githubusercontent.com/${source}" "${file}.part"
                EXPECTED_HASH "SHA256=${hash}" TLS_VERIFY ON)
            file(RENAME "${file}.part" "${file}")
        endif()
        file(SHA256 "${file}" digest)
        if(NOT digest STREQUAL hash)
            message(FATAL_ERROR "Notice checksum mismatch: ${file}")
        endif()
        list(APPEND notices "${id}=${file}")
    endforeach()
    set(license_files "${license_files};${notices}" PARENT_SCOPE)
endfunction()
