# Keep our assets private so the viewer and the SDK data package can coexist.
set(runtime_dir bin)
if(HELM_FULL_CHART)
    if(HELM_INSTALLED_SDK)
        set(asset_root "${chart_api_PREFIX}/share")
    else()
        set(asset_root "${CMAKE_CURRENT_BINARY_DIR}/runtime/share")
        add_custom_target(helm-assets
            COMMAND "${CMAKE_COMMAND}" --install "${chart_api_BINARY_DIR}"
                --component ChartAssets --prefix "${CMAKE_CURRENT_BINARY_DIR}/runtime" --config $<CONFIG>
            VERBATIM)
        add_dependencies(${PROJECT_NAME} helm-assets)
    endif()
    if(WIN32)
        set(asset_dest share/chart_api)
    else()
        set(runtime_dir "lib/${PROJECT_NAME}")
        set(asset_dest "${runtime_dir}/chart_api")
        file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/links")
        file(CREATE_LINK "../${runtime_dir}/chartplotter-front-end"
             "${CMAKE_CURRENT_BINARY_DIR}/links/chartplotter-front-end" SYMBOLIC)
        install(PROGRAMS "${CMAKE_CURRENT_BINARY_DIR}/links/chartplotter-front-end"
                DESTINATION bin COMPONENT helm-runtime)
    endif()
    install(DIRECTORY "${asset_root}/chart_api/" DESTINATION "${asset_dest}"
            COMPONENT helm-runtime PATTERN examples EXCLUDE)
    install(DIRECTORY "${asset_root}/doc/chart_api/" DESTINATION "share/doc/${PROJECT_NAME}/chart_api"
            COMPONENT helm-runtime)
endif()
install(TARGETS ${PROJECT_NAME} RUNTIME DESTINATION "${runtime_dir}" COMPONENT helm-runtime)
