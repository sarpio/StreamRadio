idf_component_register(SRCS "test_app_main.c" "test_cmd_resp.c"
                       PRIV_REQUIRES unity
                       WHOLE_ARCHIVE)

# On the host, build the component and the tests with ASan and UBSan, so that an
# out-of-bounds access fails the run even when it does not change a return value.
if(CONFIG_IDF_TARGET_LINUX)
    set(sanitizers "-fsanitize=address,undefined")
    idf_component_get_property(cmd_resp_lib rmaker_cmd_resp COMPONENT_LIB)
    foreach(lib ${cmd_resp_lib} ${COMPONENT_LIB})
        target_compile_options(${lib} PRIVATE ${sanitizers} "-fno-sanitize-recover=all" "-fno-omit-frame-pointer")
    endforeach()
    target_link_options(${COMPONENT_LIB} INTERFACE ${sanitizers})
endif()
