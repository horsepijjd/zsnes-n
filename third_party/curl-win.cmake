# HTTPS randomness comes from wolfSSL. Omit curl's unused no-TLS Windows
# random provider, preserving its Windows error formatting in the same file.
include_directories(BEFORE "${WOLFSSL_OPTIONS_DIR}")
set(zsnes_curl_compat "${CMAKE_CURRENT_LIST_DIR}/curl-win-compat.h")

function(curl_disable_windows_random)
    set_source_files_properties("${PROJECT_SOURCE_DIR}/lib/curlx/winapi.c"
        TARGET_DIRECTORY libcurl_static PROPERTIES COMPILE_DEFINITIONS WITHOUT_LIBCURL)
    # Keep the CA updater usable on the emulator's XP-era Windows target.
    foreach(source curl_share.c easy.c memdebug.c peer.c vdns/hostip.c vtls/vtls_scache.c)
        set_source_files_properties("${PROJECT_SOURCE_DIR}/lib/${source}"
            TARGET_DIRECTORY libcurl_static PROPERTIES COMPILE_OPTIONS "/FI${zsnes_curl_compat}")
    endforeach()
endfunction()
cmake_language(DEFER CALL curl_disable_windows_random)
