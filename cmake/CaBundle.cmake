# Mozilla's CA certificates, as published by curl, compiled into a source file that defines
# scoof::ws::detail::ca_bundle(). libconnect falls back to them when the system has no CA
# store at the usual places, as on Windows.
#
# To update, pick the newest dated file at https://curl.se/docs/caextract.html and replace
# the date and its SHA256 (from the .sha256 file next to it).
option(SCOOF_EMBED_CA_BUNDLE "Compile Mozilla's CA certificates into libconnect as a fallback trust store" ON)

set(CA_BUNDLE_VERSION 2026-09-25)
set(CA_BUNDLE_SHA256 a41b5d356aea97a529fe27e0f7316d2f9d946d75927476cf9cf1b90637d00505)

# Sets `out_var` to the source file that defines ca_bundle(): the embedded bundle, or an empty
# one when SCOOF_EMBED_CA_BUNDLE is off.
function(ca_bundle_source out_var empty_source)
    if (NOT SCOOF_EMBED_CA_BUNDLE)
        set(${out_var} ${empty_source} PARENT_SCOPE)
        return()
    endif ()

    set(dir ${CMAKE_BINARY_DIR}/ca-bundle)
    set(pem ${dir}/cacert-${CA_BUNDLE_VERSION}.pem)
    set(cpp ${dir}/CaBundle.cpp)

    # Skipped when the file is already there with the expected hash.
    file(DOWNLOAD https://curl.se/ca/cacert-${CA_BUNDLE_VERSION}.pem ${pem}
            EXPECTED_HASH SHA256=${CA_BUNDLE_SHA256}
            TLS_VERIFY ON
    )

    add_custom_command(
            OUTPUT ${cpp}
            COMMAND ${CMAKE_COMMAND} -DINPUT=${pem} -DOUTPUT=${cpp} -P ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/EmbedCaBundle.cmake
            DEPENDS ${pem} ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/EmbedCaBundle.cmake
            COMMENT "Embedding CA bundle ${CA_BUNDLE_VERSION}"
            VERBATIM
    )
    set(${out_var} ${cpp} PARENT_SCOPE)
endfunction()
