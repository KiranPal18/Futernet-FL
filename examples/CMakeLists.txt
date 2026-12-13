foreach(example IN ITEMS fl-example-basic fl-example-stragglers fl-example-demo fl-example-hierarchical)
  build_lib_example(
    NAME ${example}
    SOURCE_FILES ${example}.cc
    LIBRARIES_TO_LINK ${libfuturenet-fl} ${libcsma} ${libpoint-to-point} ${libflow-monitor}
  )
  target_compile_definitions(${example} PRIVATE FUTURENET_NS3_VERSION="${NS3_VER}")
endforeach()
